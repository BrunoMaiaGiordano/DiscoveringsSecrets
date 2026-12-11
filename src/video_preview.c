/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video_preview.h"
#include "video_scan.h"
#include "video_player.h"
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "brand_resource.h"
#define VP_BACK 1
#define VP_NEXT 2
#define VP_BEST 3
#define VP_SEEK 4
#define VP_CLOSE 5
#define VP_BEGIN 6
#define VP_PLAY 7
typedef struct {const StpResult *r;const char *format;StpPixels pixels;int64_t position;HWND text,seek;int owned,gpu;} Preview;
static HWND video_window;
void stp_video_preview_close_result(const StpResult *r){if(video_window){Preview *p=(Preview*)GetWindowLongPtrW(video_window,GWLP_USERDATA);if(p&&p->r==r)stp_video_preview_close();}}
void stp_video_preview_close(void){ds_video_player_close();if(video_window)DestroyWindow(video_window);}
static int rd(void *ctx,uint64_t off,unsigned char *b,size_t n){const StpResult *r=ctx;return off<=r->original_len&&n<=r->original_len-off&&stp_store_read(r->store,r->original_offset+off,b,n);}
static void frame(HWND w,Preview *p,int64_t ms){if(ms<0)ms=0;if(p->r->video_duration_ms>0&&ms>=p->r->video_duration_ms)ms=p->r->video_duration_ms-1;SetWindowTextW(p->text,L"Decoding frame...");UpdateWindow(p->text);int64_t actual=-1;
    if(stp_video_frame_at_ex(rd,(void*)p->r,p->r->original_len,p->format,ms,&p->pixels,&actual,p->gpu)){p->position=actual>=0?actual:ms;wchar_t t[180];swprintf_s(t,180,L"Frame: %.3f s   |   Duration: %.3f s   |   Read-only, no audio",(double)actual/1000,(double)p->r->video_duration_ms/1000);SetWindowTextW(p->text,t);if(p->r->video_duration_ms>0)SendMessageW(p->seek,TBM_SETPOS,TRUE,(LPARAM)((double)p->position*1000/p->r->video_duration_ms));InvalidateRect(w,NULL,TRUE);}else{SetWindowTextW(p->text,L"Frame unavailable (seek, decoder or timeout). Previous frame unchanged.");}}
static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM wp,LPARAM lp){Preview *p=(Preview*)GetWindowLongPtrW(w,GWLP_USERDATA);if(m==WM_NCCREATE){p=((CREATESTRUCTW*)lp)->lpCreateParams;SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)p);}if(!p)return DefWindowProcW(w,m,wp,lp);
    if(m==WM_CREATE){HINSTANCE h=GetModuleHandleW(NULL);p->text=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE,12,12,700,22,w,NULL,h,NULL);p->seek=CreateWindowW(TRACKBAR_CLASSW,L"",WS_CHILD|WS_VISIBLE|TBS_HORZ,12,430,690,30,w,(HMENU)VP_SEEK,h,NULL);SendMessageW(p->seek,TBM_SETRANGE,TRUE,MAKELONG(0,1000));EnableWindow(p->seek,p->r->video_duration_ms>0);const wchar_t *names[]={L"- 5 s",L"+ 5 s",L"Saved preview frame",L"Close",L"Start"};int ids[]={VP_BACK,VP_NEXT,VP_BEST,VP_CLOSE,VP_BEGIN};for(int i=0;i<5;i++)CreateWindowW(L"BUTTON",names[i],WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,12+i*138,465,130,28,w,(HMENU)(INT_PTR)ids[i],h,NULL);CreateWindowW(L"BUTTON",L"Play with audio...",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,12,500,200,28,w,(HMENU)VP_PLAY,h,NULL);return 0;}
    if(m==WM_COMMAND){switch(LOWORD(wp)){case VP_BACK:frame(w,p,p->position-5000);break;case VP_NEXT:frame(w,p,p->position+5000);break;case VP_BEST:frame(w,p,p->r->video_best_ms);break;case VP_BEGIN:frame(w,p,0);break;case VP_PLAY:if(!ds_video_play(w,p->r,p->format,p->gpu,p->position))MessageBoxW(w,L"Verified retained video required.",L"Playback",MB_OK|MB_ICONWARNING);break;case VP_CLOSE:DestroyWindow(w);break;}return 0;}
    if(m==STP_WM_PLAYER_ERROR){MessageBoxW(w,L"Playback could not start. The video may be incomplete or the decoder or audio/video backend unavailable. Try the frame preview or disable hardware video decoding.",L"Playback error",MB_OK|MB_ICONWARNING);return 0;}
    if(m==WM_HSCROLL&&(HWND)lp==p->seek&&LOWORD(wp)==TB_ENDTRACK&&p->r->video_duration_ms>0){frame(w,p,(int64_t)((double)SendMessageW(p->seek,TBM_GETPOS,0,0)*p->r->video_duration_ms/1000));return 0;}
    if(m==WM_PAINT){PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT r={12,40,702,425};FillRect(dc,&r,(HBRUSH)GetStockObject(BLACK_BRUSH));if(p->pixels.bgra){unsigned a,b;if(stp_fit(p->pixels.w,p->pixels.h,690,385,&a,&b)){BITMAPINFO bi={0};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=p->pixels.w;bi.bmiHeader.biHeight=-(LONG)p->pixels.h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;StretchDIBits(dc,12+(690-a)/2,40+(385-b)/2,a,b,0,0,p->pixels.w,p->pixels.h,p->pixels.bgra,&bi,DIB_RGB_COLORS,SRCCOPY);}}EndPaint(w,&ps);return 0;}
    if(m==WM_NCDESTROY){if(video_window==w)video_window=NULL;stp_pixels_free(&p->pixels);SetWindowLongPtrW(w,GWLP_USERDATA,0);if(p->owned)free(p);return DefWindowProcW(w,m,wp,lp);}
    return DefWindowProcW(w,m,wp,lp);
}
void stp_video_preview(HWND owner,const StpResult *r,int gpu){if(!r||!r->original_len)return;unsigned char head[512];size_t n=r->original_len<sizeof(head)?(size_t)r->original_len:sizeof(head);if(!rd((void*)r,0,head,n))return;const char *format=stp_video_format(head,n);if(!format){MessageBoxW(owner,L"Unsupported video format.",L"Video preview",MB_OK);return;}stp_video_preview_close();Preview *p=calloc(1,sizeof(*p));if(!p)return;p->r=r;p->format=format;p->gpu=gpu;WNDCLASSW c={0};c.lpfnWndProc=proc;c.hInstance=GetModuleHandleW(NULL);c.lpszClassName=L"DSVideoPreview";c.hCursor=LoadCursorW(NULL,IDC_ARROW);c.hIcon=LoadIconW(c.hInstance,MAKEINTRESOURCEW(IDI_DS_APP));c.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);if(!RegisterClassW(&c)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS){free(p);return;}HWND w=CreateWindowW(c.lpszClassName,L"Discovering Secrets - Video frame preview",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,735,595,owner,NULL,c.hInstance,p);if(!w){free(p);return;}p->owned=1;video_window=w;SetWindowTextW(w,r->path);ShowWindow(w,SW_SHOW);if(r->pixel_len&&stp_result_pixels(r,&p->pixels)){p->position=r->video_best_ms>=0?r->video_best_ms:0;wchar_t t[180];swprintf_s(t,180,L"Cached frame: %.3f s | Duration: %.3f s | Read-only, no audio",(double)p->position/1000,(double)r->video_duration_ms/1000);SetWindowTextW(p->text,t);if(r->video_duration_ms>0)SendMessageW(p->seek,TBM_SETPOS,TRUE,(LPARAM)((double)p->position*1000/r->video_duration_ms));InvalidateRect(w,NULL,TRUE);}else frame(w,p,0);}
