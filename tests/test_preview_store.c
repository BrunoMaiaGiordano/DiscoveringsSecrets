/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "preview_store.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>
static DWORD WINAPI append_worker(void *arg){
    StpStore *s=arg;size_t n=4u*1024u*1024u;unsigned char *b=malloc(n);assert(b);memset(b,0x5a,n);
    for(unsigned i=0;i<8;i++){uint64_t at;assert(stp_store_append(s,b,n,&at));assert(at==15+(uint64_t)i*n);}
    free(b);return 0;
}
int main(void){
    wchar_t dir[MAX_PATH],path[MAX_PATH];assert(GetTempPathW(MAX_PATH,dir));assert(GetTempFileNameW(dir,L"stp",0,path));assert(DeleteFileW(path));
    StpStore *s=stp_store_open(path);assert(s);uint64_t a,b;unsigned char out[16];
    assert(stp_store_append(s,"neutral",7,&a)&&a==0);assert(stp_store_append(s,"pdf-test",8,&b)&&b==7);
    stp_store_retain(s);stp_store_release(s);assert(stp_store_read(s,b,out,8)&&!memcmp(out,"pdf-test",8));assert(stp_store_read(s,a,out,7)&&!memcmp(out,"neutral",7));
    assert(!stp_store_read(s,14,out,2));assert(!stp_store_read(s,UINT64_MAX,out,1));
    HANDLE t=CreateThread(NULL,0,append_worker,s,0,NULL);assert(t);
    for(unsigned i=0;i<512;i++){assert(stp_store_read(s,a,out,7)&&!memcmp(out,"neutral",7));assert(stp_store_read(s,b,out,8)&&!memcmp(out,"pdf-test",8));}
    assert(WaitForSingleObject(t,INFINITE)==WAIT_OBJECT_0);CloseHandle(t);
    assert(stp_store_read(s,15+32u*1024u*1024u-16,out,16));for(unsigned i=0;i<16;i++)assert(out[i]==0x5a);
    uint64_t first,latest;unsigned char pix[4096];memset(pix,0x33,sizeof pix);
    assert(stp_store_append_preview(s,pix,sizeof pix,&first));
    for(unsigned i=0;i<1030;i++){memset(pix,(int)(i&255),sizeof pix);assert(stp_store_append_preview(s,pix,sizeof pix,&latest));}
    assert(stp_store_read(s,first,pix,sizeof pix)&&pix[0]==0x33); /* evicted, disk fallback */
    assert(stp_store_read(s,latest,pix,sizeof pix)&&pix[0]==(1029&255)); /* RAM hit */
    stp_store_release(s);
    assert(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES);return 0;
}
