/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "brand.h"
#include "brand_resource.h"
#include "stp_version.h"
static HBITMAP brand_bitmap;
static HFONT brand_title;
HWND stp_brand_create(HWND parent,HINSTANCE instance){
    /* Load the original supplied artwork embedded in the executable. */
    brand_bitmap=(HBITMAP)LoadImageW(instance,MAKEINTRESOURCEW(IDB_STP_BRAND),IMAGE_BITMAP,0,0,LR_CREATEDIBSECTION);
    brand_title=CreateFontW(-24,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
    return CreateWindowExW(0,L"STATIC",L"Discovering Secrets",WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,12,8,728,STP_BRAND_HEIGHT,parent,(HMENU)(INT_PTR)STP_BRAND_ID,instance,NULL);
}
void stp_brand_draw(const DRAWITEMSTRUCT *item){
    HDC dc=item->hDC;RECT r=item->rcItem;
    FillRect(dc,&r,(HBRUSH)GetStockObject(WHITE_BRUSH));
    int width=r.right-r.left,height=r.bottom-r.top;
    int logo_w=width>520?244:width/3,logo_h=height-12;
    int text_x=r.left+12;
    if(brand_bitmap&&logo_w>0&&logo_h>0){
        BITMAP bm={0};
        if(GetObjectW(brand_bitmap,sizeof(bm),&bm)==sizeof(bm)&&bm.bmWidth>0&&bm.bmHeight>0){
            int w=logo_w,h=(int)((LONGLONG)w*bm.bmHeight/bm.bmWidth);
            if(h>logo_h){h=logo_h;w=(int)((LONGLONG)h*bm.bmWidth/bm.bmHeight);}
            HDC mem=CreateCompatibleDC(dc);
            if(mem&&w>0&&h>0){
                HGDIOBJ previous=SelectObject(mem,brand_bitmap);
                if(previous&&previous!=HGDI_ERROR){
                    int old_mode=SetStretchBltMode(dc,HALFTONE);POINT old_origin;
                    SetBrushOrgEx(dc,0,0,&old_origin);
                    StretchBlt(dc,r.left+8+(logo_w-w)/2,r.top+(height-h)/2,w,h,mem,0,0,bm.bmWidth,bm.bmHeight,SRCCOPY);
                    SetBrushOrgEx(dc,old_origin.x,old_origin.y,NULL);if(old_mode)SetStretchBltMode(dc,old_mode);
                    SelectObject(mem,previous);text_x=r.left+logo_w+24;
                }
            }
            if(mem)DeleteDC(mem);
        }
    }
    int old_bk=SetBkMode(dc,TRANSPARENT);COLORREF old_color=SetTextColor(dc,RGB(30,30,30));
    HGDIOBJ old_font=SelectObject(dc,brand_title?brand_title:GetStockObject(DEFAULT_GUI_FONT));
    RECT title={text_x,r.top+20,r.right-8,r.top+53};
    DrawTextW(dc,STP_DISPLAY_TITLE,-1,&title,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));SetTextColor(dc,RGB(75,75,75));
    RECT subtitle={text_x,r.top+58,r.right-8,r.bottom-8};
    DrawTextW(dc,L"Portable  |  Local AI  |  Read-only source",-1,&subtitle,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    if(old_font&&old_font!=HGDI_ERROR)SelectObject(dc,old_font);
    SetTextColor(dc,old_color);SetBkMode(dc,old_bk);
}
void stp_brand_destroy(void){
    if(brand_bitmap){DeleteObject(brand_bitmap);brand_bitmap=NULL;}
    if(brand_title){DeleteObject(brand_title);brand_title=NULL;}
}
