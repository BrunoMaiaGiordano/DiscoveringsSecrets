/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video_hw.h"
#include <libavutil/pixdesc.h>
static enum AVPixelFormat choose_format(AVCodecContext *c,const enum AVPixelFormat *formats){
    if(c->hw_device_ctx)for(const enum AVPixelFormat *p=formats;*p!=AV_PIX_FMT_NONE;++p)if(*p==AV_PIX_FMT_D3D11)return *p;
    return avcodec_default_get_format(c,formats);
}
AVCodecContext *ds_video_decoder(const AVCodec *decoder,const AVCodecParameters *par,int threads,int fast,int gpu,int *hw_requested){
    *hw_requested=0;
    for(int attempt=gpu?1:0;attempt>=0;--attempt){
        AVCodecContext *c=avcodec_alloc_context3(decoder);if(!c)return NULL;
        if(avcodec_parameters_to_context(c,par)<0){avcodec_free_context(&c);return NULL;}
        c->max_pixels=4096LL*4096LL;c->thread_count=threads;if(fast)c->skip_frame=AVDISCARD_NONKEY;
        if(attempt){
            int supported=0;for(int i=0;;++i){const AVCodecHWConfig *cfg=avcodec_get_hw_config(decoder,i);if(!cfg)break;if((cfg->methods&AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)&&cfg->device_type==AV_HWDEVICE_TYPE_D3D11VA&&cfg->pix_fmt==AV_PIX_FMT_D3D11){supported=1;break;}}
            if(!supported||av_hwdevice_ctx_create(&c->hw_device_ctx,AV_HWDEVICE_TYPE_D3D11VA,NULL,NULL,0)<0){avcodec_free_context(&c);continue;}
            c->get_format=choose_format;c->thread_count=1;
        }
        if(avcodec_open2(c,decoder,NULL)>=0){*hw_requested=attempt;return c;}
        avcodec_free_context(&c);
    }return NULL;
}
int ds_video_to_cpu(AVFrame *frame,AVFrame *scratch){
    const AVPixFmtDescriptor *d=av_pix_fmt_desc_get((enum AVPixelFormat)frame->format);
    if(!d)return 0;if(!(d->flags&AV_PIX_FMT_FLAG_HWACCEL))return 1;
    av_frame_unref(scratch);if(av_hwframe_transfer_data(scratch,frame,0)<0||av_frame_copy_props(scratch,frame)<0){av_frame_unref(scratch);return 0;}
    av_frame_unref(frame);av_frame_move_ref(frame,scratch);return 1;
}
