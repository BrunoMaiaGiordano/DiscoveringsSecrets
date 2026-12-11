/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video_scan.h"
#include "video_hw.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/mathematics.h>
#include <libswscale/swscale.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdio.h>
#define VIDEO_MAX_PIXELS (4096LL*4096LL)
typedef struct {StpReadAt read_at;void *source;int64_t size,pos;volatile LONG *cancel;int failed;ULONGLONG deadline;} Input;
static int interrupted(void *opaque){Input *p=opaque;return InterlockedCompareExchange(p->cancel,0,0)!=0||(p->deadline&&GetTickCount64()>=p->deadline);}
static int read_packet(void *opaque,uint8_t *buf,int n){Input *p=opaque;if(interrupted(p))return AVERROR_EXIT;if(n<=0)return AVERROR(EINVAL);if(p->pos>=p->size)return AVERROR_EOF;if(n>p->size-p->pos)n=(int)(p->size-p->pos);if(!p->read_at(p->source,(uint64_t)p->pos,buf,(size_t)n)){p->failed=1;return AVERROR(EIO);}p->pos+=n;return n;}
static int64_t seek_packet(void *opaque,int64_t off,int whence){Input *p=opaque;if(interrupted(p))return AVERROR_EXIT;whence&=~AVSEEK_FORCE;if(whence==AVSEEK_SIZE)return p->size;int64_t base=whence==SEEK_SET?0:whence==SEEK_CUR?p->pos:whence==SEEK_END?p->size:-1;if(base<0||off < -base||off>p->size-base)return AVERROR(EINVAL);p->pos=base+off;return p->pos;}
/* A hostile container must not trigger secondary file or network access. */
static int deny_open(AVFormatContext *s,AVIOContext **pb,const char *url,int flags,AVDictionary **opts){(void)s;(void)pb;(void)url;(void)flags;(void)opts;return AVERROR(EACCES);}
typedef struct {StpAI *ai;StpPixels *best;StpVideoInfo *info;double *score;AVStream *stream;AVRational fps;StpVideoSampler sampler;struct SwsContext *sws;int64_t decoded;int64_t origin_ms;int have_origin;int partial;} Scoring;
static int frame_score(Scoring *s,AVFrame *frame){
    int64_t ms=0;int64_t ts=frame->best_effort_timestamp;
    if(ts!=AV_NOPTS_VALUE){ms=av_rescale_q(ts,s->stream->time_base,(AVRational){1,1000});if(ms==INT64_MIN||ms==INT64_MAX)return 0;if(!s->have_origin){s->origin_ms=ms;s->have_origin=1;}/* Avoid overflow on malicious timestamps. */
        if(ms<s->origin_ms|| (s->origin_ms<0&&ms>INT64_MAX+s->origin_ms)){s->partial=1;return 0;}ms-=s->origin_ms;}
    else {s->info->estimated_time=1;s->partial=1;if(s->fps.num<=0||s->fps.den<=0)ms=s->decoded*33;else ms=av_rescale_q(s->decoded,av_inv_q(s->fps),(AVRational){1,1000});}
    ++s->decoded;
    if(!stp_video_sample(&s->sampler,ms,STP_VIDEO_INTERVAL_MS))return 1;
    if(frame->width<=0||frame->height<=0||(int64_t)frame->width*frame->height>VIDEO_MAX_PIXELS){s->partial=1;return 1;}
    unsigned w,h;if(!stp_fit((unsigned)frame->width,(unsigned)frame->height,STP_PREVIEW_SIDE,STP_PREVIEW_SIDE,&w,&h))return 0;
    /* Allocate padding for SIMD scaler writes. */
    uint8_t *pixels=malloc((size_t)w*h*4+64);if(!pixels)return -1;
    s->sws=sws_getCachedContext(s->sws,frame->width,frame->height,(enum AVPixelFormat)frame->format,(int)w,(int)h,AV_PIX_FMT_BGRA,SWS_BILINEAR,NULL,NULL,NULL);
    if(!s->sws){free(pixels);s->partial=1;return 1;}
    uint8_t *dst[4]={pixels,NULL,NULL,NULL};int stride[4]={(int)w*4,0,0,0};
    if(sws_scale(s->sws,(const uint8_t *const*)frame->data,frame->linesize,0,frame->height,dst,stride)!=(int)h){free(pixels);s->partial=1;return 1;}
    if(s->ai->analysis_mode==2){s->info->best_ms=ms;stp_pixels_free(s->best);*s->best=(StpPixels){w,h,1,1,pixels};return 1;}
    double p=0;int r=stp_ai_bgra(s->ai,pixels,w,h,&p);if(r<=0){free(pixels);if(r<0)return -1;s->partial=1;return 1;}
    ++s->info->samples;
    if(s->info->samples==1||p>*s->score){*s->score=p;s->info->best_ms=ms;stp_pixels_free(s->best);*s->best=(StpPixels){w,h,s->info->samples,0,pixels};}else free(pixels);
    return 1;
}
/* Returns 1 drained, 2 capped or cancelled, -1 AI/allocation failure, 0 decoder failure. */
static int drain(AVCodecContext *codec,AVFrame *frame,AVFrame *scratch,Scoring *s,Input *input){
    for(;;){if(interrupted(input)||s->sampler.count>=STP_VIDEO_SAMPLE_LIMIT)return 2;
        int rc=avcodec_receive_frame(codec,frame);if(rc==AVERROR(EAGAIN)||rc==AVERROR_EOF)return 1;if(rc<0)return 0;
        int ok=ds_video_to_cpu(frame,scratch)?frame_score(s,frame):0;av_frame_unref(frame);if(ok<=0){if(ok<0)return -1;s->partial=1;}if(s->ai->analysis_mode==2&&s->best->bgra)return 2;
    }
}
int stp_video_score(StpAI *ai,StpReadAt read_at,void *source,uint64_t len,const char *format,double *score,StpPixels *best,StpVideoInfo *info,volatile LONG *cancel){
    memset(info,0,sizeof(*info));info->best_ms=-1;info->duration_ms=-1;*score=0;
    if(!read_at||!len||len>INT64_MAX||!format||!cancel)return 0;
    Input input={read_at,source,(int64_t)len,0,cancel,0,ai->analysis_mode==2?GetTickCount64()+8000:0};Scoring s={0};s.ai=ai;s.score=score;s.best=best;s.info=info;
    AVFormatContext *fmt=avformat_alloc_context();AVIOContext *io=NULL;AVCodecContext *codec=NULL;AVPacket *pkt=NULL;AVFrame *frame=NULL,*scratch=NULL;int result=0,opened=0,hw=0;
    const AVInputFormat *demux=av_find_input_format(format);if(!fmt||!demux)goto done;
    unsigned char *buffer=av_malloc(65536);if(!buffer)goto done;
    io=avio_alloc_context(buffer,65536,0,&input,read_packet,NULL,seek_packet);if(!io){av_free(buffer);goto done;}
    fmt->pb=io;fmt->flags|=AVFMT_FLAG_CUSTOM_IO;fmt->interrupt_callback=(AVIOInterruptCB){interrupted,&input};fmt->io_open=deny_open;fmt->probesize=8*1024*1024;fmt->max_analyze_duration=5*AV_TIME_BASE;fmt->max_streams=32;
    if(avformat_open_input(&fmt,NULL,demux,NULL)<0)goto done;opened=1;
    if(avformat_find_stream_info(fmt,NULL)<0)goto done;
    const AVCodec *decoder=NULL;int index=av_find_best_stream(fmt,AVMEDIA_TYPE_VIDEO,-1,-1,&decoder,0);if(index<0||!decoder)goto done;
    s.stream=fmt->streams[index];if(s.stream->disposition&AV_DISPOSITION_ATTACHED_PIC)goto done;
    s.fps=av_guess_frame_rate(fmt,s.stream,NULL);if(fmt->duration!=AV_NOPTS_VALUE&&fmt->duration>=0)info->duration_ms=fmt->duration/1000;
    codec=ds_video_decoder(decoder,s.stream->codecpar,ai->cpu_threads,ai->analysis_mode==1,ai->hardware_video,&hw);if(!codec)goto done;if(ai->analysis_mode==1)s.partial=1;
    pkt=av_packet_alloc();frame=av_frame_alloc();scratch=av_frame_alloc();if(!pkt||!frame||!scratch)goto done;
    int rc=AVERROR_EOF;
    while(!interrupted(&input)&&s.sampler.count<STP_VIDEO_SAMPLE_LIMIT&&(rc=av_read_frame(fmt,pkt))>=0){
        if(pkt->stream_index==index){int sr=avcodec_send_packet(codec,pkt);if(sr<0){s.partial=1;}else {int dr=drain(codec,frame,scratch,&s,&input);if(dr<0){result=-1;goto done;}if(dr!=1){s.partial=1;if(dr==2)break;}}}
        av_packet_unref(pkt);
    }
    if(interrupted(&input)||input.failed||s.sampler.count>=STP_VIDEO_SAMPLE_LIMIT)s.partial=1;
    else if(rc!=AVERROR_EOF)s.partial=1;
    else {if(avcodec_send_packet(codec,NULL)>=0){int dr=drain(codec,frame,scratch,&s,&input);if(dr<0){result=-1;goto done;}if(dr!=1)s.partial=1;}else s.partial=1;}
    if(ai->analysis_mode==2&&best->bgra)result=1;else if(info->samples){best->total=info->samples;result=s.partial?2:1;}
 done:
    sws_freeContext(s.sws);av_frame_free(&scratch);av_frame_free(&frame);av_packet_free(&pkt);avcodec_free_context(&codec);
    if(opened)avformat_close_input(&fmt);else if(fmt)avformat_free_context(fmt);
    if(io){av_freep(&io->buffer);avio_context_free(&io);}return result;
}
static int frame_at_impl(StpReadAt read_at,void *source,uint64_t len,const char *format,int64_t ms,StpPixels *out,int64_t *actual,int gpu,volatile LONG *external_cancel,int quick){
    if(!read_at||!len||len>INT64_MAX||!format||ms<0||!out||!actual)return 0;
    volatile LONG cancel=0;Input input={read_at,source,(int64_t)len,0,external_cancel?external_cancel:&cancel,0,GetTickCount64()+(quick?2000:8000)};
    AVFormatContext *fmt=avformat_alloc_context();AVIOContext *io=NULL;AVCodecContext *codec=NULL;AVPacket *pkt=NULL;AVFrame *f=NULL,*scratch=NULL;int hw=0;struct SwsContext *sws=NULL;int opened=0,ok=0;
    const AVInputFormat *demux=av_find_input_format(format);if(!fmt||!demux)goto done;
    uint8_t *buffer=av_malloc(quick?262144:65536);if(!buffer)goto done;io=avio_alloc_context(buffer,quick?262144:65536,0,&input,read_packet,NULL,seek_packet);if(!io){av_free(buffer);goto done;}
    fmt->pb=io;fmt->flags|=AVFMT_FLAG_CUSTOM_IO;fmt->interrupt_callback=(AVIOInterruptCB){interrupted,&input};fmt->io_open=deny_open;fmt->probesize=quick?512*1024:8*1024*1024;fmt->max_analyze_duration=quick?AV_TIME_BASE/2:5*AV_TIME_BASE;fmt->max_streams=32;
    if(avformat_open_input(&fmt,NULL,demux,NULL)<0)goto done;opened=1;
    const AVCodec *decoder=NULL;int index=-1;
    /* MP4/MOV, AVI and Matroska usually already describe the codec after
       opening. Avoid probing the audio/video payload again for thumbnails. */
    if(quick){
        index=av_find_best_stream(fmt,AVMEDIA_TYPE_VIDEO,-1,-1,&decoder,0);
        if(index>=0&&decoder){AVStream *candidate=fmt->streams[index];
            if(candidate->codecpar->width<=0||candidate->codecpar->height<=0||(candidate->disposition&AV_DISPOSITION_ATTACHED_PIC))index=-1;}
    }
    if(index<0||!decoder){if(avformat_find_stream_info(fmt,NULL)<0)goto done;index=av_find_best_stream(fmt,AVMEDIA_TYPE_VIDEO,-1,-1,&decoder,0);}if(index<0||!decoder)goto done;AVStream *st=fmt->streams[index];if(st->disposition&AV_DISPOSITION_ATTACHED_PIC)goto done;
    codec=ds_video_decoder(decoder,st->codecpar,external_cancel?1:0,0,gpu,&hw);if(!codec)goto done;
    int64_t start=st->start_time==AV_NOPTS_VALUE?0:st->start_time;int64_t target=av_rescale_q(ms,(AVRational){1,1000},st->time_base);if(target<0||target==INT64_MAX||start>INT64_MAX-target)goto done;target+=start;
    if(ms&&av_seek_frame(fmt,index,target,AVSEEK_FLAG_BACKWARD)<0)goto done;avcodec_flush_buffers(codec);pkt=av_packet_alloc();f=av_frame_alloc();scratch=av_frame_alloc();if(!pkt||!f||!scratch)goto done;
    for(unsigned i=0;i<(quick?1024u:20000u)&&!interrupted(&input);i++){
        int read=av_read_frame(fmt,pkt);if(read<0&&read!=AVERROR_EOF)break;int relevant=read==AVERROR_EOF||pkt->stream_index==index;
        int sent=relevant?avcodec_send_packet(codec,read==AVERROR_EOF?NULL:pkt):0;av_packet_unref(pkt);if(!relevant)continue;if(sent<0&&sent!=AVERROR(EAGAIN)&&sent!=AVERROR_EOF)break;
        while(!interrupted(&input)&&avcodec_receive_frame(codec,f)==0){int64_t ts=f->best_effort_timestamp;if(ms==0||(ts!=AV_NOPTS_VALUE&&ts>=target)){
            if(!ds_video_to_cpu(f,scratch))goto done;unsigned w,h;if(f->width<=0||f->height<=0||(int64_t)f->width*f->height>VIDEO_MAX_PIXELS||!stp_fit(f->width,f->height,quick?320u:STP_PREVIEW_SIDE,quick?320u:STP_PREVIEW_SIDE,&w,&h))goto done;
            uint8_t *pixels=malloc((size_t)w*h*4+64);if(!pixels)goto done;sws=sws_getContext(f->width,f->height,(enum AVPixelFormat)f->format,w,h,AV_PIX_FMT_BGRA,SWS_BILINEAR,NULL,NULL,NULL);if(!sws){free(pixels);goto done;}
            uint8_t *dst[4]={pixels,0,0,0};int stride[4]={(int)w*4,0,0,0};if(sws_scale(sws,(const uint8_t *const*)f->data,f->linesize,0,f->height,dst,stride)!=(int)h){free(pixels);goto done;}
            stp_pixels_free(out);*out=(StpPixels){w,h,1,1,pixels};int64_t am=av_rescale_q(ts,st->time_base,(AVRational){1,1000}),sm=av_rescale_q(start,st->time_base,(AVRational){1,1000});*actual=(ts==AV_NOPTS_VALUE||am<sm||(sm<0&&am>INT64_MAX+sm))?-1:am-sm;ok=1;goto done;
        }av_frame_unref(f);}if(read==AVERROR_EOF)break;
    }
done:sws_freeContext(sws);av_frame_free(&scratch);av_frame_free(&f);av_packet_free(&pkt);avcodec_free_context(&codec);if(opened)avformat_close_input(&fmt);else if(fmt)avformat_free_context(fmt);if(io){av_freep(&io->buffer);avio_context_free(&io);}if(!ok&&gpu&&!external_cancel)return frame_at_impl(read_at,source,len,format,ms,out,actual,0,NULL,0);return ok;
}

int stp_video_frame_at_ex(StpReadAt r,void *s,uint64_t n,const char *fmt,int64_t ms,StpPixels *o,int64_t *a,int gpu){return frame_at_impl(r,s,n,fmt,ms,o,a,gpu,NULL,0);}
int stp_video_thumbnail(StpReadAt r,void *s,uint64_t n,const char *fmt,StpPixels *o,int64_t *a,volatile LONG *cancel,int quick){return frame_at_impl(r,s,n,fmt,0,o,a,0,cancel,quick);}
int stp_video_frame_at(StpReadAt r,void *s,uint64_t n,const char *fmt,int64_t ms,StpPixels *o,int64_t *a){return stp_video_frame_at_ex(r,s,n,fmt,ms,o,a,0);}
