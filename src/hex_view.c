/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hex_view.h"
#include <stdio.h>
#include <stdlib.h>
#include <wctype.h>
#include <errno.h>
#define HEX_PAGE 4096u
typedef struct {StpStore *store;uint64_t base,len,pos;HWND text,offset,info;HFONT mono;int owned;} Hex;
static HWND hex_window;
static HWND child(HWND w,LPCWSTR cls,LPCWSTR name,DWORD style,int x,int y,int width,int height,int id){
    HWND h=CreateWindowExW(0,cls,name,WS_CHILD|WS_VISIBLE|style,x,y,width,height,w,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
    if(h)SendMessageW(h,WM_SETFONT,(WPARAM)GetStockObject(DEFAULT_GUI_FONT),TRUE);return h;
}
static void render(HWND w,Hex *s){
    BYTE data[HEX_PAGE];size_t n=(size_t)(s->len-s->pos>HEX_PAGE?HEX_PAGE:s->len-s->pos);
    wchar_t off[32];swprintf_s(off,32,L"%016llX",(unsigned long long)s->pos);SetWindowTextW(s->offset,off);
    if(!n||!stp_store_read(s->store,s->base+s->pos,data,n)){SetWindowTextW(s->text,L"Read failed or empty page.");return;}
    size_t cap=((n+15)/16)*90+1;wchar_t *buf=calloc(cap,sizeof(*buf));if(!buf)return;size_t p=0;
    for(size_t i=0;i<n;i+=16){int k=swprintf_s(buf+p,cap-p,L"%016llX  ",(unsigned long long)(s->pos+i));if(k<0)break;p+=k;
        for(size_t j=0;j<16;j++){k= i+j<n?swprintf_s(buf+p,cap-p,L"%02X ",(unsigned)data[i+j]):swprintf_s(buf+p,cap-p,L"   ");if(k<0)goto end;p+=k;}
        buf[p++]=L' ';buf[p++]=L'|';for(size_t j=i;j<i+16&&j<n;j++)buf[p++]=data[j]>=32&&data[j]<127?(wchar_t)data[j]:L'.';buf[p++]=L'|';buf[p++]=L'\r';buf[p++]=L'\n';buf[p]=0;
    }
end:SetWindowTextW(s->text,buf);SendMessageW(s->text,EM_SETSEL,0,0);SendMessageW(s->text,EM_SCROLLCARET,0,0);free(buf);SecureZeroMemory(data,sizeof(data));
    EnableWindow(GetDlgItem(w,1),s->pos>0);EnableWindow(GetDlgItem(w,2),s->len-s->pos>HEX_PAGE);
}
static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM wp,LPARAM lp){
    Hex *s=(void*)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(m==WM_NCCREATE){s=((CREATESTRUCTW*)lp)->lpCreateParams;SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)s);return TRUE;}
    if(!s)return DefWindowProcW(w,m,wp,lp);
    switch(m){
    case WM_CREATE:
        child(w,L"BUTTON",L"< Previous",0,8,8,92,25,1);child(w,L"BUTTON",L"Next >",0,104,8,92,25,2);
        child(w,L"STATIC",L"Offset (hex):",0,206,12,90,20,0);s->offset=child(w,L"EDIT",L"0",WS_BORDER|ES_AUTOHSCROLL,298,8,170,25,3);SendMessageW(s->offset,EM_SETLIMITTEXT,18,0);
        child(w,L"BUTTON",L"Go",0,472,8,55,25,4);child(w,L"BUTTON",L"Copy page",0,535,8,95,25,5);
        s->info=child(w,L"STATIC",L"",SS_LEFT,8,40,780,38,0);s->text=child(w,L"EDIT",L"",WS_BORDER|WS_VSCROLL|WS_HSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOHSCROLL|ES_AUTOVSCROLL|ES_NOHIDESEL,8,82,780,420,6);
        if(!s->text||!s->offset||!s->info)return -1;
        s->mono=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,FIXED_PITCH|FF_MODERN,L"Consolas");
        SendMessageW(s->text,WM_SETFONT,(WPARAM)(s->mono?s->mono:GetStockObject(ANSI_FIXED_FONT)),TRUE);SendMessageW(s->text,EM_SETLIMITTEXT,65536,0);render(w,s);return 0;
    case WM_SIZE:if(s->text){MoveWindow(s->info,8,40,LOWORD(lp)>16?LOWORD(lp)-16:1,38,TRUE);MoveWindow(s->text,8,82,LOWORD(lp)>16?LOWORD(lp)-16:1,HIWORD(lp)>90?HIWORD(lp)-90:1,TRUE);}return 0;
    case WM_GETMINMAXINFO:((MINMAXINFO*)lp)->ptMinTrackSize.x=660;((MINMAXINFO*)lp)->ptMinTrackSize.y=270;return 0;
    case WM_COMMAND:switch(LOWORD(wp)){
        case 1:s->pos=s->pos>HEX_PAGE?s->pos-HEX_PAGE:0;render(w,s);break;
        case 2:if(s->len-s->pos>HEX_PAGE){s->pos+=HEX_PAGE;render(w,s);}break;
        case 4:{wchar_t v[32],*end;GetWindowTextW(s->offset,v,32);if(!iswxdigit(v[0]))goto invalid;errno=0;unsigned long long p=wcstoull(v,&end,16);if(errno||*end||p>=s->len)goto invalid;s->pos=p;render(w,s);break;invalid:MessageBoxW(w,L"Enter a hexadecimal offset inside the file.",L"HEX",MB_OK|MB_ICONWARNING);break;}
        case 5:SendMessageW(s->text,EM_SETSEL,0,-1);SendMessageW(s->text,WM_COPY,0,0);break;
        }return 0;
    case WM_CLOSE:DestroyWindow(w);return 0;
    case WM_NCDESTROY:if(hex_window==w)hex_window=NULL;if(s->mono)DeleteObject(s->mono);if(s->owned){stp_store_release(s->store);free(s);}SetWindowLongPtrW(w,GWLP_USERDATA,0);break;
    }return DefWindowProcW(w,m,wp,lp);
}
void stp_hex_close(void){if(hex_window)DestroyWindow(hex_window);}
void stp_hex_open(HWND owner,const StpResult *r){
    if(!r||!r->store||!r->original_len||!r->hash[0])return;
    stp_hex_close();Hex *s=calloc(1,sizeof(*s));if(!s)return;s->store=r->store;s->base=r->original_offset;s->len=r->original_len;stp_store_retain(s->store);
    WNDCLASSW c={0};c.lpfnWndProc=proc;c.hInstance=GetModuleHandleW(NULL);c.lpszClassName=L"DSHexViewer";c.hCursor=LoadCursorW(NULL,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);RegisterClassW(&c);
    HWND w=CreateWindowExW(0,c.lpszClassName,L"Discovering Secrets | HEX - read only",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,900,580,owner,NULL,c.hInstance,s);
    if(!w){stp_store_release(s->store);free(s);return;}s->owned=1;hex_window=w;
    wchar_t info[256];swprintf_s(info,256,L"Original retained bytes: %llu\r\nSHA-256: %hs",(unsigned long long)s->len,r->hash);SetWindowTextW(s->info,info);ShowWindow(w,SW_SHOW);
}
