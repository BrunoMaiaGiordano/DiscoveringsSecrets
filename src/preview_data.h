/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_PREVIEW_DATA_H
#define STP_PREVIEW_DATA_H
#include <stddef.h>
#define STP_PREVIEW_SIDE 640u
typedef struct { unsigned w,h,index,total; unsigned char *bgra; } StpPixels;
int stp_fit(unsigned w,unsigned h,unsigned maxw,unsigned maxh,unsigned *ow,unsigned *oh);
void stp_pixels_free(StpPixels *p);
size_t stp_pixels_size(const StpPixels *p);
#endif
