/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_VIDEO_PREVIEW_H
#define STP_VIDEO_PREVIEW_H
#include "stp.h"
void stp_video_preview(HWND owner,const StpResult *r,int gpu);
void stp_video_preview_close(void);
void stp_video_preview_close_result(const StpResult *r);
#endif
