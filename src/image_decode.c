/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "image_decode.h"
#include "image_formats.h"
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <limits.h>
#include <errno.h>
#include <libavutil/error.h>
#include <stdlib.h>
#include <string.h>
/* Direct still-image decoder: no URLs, external files, demuxer probing or child process. */
int stp_image_decode_fallback(const unsigned char *data,size_t len,StpPixels *out){
    const char *f=stp_image_format(data,len),*name=NULL;
    if(!f||!out||!len||len>INT_MAX)return 0;
    if(!strcmp(f,"tga"))name="targa";
    else if(!strcmp(f,"pcx"))name="pcx";
    else if(!strcmp(f,"psd"))name="psd";
    else if(!strcmp(f,"jp2")||!strcmp(f,"j2k"))name="jpeg2000";
    else if(!strcmp(f,"jxl"))name="libjxl";
    else if(!strcmp(f,"webp"))name="webp";
    else if(!strcmp(f,"tif"))name="tiff";
    else if(!strcmp(f,"jpg"))name="mjpeg";
    else if(!strcmp(f,"png"))name="png";
    else if(!strcmp(f,"bmp"))name="bmp";
    if(!name)return 0;
    const AVCodec *dec=avcodec_find_decoder_by_name(name);if(!dec)return 0;
    AVCodecContext *c=avcodec_alloc_context3(dec);AVPacket *pkt=av_packet_alloc();AVFrame *frame=av_frame_alloc();struct SwsContext *scale=NULL;unsigned char *pixels=NULL;int ok=0;
    if(!c||!pkt||!frame)goto done;
    c->max_pixels=50000000;c->thread_count=2;
    if(avcodec_open2(c,dec,NULL)<0||av_new_packet(pkt,(int)len)<0)goto done;
    memcpy(pkt->data,data,len);
    if(avcodec_send_packet(c,pkt)<0)goto done;
    int r=avcodec_receive_frame(c,frame);if(r==AVERROR(EAGAIN)){if(avcodec_send_packet(c,NULL)<0)goto done;r=avcodec_receive_frame(c,frame);}if(r<0)goto done;
    unsigned w,h;if(frame->width<=0||frame->height<=0||(int64_t)frame->width*frame->height>50000000||!stp_fit((unsigned)frame->width,(unsigned)frame->height,STP_PREVIEW_SIDE,STP_PREVIEW_SIDE,&w,&h))goto done;
    scale=sws_getContext(frame->width,frame->height,(enum AVPixelFormat)frame->format,(int)w,(int)h,AV_PIX_FMT_BGRA,SWS_BILINEAR,NULL,NULL,NULL);if(!scale)goto done;
    pixels=malloc((size_t)w*h*4+64);if(!pixels)goto done;
    unsigned char *dst[4]={pixels,NULL,NULL,NULL};int stride[4]={(int)w*4,0,0,0};
    if(sws_scale(scale,(const uint8_t *const*)frame->data,frame->linesize,0,frame->height,dst,stride)!=(int)h)goto done;
    stp_pixels_free(out);*out=(StpPixels){w,h,1,1,pixels};pixels=NULL;ok=1;
done:free(pixels);sws_freeContext(scale);av_frame_free(&frame);av_packet_free(&pkt);avcodec_free_context(&c);return ok;
}
