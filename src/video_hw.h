/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DS_VIDEO_HW_H
#define DS_VIDEO_HW_H
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
/* Each decoder owns its context. A hardware frame is transferred only when needed. */
AVCodecContext *ds_video_decoder(const AVCodec *codec,const AVCodecParameters *par,int threads,int fast,int gpu,int *hw_requested);
int ds_video_to_cpu(AVFrame *frame,AVFrame *scratch);
#endif
