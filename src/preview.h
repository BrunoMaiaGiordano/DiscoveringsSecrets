/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_PREVIEW_H
#define STP_PREVIEW_H
#include "stp.h"
#include <commctrl.h>
typedef struct {
    HWND image,text;
    const StpResult *result;
    StpPixels base,page;
    int visible;
} StpPreview;
int stp_preview_init(StpPreview *p,HWND parent,HFONT font,HINSTANCE instance);
void stp_preview_layout(StpPreview *p,int x,int y,int w,int h);
void stp_preview_show(StpPreview *p,const StpResult *r,int visible);
int stp_preview_page(StpPreview *p,int step);
void stp_detached_preview(HWND owner,const StpResult *r,int allow_pdf_pages);
void stp_detached_close(void);
void stp_detached_refresh(const StpResult *r,int allow_pdf_pages);
HIMAGELIST stp_thumbs_create(void);
int stp_thumb_replace(HIMAGELIST images,unsigned slot,const StpPixels *pix,int video);
#endif
