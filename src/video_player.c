/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Read-only playback from a bounded retained stream or filesystem locator.
   SDL owns its window/audio on the playback worker; no input path or URL. */
#include "video_player.h"
#include "video_hw.h"
#include "lazy_preview.h"
#include "video_core.h"
#ifdef STP_HAVE_TSK
#include "deep.h"
#endif
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <libavformat/avformat.h>
#include <libavutil/mem.h>
#include <libavutil/mathematics.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
typedef struct {StpStore *store;StpPreviewSource *source;StpFileLocator locator;
#ifdef STP_HAVE_TSK
StpPlaybackReader *reader;
#endif
uint64_t offset,len,pos;const char *format;int gpu;int64_t start;volatile LONG stop;HWND owner;} Job;
static HANDLE player_thread;static Job *player_job;
static int interrupted(void *v){return InterlockedCompareExchange(&((Job*)v)->stop,0,0)!=0;}
static int read_at(Job *j,uint64_t off,uint8_t *b,size_t n){
    if(interrupted(j)||off>j->len||n>j->len-off)return 0;
#ifdef STP_HAVE_TSK
    if(j->reader)return stp_playback_reader_read(j->reader,off,b,n);
#endif
    return j->store&&stp_store_read(j->store,j->offset+off,b,n);
}
static int input_read(void *v,uint8_t *b,int n){Job *j=v;if(interrupted(j))return AVERROR_EXIT;if(n<=0)return AVERROR(EINVAL);if(j->pos>=j->len)return AVERROR_EOF;if((uint64_t)n>j->len-j->pos)n=(int)(j->len-j->pos);if(!read_at(j,j->pos,b,(size_t)n))return AVERROR(EIO);j->pos+=n;return n;}
static int64_t input_seek(void *v,int64_t off,int whence){Job *j=v;whence&=~AVSEEK_FORCE;if(whence==AVSEEK_SIZE)return (int64_t)j->len;int64_t base=whence==SEEK_SET?0:whence==SEEK_CUR?(int64_t)j->pos:whence==SEEK_END?(int64_t)j->len:-1;if(base<0||off < -base||off>(int64_t)j->len-base)return AVERROR(EINVAL);j->pos=(uint64_t)(base+off);return (int64_t)j->pos;}
static int deny_open(AVFormatContext *f,AVIOContext **io,const char *url,int flags,AVDictionary **o){(void)f;(void)io;(void)url;(void)flags;(void)o;return AVERROR(EACCES);}
typedef struct {Job *j;SDL_Window *window;SDL_Renderer *renderer;SDL_Texture *texture;SDL_AudioDeviceID audio;int paused,step,mute,volume,full,seek,tw,th;int64_t position,seek_ms,clock_ms;ULONGLONG clock_tick;double speed;int failed,eof;} Player;
static void events(Player *p){SDL_Event e;while(SDL_PollEvent(&e)){if(e.type==SDL_QUIT|| (e.type==SDL_WINDOWEVENT&&e.window.event==SDL_WINDOWEVENT_CLOSE)){InterlockedExchange(&p->j->stop,1);continue;}if(e.type!=SDL_KEYDOWN||e.key.repeat)continue;switch(e.key.keysym.sym){case SDLK_ESCAPE:case SDLK_q:InterlockedExchange(&p->j->stop,1);break;case SDLK_SPACE:case SDLK_p:if(p->eof){p->seek=1;p->seek_ms=0;p->paused=0;p->eof=0;}else p->paused=!p->paused;p->step=0;p->clock_ms=p->position;p->clock_tick=GetTickCount64();if(p->audio)SDL_PauseAudioDevice(p->audio,p->paused);break;case SDLK_s:p->paused=1;p->step=1;if(p->audio){SDL_PauseAudioDevice(p->audio,1);SDL_ClearQueuedAudio(p->audio);}break;case SDLK_LEFT:case SDLK_RIGHT:p->seek=1;p->seek_ms=p->position+(e.key.keysym.sym==SDLK_LEFT?-5000:5000);if(p->seek_ms<0)p->seek_ms=0;break;case SDLK_HOME:p->seek=1;p->seek_ms=0;break;case SDLK_m:p->mute=!p->mute;if(p->audio)SDL_ClearQueuedAudio(p->audio);break;case SDLK_UP:if(p->volume<100)p->volume+=10;break;case SDLK_DOWN:if(p->volume>0)p->volume-=10;break;case SDLK_f:p->full=!p->full;SDL_SetWindowFullscreen(p->window,p->full?SDL_WINDOW_FULLSCREEN_DESKTOP:0);break;default:break;}}}
static int active(Player *p){events(p);return !interrupted(p->j)&&!p->seek;}
static void wait_video(Player *p,int64_t ms){while(active(p)&&!p->step){if(p->paused){SDL_Delay(10);continue;}int64_t now=p->clock_ms+(int64_t)(GetTickCount64()-p->clock_tick);if(ms<=now+5)break;SDL_Delay(5);}}
static int64_t timestamp(AVFrame *f,AVStream *s,int64_t origin,int64_t fallback){int64_t ts=f->best_effort_timestamp;if(ts==AV_NOPTS_VALUE)return fallback;int64_t ms=av_rescale_q(ts,s->time_base,(AVRational){1,1000});if(ms<origin||(origin<0&&ms>INT64_MAX+origin))return fallback;return ms-origin;}
static int picture(Player *p,AVFrame *frame,AVFrame *scratch,struct SwsContext **sws,int64_t ms){
    if(!ds_video_to_cpu(frame,scratch)||frame->width<=0||frame->height<=0||(int64_t)frame->width*frame->height>4096LL*4096LL)return 0;
    unsigned w,h;if(!stp_fit(frame->width,frame->height,1280,720,&w,&h))return 0;
    if(!p->texture||p->tw!=(int)w||p->th!=(int)h){if(p->texture)SDL_DestroyTexture(p->texture);p->texture=SDL_CreateTexture(p->renderer,SDL_PIXELFORMAT_BGRA32,SDL_TEXTUREACCESS_STREAMING,w,h);p->tw=w;p->th=h;}if(!p->texture)return 0;
    *sws=sws_getCachedContext(*sws,frame->width,frame->height,(enum AVPixelFormat)frame->format,w,h,AV_PIX_FMT_BGRA,SWS_BILINEAR,NULL,NULL,NULL);if(!*sws)return 0;
    uint8_t *buf=av_malloc((size_t)w*h*4+64);if(!buf)return 0;uint8_t *d[]={buf,NULL,NULL,NULL};int stride[]={(int)w*4,0,0,0};int ok=sws_scale(*sws,(const uint8_t *const*)frame->data,frame->linesize,0,frame->height,d,stride)==(int)h;
    if(ms>p->position&&ms-p->position>60000){p->clock_ms=ms;p->clock_tick=GetTickCount64();}wait_video(p,ms);if(ok&&active(p)){SDL_UpdateTexture(p->texture,NULL,buf,(int)w*4);int dw=0,dh=0;SDL_GetRendererOutputSize(p->renderer,&dw,&dh);unsigned a,b;if(dw>0&&dh>0&&stp_fit(w,h,dw,dh,&a,&b)){SDL_Rect r={(dw-(int)a)/2,(dh-(int)b)/2,(int)a,(int)b};SDL_RenderClear(p->renderer);SDL_RenderCopy(p->renderer,p->texture,NULL,&r);SDL_RenderPresent(p->renderer);}p->position=ms;p->step=0;char title[200];snprintf(title,sizeof(title),"Discovering Secrets | %.3f s | Space Pause | Arrows Seek/Volume | F Fullscreen | M Mute | S Frame",ms/1000.0);SDL_SetWindowTitle(p->window,title);}av_free(buf);return ok;
}
static int sound(Player *p,SwrContext **swr,AVFrame *f){
    if(!p->audio||p->step||p->mute)return 1;
    if(f->sample_rate<=0||f->sample_rate>384000||f->nb_samples<=0||f->nb_samples>384000||f->ch_layout.nb_channels<=0||f->ch_layout.nb_channels>32)return 0;
    if(!*swr){AVChannelLayout out=AV_CHANNEL_LAYOUT_STEREO;if(swr_alloc_set_opts2(swr,&out,AV_SAMPLE_FMT_S16,48000,&f->ch_layout,(enum AVSampleFormat)f->format,f->sample_rate,0,NULL)<0||swr_init(*swr)<0)return 0;}
    int n=swr_get_out_samples(*swr,f->nb_samples);if(n<=0||n>480000)return 0;int16_t *buf=av_malloc((size_t)n*4);if(!buf)return 0;uint8_t *dst[]={(uint8_t*)buf};n=swr_convert(*swr,dst,n,(const uint8_t**)f->extended_data,f->nb_samples);if(n<0){av_free(buf);return 0;}for(int i=0;i<n*2;i++)buf[i]=(int16_t)((int)buf[i]*p->volume/100);
    while(active(p)&&!p->paused&&SDL_GetQueuedAudioSize(p->audio)>48000u*4u/2u)SDL_Delay(5);
    if(active(p)&&!p->paused)SDL_QueueAudio(p->audio,buf,(Uint32)n*4);av_free(buf);return 1;
}
static DWORD WINAPI run_player(void *v){
    Job *j=v;Player p={0};p.j=j;p.volume=70;p.speed=1;AVFormatContext *fmt=avformat_alloc_context();AVIOContext *io=NULL;AVCodecContext *vc=NULL,*ac=NULL;AVPacket *pkt=NULL;AVFrame *frame=NULL,*scratch=NULL;struct SwsContext *sws=NULL;SwrContext *swr=NULL;int opened=0,initialized=0,hw=0,vi=-1,ai=-1,played=0;const AVCodec *vd=NULL,*ad=NULL;
    if(!fmt)goto done;
#ifdef STP_HAVE_TSK
    if(j->source){j->reader=stp_playback_reader_open(j->source,j->locator,j->len,&j->stop);if(!j->reader)goto done;}
#endif
    unsigned char head[512];size_t hn=j->len<sizeof(head)?(size_t)j->len:sizeof(head);
    if(!read_at(j,0,head,hn))goto done;
    j->format=stp_video_format(head,hn);if(!j->format)goto done;
    uint8_t *buffer=av_malloc(65536);if(!buffer)goto done;io=avio_alloc_context(buffer,65536,0,j,input_read,NULL,input_seek);if(!io){av_free(buffer);goto done;}
    fmt->pb=io;fmt->flags|=AVFMT_FLAG_CUSTOM_IO;fmt->io_open=deny_open;fmt->interrupt_callback=(AVIOInterruptCB){interrupted,j};fmt->max_streams=32;fmt->probesize=8*1024*1024;fmt->max_analyze_duration=5*AV_TIME_BASE;
    const AVInputFormat *demux=av_find_input_format(j->format);if(!demux||avformat_open_input(&fmt,NULL,demux,NULL)<0)goto done;opened=1;if(avformat_find_stream_info(fmt,NULL)<0)goto done;
    vi=av_find_best_stream(fmt,AVMEDIA_TYPE_VIDEO,-1,-1,&vd,0);if(vi<0||!vd||fmt->streams[vi]->disposition&AV_DISPOSITION_ATTACHED_PIC)goto done;
    vc=ds_video_decoder(vd,fmt->streams[vi]->codecpar,0,0,j->gpu,&hw);if(!vc)goto done;
    ai=av_find_best_stream(fmt,AVMEDIA_TYPE_AUDIO,-1,vi,&ad,0);if(ai>=0&&ad){ac=avcodec_alloc_context3(ad);if(!ac||avcodec_parameters_to_context(ac,fmt->streams[ai]->codecpar)<0||avcodec_open2(ac,ad,NULL)<0)avcodec_free_context(&ac);}
    SDL_SetMainReady();if(SDL_InitSubSystem(SDL_INIT_VIDEO|SDL_INIT_AUDIO)<0){if(SDL_InitSubSystem(SDL_INIT_VIDEO)<0)goto done;}initialized=1;p.window=SDL_CreateWindow("Discovering Secrets | Video playback",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,960,540,SDL_WINDOW_RESIZABLE);if(!p.window)goto done;p.renderer=SDL_CreateRenderer(p.window,-1,SDL_RENDERER_ACCELERATED);if(!p.renderer)p.renderer=SDL_CreateRenderer(p.window,-1,SDL_RENDERER_SOFTWARE);if(!p.renderer)goto done;
    if(ac){SDL_AudioSpec want={0};want.freq=48000;want.format=AUDIO_S16SYS;want.channels=2;want.samples=1024;p.audio=SDL_OpenAudioDevice(NULL,0,&want,NULL,0);if(p.audio)SDL_PauseAudioDevice(p.audio,0);else SDL_SetWindowTitle(p.window,"Discovering Secrets | Audio unavailable");}
    pkt=av_packet_alloc();frame=av_frame_alloc();scratch=av_frame_alloc();if(!pkt||!frame||!scratch)goto done;
    int64_t origin=fmt->start_time==AV_NOPTS_VALUE?0:fmt->start_time/1000;p.seek=j->start>0;p.seek_ms=j->start;p.clock_tick=GetTickCount64();
    while(!interrupted(j)){
        events(&p);if(interrupted(j))break;
        if(p.seek){int64_t ms=p.seek_ms;p.eof=0;if(ms>INT64_MAX/1000||origin>INT64_MAX/1000-ms)ms=0;if(av_seek_frame(fmt,-1,(ms+origin)*1000,AVSEEK_FLAG_BACKWARD)>=0){avcodec_flush_buffers(vc);if(ac)avcodec_flush_buffers(ac);swr_free(&swr);if(p.audio)SDL_ClearQueuedAudio(p.audio);p.position=ms;p.clock_ms=ms;p.clock_tick=GetTickCount64();}p.seek=0;}
        if(p.paused&&!p.step){SDL_Delay(10);continue;}
        int ret=av_read_frame(fmt,pkt);if(ret<0){
            if(ret!=AVERROR_EOF){p.failed=1;break;}
            while(p.audio&&SDL_GetQueuedAudioSize(p.audio)&&!interrupted(j)&&!p.seek&&!p.paused){events(&p);SDL_Delay(10);}
            if(!played){p.failed=1;break;}
            if(!p.seek&&!interrupted(j)){p.eof=1;p.paused=1;if(p.audio)SDL_PauseAudioDevice(p.audio,1);
                SDL_SetWindowTitle(p.window,"Discovering Secrets | End of video | Space: replay | Home: start | Esc: close");
                while(p.eof&&!p.seek&&!interrupted(j)){events(&p);SDL_Delay(20);}if(p.seek){p.paused=0;if(p.audio)SDL_PauseAudioDevice(p.audio,0);}}
            continue;
        }
        int video=pkt->stream_index==vi;AVCodecContext *c=video?vc:pkt->stream_index==ai?ac:NULL;int sr=c?avcodec_send_packet(c,pkt):0;av_packet_unref(pkt);if(!c)continue;
        if(sr<0&&sr!=AVERROR(EAGAIN)){if(video&&hw){avcodec_free_context(&vc);vc=ds_video_decoder(vd,fmt->streams[vi]->codecpar,0,0,0,&hw);if(!vc)goto done;p.seek=1;p.seek_ms=p.position;}continue;}
        while(active(&p)&&avcodec_receive_frame(c,frame)==0){if(video){int64_t ms=timestamp(frame,fmt->streams[vi],origin,p.position+33);if(ms>=p.clock_ms-100){if(!picture(&p,frame,scratch,&sws,ms)){av_frame_unref(frame);if(hw){avcodec_free_context(&vc);vc=ds_video_decoder(vd,fmt->streams[vi]->codecpar,0,0,0,&hw);if(!vc)goto done;p.seek=1;p.seek_ms=p.position;break;}p.failed=1;goto done;}played=1;}}else if(!sound(&p,&swr,frame)){if(p.audio){SDL_CloseAudioDevice(p.audio);p.audio=0;}swr_free(&swr);}av_frame_unref(frame);if(p.paused&&!p.step)break;}
    }
    while(p.audio&&SDL_GetQueuedAudioSize(p.audio)&&!interrupted(j)){events(&p);if(p.paused||p.seek)break;SDL_Delay(10);}
 done:if(!interrupted(j)&&(!played||p.failed)){
        if(p.window){if(p.audio){SDL_PauseAudioDevice(p.audio,1);SDL_ClearQueuedAudio(p.audio);}SDL_SetWindowTitle(p.window,"Discovering Secrets | Playback failed or unsupported | Esc: close");while(!interrupted(j)){events(&p);SDL_Delay(25);}}
        else PostMessageW(j->owner,STP_WM_PLAYER_ERROR,0,0);
    }
    if(p.audio)SDL_CloseAudioDevice(p.audio);if(p.texture)SDL_DestroyTexture(p.texture);if(p.renderer)SDL_DestroyRenderer(p.renderer);if(p.window)SDL_DestroyWindow(p.window);if(initialized)SDL_QuitSubSystem(SDL_INIT_VIDEO|SDL_INIT_AUDIO);swr_free(&swr);sws_freeContext(sws);av_frame_free(&frame);av_frame_free(&scratch);av_packet_free(&pkt);avcodec_free_context(&vc);avcodec_free_context(&ac);if(opened)avformat_close_input(&fmt);else if(fmt)avformat_free_context(fmt);if(io){av_freep(&io->buffer);avio_context_free(&io);}
#ifdef STP_HAVE_TSK
    stp_playback_reader_close(j->reader);j->reader=NULL;
#endif
    return 0;
}
static void release_job(Job *j){if(j){stp_store_release(j->store);stp_preview_source_release(j->source);free(j);}}
void ds_video_player_close(void){if(player_thread){InterlockedExchange(&player_job->stop,1);CancelSynchronousIo(player_thread);WaitForSingleObject(player_thread,INFINITE);CloseHandle(player_thread);release_job(player_job);player_thread=NULL;player_job=NULL;}}
int ds_video_can_play(const StpResult *r){
    if(!r||!r->video)return 0;
    if(r->store&&r->original_len&&r->original_len<=INT64_MAX&&!r->pending&&r->hash[0])return 1;
#ifdef STP_HAVE_TSK
    if(r->preview_source&&r->locator.kind==2&&r->bytes&&r->bytes<=INT64_MAX)return 1;
#endif
    return 0;
}
int ds_video_play(HWND owner,const StpResult *r,const char *format,int gpu,int64_t position){
    if(!ds_video_can_play(r))return 0;
    ds_video_player_close();Job *j=calloc(1,sizeof(*j));if(!j)return 0;
    if(r->store&&r->original_len&&r->original_len<=INT64_MAX&&!r->pending&&r->hash[0]){
        j->store=r->store;stp_store_retain(j->store);j->offset=r->original_offset;j->len=r->original_len;
    }else{
        j->source=r->preview_source;stp_preview_source_retain(j->source);j->locator=r->locator;j->len=r->bytes;
    }
    j->format=format;j->gpu=gpu;j->start=position;j->owner=owner;player_job=j;player_thread=CreateThread(NULL,0,run_player,j,0,NULL);
    if(!player_thread){release_job(j);player_job=NULL;return 0;}return 1;
}
