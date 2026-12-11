/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_VIDEO_SCAN_H
#define STP_VIDEO_SCAN_H
#include "ai.h"
#include "carve.h"
#include "video_core.h"
#define STP_VIDEO_INTERVAL_MS 3000u
#define STP_VIDEO_SAMPLE_LIMIT 10000u
typedef struct { int64_t best_ms; int64_t duration_ms; unsigned samples; int estimated_time; } StpVideoInfo;
/* Exact, bounded read-at callback. No external URLs or files opened by FFmpeg. */
int stp_video_score(StpAI *ai,StpReadAt read_at,void *source,uint64_t len,const char *format,double *score,StpPixels *best,StpVideoInfo *info,volatile LONG *cancel);
/* Decode a preview frame at or after the requested relative position. */
int stp_video_frame_at(StpReadAt read_at,void *source,uint64_t len,const char *format,int64_t ms,StpPixels *out,int64_t *actual);

int stp_video_frame_at_ex(StpReadAt read_at,void *source,uint64_t len,const char *format,int64_t ms,StpPixels *out,int64_t *actual,int gpu);
/* Cancellable thumbnail attempt; quick mode uses a small probe and timeout. */
int stp_video_thumbnail(StpReadAt r,void *s,uint64_t n,const char *fmt,StpPixels *o,int64_t *a,volatile LONG *cancel,int quick);
#endif
