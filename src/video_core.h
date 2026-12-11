/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_VIDEO_CORE_H
#define STP_VIDEO_CORE_H
#include <stddef.h>
#include <stdint.h>
/* Returns the FFmpeg demuxer name for a plausible video header, or NULL. */
const char *stp_video_format(const unsigned char *b,size_t n);
typedef struct { int64_t first_ms, next_ms, last_ms; unsigned count; int started; } StpVideoSampler;
/* Input timestamp in ms. Returns 1 if due, 0 otherwise. */
int stp_video_sample(StpVideoSampler *s,int64_t ms,unsigned interval);
#endif
