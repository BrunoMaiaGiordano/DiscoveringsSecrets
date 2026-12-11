/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DS_VIDEO_PLAYER_H
#define DS_VIDEO_PLAYER_H
#include "stp.h"
int ds_video_can_play(const StpResult *r);
int ds_video_play(HWND owner,const StpResult *r,const char *format,int gpu,int64_t position);
void ds_video_player_close(void);
#endif
