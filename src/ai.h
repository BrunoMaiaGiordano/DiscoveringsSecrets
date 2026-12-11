/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_AI_H
#define STP_AI_H
#include "stp.h"
#include "preview_data.h"
#include <wincodec.h>
#include <onnxruntime_c_api.h>
typedef struct { const OrtApi *api; OrtEnv *env; OrtSession *session; OrtMemoryInfo *memory; IWICImagingFactory *wic; int analysis_mode, gpu_active, hardware_video, cpu_threads; HMODULE gpu_module; const wchar_t *model; } StpAI;
int stp_ai_open(StpAI *ai,const wchar_t *model,int analysis_mode,int use_gpu,int cpu_threads);
void stp_ai_close(StpAI *ai);
/* 1 scored, 0 unsupported or bad image, -1 inference failure, 2 partial (frame cap). */
int stp_ai_image(StpAI *ai,const BYTE *bytes,size_t len,double *score,unsigned *frames,StpPixels *best);
int stp_ai_bgra(StpAI *ai,const BYTE *bgra,unsigned w,unsigned h,double *score);
#endif
