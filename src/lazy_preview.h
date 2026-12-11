/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DS_LAZY_PREVIEW_H
#define DS_LAZY_PREVIEW_H
#include "stp.h"
StpPreviewSource *stp_preview_source_open(HANDLE source,int physical,HANDLE destination);
int stp_preview_source_matches(StpPreviewSource *s,HANDLE reader);
int stp_preview_destination_safe(StpPreviewSource *s,HANDLE reader);
int stp_preview_source_audit_open(StpPreviewSource *s,const wchar_t *path);
int stp_preview_audit(StpPreviewSource *s,StpFileLocator loc,uint64_t size,const char *event,int guard,int cache_hit,const char *bytes_hash,const char *pixels_hash,uint64_t pixel_offset);
void stp_preview_source_retain(StpPreviewSource *s);
void stp_preview_source_release(StpPreviewSource *s);
HANDLE stp_preview_source_handle(StpPreviewSource *s);
int stp_preview_source_physical(StpPreviewSource *s);
#define STP_LAZY_LANES 5
#define STP_LAZY_VIDEO_LANE 3
#define STP_LAZY_VIDEO_BACKGROUND 4
#define STP_WM_LAZY_READY (WM_APP+13)
void **stp_preview_source_context(StpPreviewSource *s,unsigned lane);
typedef struct { HWND window; unsigned lane; StpPreviewSource *source; StpFileLocator locator; StpStore *store; uint64_t size,offset; size_t pixel_len; StpPixels pixels; int64_t actual; volatile LONG cancel; int ok,source_verified,source_blocked; char bytes_hash[65]; } StpLazyPreview;
DWORD WINAPI stp_lazy_preview_thread(void *arg);
void stp_lazy_preview_dispose(StpLazyPreview *task);
#endif
