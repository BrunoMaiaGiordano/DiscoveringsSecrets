/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "preview.h"
#include "pdf_scan.h"
#include "thumb_cache.h"
#include <stdio.h>
#include <stdlib.h>
#define TW 112
#define TH 96
static void draw_pixels(HDC dc,const RECT *area,const StpPixels *pix){
    if(!stp_pixels_size(pix))return;
    LONG aw=area->right-area->left,ah=area->bottom-area->top;if(aw<=0||ah<=0)return;
    unsigned w,h;if(!stp_fit(pix->w,pix->h,(unsigned)aw,(unsigned)ah,&w,&h))return;
    BITMAPINFO bi={0};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=(LONG)pix->w;bi.bmiHeader.biHeight=-(LONG)pix->h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
    SetStretchBltMode(dc,HALFTONE);SetBrushOrgEx(dc,0,0,NULL);
    StretchDIBits(dc,area->left+(aw-(LONG)w)/2,area->top+(ah-(LONG)h)/2,(int)w,(int)h,0,0,(int)pix->w,(int)pix->h,pix->bgra,&bi,DIB_RGB_COLORS,SRCCOPY);
}
static LRESULT CALLBACK paint_window(HWND w,UINT m,WPARAM wp,LPARAM lp){
    if(m==WM_NCCREATE){CREATESTRUCTW *cs=(CREATESTRUCTW*)lp;SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)cs->lpCreateParams);return TRUE;}
    if(m==WM_PAINT){StpPreview *p=(StpPreview*)GetWindowLongPtrW(w,GWLP_USERDATA);PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);FillRect(dc,&r,(HBRUSH)(COLOR_WINDOW+1));
        if(p&&p->visible&&p->result&&stp_pixels_size(&p->base))draw_pixels(dc,&r,p->page.bgra?&p->page:&p->base);
        else {const wchar_t *msg=!p||!p->result?L"Select a result":!p->visible?L"Preview hidden":p->result->document?L"File artifact - export to inspect":p->result->preview_state==1?L"Loading preview...":p->result->preview_state==4?L"Select video to retry":p->result->preview_state==3?L"Preview could not be decoded":p->result->preview_source?L"Preview on demand":L"No rendered preview available";SetBkMode(dc,TRANSPARENT);DrawTextW(dc,msg,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);}
        EndPaint(w,&ps);return 0;}
    if(m==WM_ERASEBKGND)return 1;
    return DefWindowProcW(w,m,wp,lp);
}
int stp_preview_init(StpPreview *p,HWND parent,HFONT font,HINSTANCE instance){
    ZeroMemory(p,sizeof(*p));WNDCLASSW c={0};c.lpfnWndProc=paint_window;c.hInstance=instance;c.lpszClassName=L"STPPreviewCanvas";c.hCursor=LoadCursorW(NULL,IDC_ARROW);
    if(!RegisterClassW(&c)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return 0;
    p->image=CreateWindowExW(WS_EX_CLIENTEDGE,c.lpszClassName,L"",WS_CHILD|WS_VISIBLE,0,0,0,0,parent,NULL,instance,p);
    p->text=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_MULTILINE|ES_READONLY|WS_VSCROLL|ES_AUTOVSCROLL,0,0,0,0,parent,NULL,instance,NULL);
    if(!p->image||!p->text)return 0;SendMessageW(p->text,WM_SETFONT,(WPARAM)font,TRUE);stp_preview_show(p,NULL,0);return 1;
}
void stp_preview_layout(StpPreview *p,int x,int y,int w,int h){
    if(!p->image||!p->text||w<=0||h<80)return;int img=h*65/100;if(img>h-70)img=h-70;
    MoveWindow(p->image,x,y,w,img,TRUE);MoveWindow(p->text,x,y+img+6,w,h-img-6,TRUE);InvalidateRect(p->image,NULL,FALSE);
}
static void preview_info(StpPreview *p,const StpResult *r,int visible){
    p->result=r;p->visible=visible;if(p->image)InvalidateRect(p->image,NULL,FALSE);if(!p->text)return;
    if(!r){SetWindowTextW(p->text,L"Select a result. Thumbnails and viewer are hidden until enabled.");return;}
    wchar_t info[1200],score[32],page[128];if(r->score>=0)swprintf_s(score,32,L"%.1f%%",r->score*100);else wcscpy_s(score,32,L"--");
    const StpPixels *shown=p->page.bgra?&p->page:&p->base;
    if(r->video&&r->video_best_ms>=0)swprintf_s(page,128,L"Video: best frame at %.3f s%ls\r\nDuration: %.3f s (-1 = unknown)",(double)r->video_best_ms/1000,r->video_estimated_time?L" (estimated)":L"",r->video_duration_ms<0?-1.0:(double)r->video_duration_ms/1000);
    else if(stp_pixels_size(shown))swprintf_s(page,128,L"%ls %u / %u (%ls)\r\nPreview: %u x %u",r->pdf?L"PDF page":L"Frame",shown->index,shown->total,p->page.bgra?L"manual page":r->score<0?L"unclassified preview":L"highest score sampled",shown->w,shown->h);
    else if(r->document)wcscpy_s(page,128,L"File artifact: no rendered preview or AI. Export to inspect.");
    else wcscpy_s(page,128,!visible?L"Preview hidden.":r->preview_state==1?L"Loading preview in background...":r->preview_state==4?L"Quick video preview unavailable; select for extended decoding.":r->preview_state==3?L"Preview failed: unreadable, changed, unsupported or read limit.":r->preview_source?L"Preview pending.":L"Preview unavailable (unsupported or no cached pixels).");
    swprintf_s(info,1200,L"Status: %ls\r\nNSFW score: %ls\r\nBytes: %llu | Samples scored: %u\r\n%ls\r\nSHA-256: %hs\r\n\r\nPath: ",r->status,score,(unsigned long long)r->bytes,r->frames,page,r->hash);
    size_t count=wcslen(info)+wcslen(r->path)+1;wchar_t *full=malloc(count*sizeof(*full));if(full){wcscpy_s(full,count,info);wcscat_s(full,count,r->path);SetWindowTextW(p->text,full);free(full);}else SetWindowTextW(p->text,info);
}
void stp_preview_show(StpPreview *p,const StpResult *r,int visible){stp_pixels_free(&p->page);stp_pixels_free(&p->base);if(visible&&r)stp_result_pixels(r,&p->base);preview_info(p,r,visible);}
int stp_preview_page(StpPreview *p,int step){
    if(!p->visible||!p->result||!p->result->pdf_len)return 0;
    const StpPixels *cur=p->page.bgra?&p->page:&p->base;int64_t target=(int64_t)cur->index+step;
    if(target<1||target>cur->total)return 0;
    StpPixels next={0};BYTE *bytes=malloc(p->result->pdf_len);if(!bytes)return 0;
    int ok=stp_store_read(p->result->store,p->result->pdf_offset,bytes,p->result->pdf_len)&&stp_pdf_render_page(bytes,p->result->pdf_len,(unsigned)target,&next);free(bytes);if(!ok)return 0;
    stp_pixels_free(&p->page);p->page=next;preview_info(p,p->result,1);return 1;
}
static HBITMAP thumb_bitmap(const StpPixels *pix,int kind){
    int video=kind==1;
    HDC screen=GetDC(NULL);if(!screen)return NULL;HDC mem=CreateCompatibleDC(screen);HBITMAP bmp=CreateCompatibleBitmap(screen,TW,TH);ReleaseDC(NULL,screen);
    if(!mem||!bmp){if(mem)DeleteDC(mem);if(bmp)DeleteObject(bmp);return NULL;}
    HGDIOBJ old=SelectObject(mem,bmp);RECT r={0,0,TW,TH};FillRect(mem,&r,(HBRUSH)(COLOR_WINDOW+1));
    if(video)r.right-=17;
    if(kind==2){
        RECT paper={TW/2-19,9,TW/2+19,TH-24};
        FillRect(mem,&paper,(HBRUSH)GetStockObject(WHITE_BRUSH));FrameRect(mem,&paper,(HBRUSH)GetStockObject(GRAY_BRUSH));
        for(int y=paper.top+9;y<paper.bottom-4;y+=8){MoveToEx(mem,paper.left+6,y,NULL);LineTo(mem,paper.right-6,y);}
        RECT label={0,TH-20,TW,TH};SetBkMode(mem,TRANSPARENT);DrawTextW(mem,L"File",-1,&label,DT_CENTER|DT_SINGLELINE);
    }else if(stp_pixels_size(pix))draw_pixels(mem,&r,pix);else {SetBkMode(mem,TRANSPARENT);DrawTextW(mem,video?L"Video\npreview":L"Image\npreview",-1,&r,DT_CENTER|DT_WORDBREAK);}
    if(video){RECT strip={TW-17,0,TW,TH};FillRect(mem,&strip,(HBRUSH)GetStockObject(BLACK_BRUSH));for(int y=4;y<TH-5;y+=12){RECT hole={TW-13,y,TW-4,y+6};FillRect(mem,&hole,(HBRUSH)GetStockObject(WHITE_BRUSH));}}
    SelectObject(mem,old);DeleteDC(mem);return bmp;
}
HIMAGELIST stp_thumbs_create(void){HIMAGELIST im=ImageList_Create(TW,TH,ILC_COLOR24,1,16);if(!im)return NULL;HBITMAP b=thumb_bitmap(NULL,0);if(!b||ImageList_Add(im,b,NULL)<0){if(b)DeleteObject(b);ImageList_Destroy(im);return NULL;}DeleteObject(b);b=thumb_bitmap(NULL,1);if(!b||ImageList_Add(im,b,NULL)!=1){if(b)DeleteObject(b);ImageList_Destroy(im);return NULL;}DeleteObject(b);b=thumb_bitmap(NULL,2);if(!b||ImageList_Add(im,b,NULL)!=2){if(b)DeleteObject(b);ImageList_Destroy(im);return NULL;}DeleteObject(b);return im;}
int stp_thumb_replace(HIMAGELIST im,unsigned slot,const StpPixels *pix,int video){
    if(!im||slot>=STP_THUMB_SLOTS||!stp_pixels_size(pix))return 0;
    HBITMAP b=thumb_bitmap(pix,video);if(!b)return 0;
    int idx=(int)slot+3;int count=ImageList_GetImageCount(im);
    int ok=idx<count?ImageList_Replace(im,idx,b,NULL):idx==count&&ImageList_Add(im,b,NULL)==idx;
    DeleteObject(b);return ok?idx:0;
}

/* One modeless, read-only detached viewer. Parent closes it before freeing results. */
#include "brand_resource.h"
typedef struct {StpPreview view;const StpResult *result;int allow_pages,owned;HWND back,next;} Detached;
static HWND detached_window;
void stp_detached_close(void){if(detached_window)DestroyWindow(detached_window);}
static void detached_buttons(Detached *d){const StpPixels *px=d->view.page.bgra?&d->view.page:&d->view.base;EnableWindow(d->back,d->allow_pages&&d->result->pdf_len&&px->index>1);EnableWindow(d->next,d->allow_pages&&d->result->pdf_len&&px->index<px->total);}
void stp_detached_refresh(const StpResult *r,int allow_pdf_pages){
    if(!detached_window)return;Detached *d=(Detached*)GetWindowLongPtrW(detached_window,GWLP_USERDATA);
    if(d&&d->result==r){d->allow_pages=allow_pdf_pages;stp_preview_show(&d->view,r,1);detached_buttons(d);}
}
static LRESULT CALLBACK detached_proc(HWND w,UINT m,WPARAM wp,LPARAM lp){
    Detached *d=(Detached*)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(m==WM_NCCREATE){d=((CREATESTRUCTW*)lp)->lpCreateParams;SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)d);}
    if(!d)return DefWindowProcW(w,m,wp,lp);
    switch(m){
    case WM_CREATE:{HINSTANCE h=GetModuleHandleW(NULL);HFONT f=(HFONT)GetStockObject(DEFAULT_GUI_FONT);
        if(!stp_preview_init(&d->view,w,f,h))return -1;
        d->back=CreateWindowW(L"BUTTON",L"< Page",WS_CHILD|WS_VISIBLE,12,8,100,26,w,(HMENU)(INT_PTR)1,h,NULL);
        d->next=CreateWindowW(L"BUTTON",L"Page >",WS_CHILD|WS_VISIBLE,120,8,100,26,w,(HMENU)(INT_PTR)2,h,NULL);
        SendMessageW(d->back,WM_SETFONT,(WPARAM)f,TRUE);SendMessageW(d->next,WM_SETFONT,(WPARAM)f,TRUE);
        stp_preview_show(&d->view,d->result,1);detached_buttons(d);return 0;}
    case WM_SIZE: stp_preview_layout(&d->view,12,42,(int)LOWORD(lp)-24,(int)HIWORD(lp)-54);return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)lp)->ptMinTrackSize.x=420;((MINMAXINFO*)lp)->ptMinTrackSize.y=340;return 0;
    case WM_COMMAND: if(d->allow_pages&&(LOWORD(wp)==1||LOWORD(wp)==2)){stp_preview_page(&d->view,LOWORD(wp)==1?-1:1);detached_buttons(d);}return 0;
    case WM_CLOSE:DestroyWindow(w);return 0;
    case WM_NCDESTROY: if(detached_window==w)detached_window=NULL;stp_pixels_free(&d->view.base);stp_pixels_free(&d->view.page);SetWindowLongPtrW(w,GWLP_USERDATA,0);if(d->owned)free(d);return DefWindowProcW(w,m,wp,lp);
    }
    return DefWindowProcW(w,m,wp,lp);
}
void stp_detached_preview(HWND owner,const StpResult *r,int allow_pdf_pages){
    if(!r||!r->pixel_len)return;stp_detached_close();Detached *d=calloc(1,sizeof(*d));if(!d)return;d->result=r;d->allow_pages=allow_pdf_pages;
    WNDCLASSW c={0};c.lpfnWndProc=detached_proc;c.hInstance=GetModuleHandleW(NULL);c.lpszClassName=L"DSDetachedPreview";c.hCursor=LoadCursorW(NULL,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);c.hIcon=LoadIconW(c.hInstance,MAKEINTRESOURCEW(IDI_DS_APP));
    if(!RegisterClassW(&c)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS){free(d);return;}
    HWND w=CreateWindowW(c.lpszClassName,L"Discovering Secrets - Read-only preview",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,820,700,owner,NULL,c.hInstance,d);
    if(!w){free(d);return;}d->owned=1;detached_window=w;ShowWindow(w,SW_SHOW);
}
