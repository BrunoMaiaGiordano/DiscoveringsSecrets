/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "preview_store.h"
#include <stdlib.h>
#include <wchar.h>
#include <string.h>
#define PREVIEW_RAM_BYTES (512u*1024u*1024u)
#define PREVIEW_RAM_SLOTS 4096u
typedef struct {uint64_t offset;size_t size;unsigned char *data;} RamPreview;
struct StpStore { HANDLE file; CRITICAL_SECTION lock; volatile LONG refs; volatile LONG64 end; SRWLOCK ram_lock; RamPreview ram[PREVIEW_RAM_SLOTS]; unsigned first,count; size_t ram_bytes; };
StpStore *stp_store_open(const wchar_t *path){
    StpStore *s=calloc(1,sizeof(*s));if(!s)return NULL;
    s->file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE|FILE_FLAG_RANDOM_ACCESS|FILE_FLAG_OVERLAPPED,NULL);
    if(s->file==INVALID_HANDLE_VALUE){free(s);return NULL;}
    InitializeCriticalSection(&s->lock);InitializeSRWLock(&s->ram_lock);s->refs=1;return s;
}
void stp_store_retain(StpStore *s){if(s)InterlockedIncrement(&s->refs);}
void stp_store_release(StpStore *s){if(s&&InterlockedDecrement(&s->refs)==0){for(unsigned i=0;i<PREVIEW_RAM_SLOTS;i++){if(s->ram[i].data){SecureZeroMemory(s->ram[i].data,s->ram[i].size);free(s->ram[i].data);}}CloseHandle(s->file);DeleteCriticalSection(&s->lock);free(s);}}
/* Positioned I/O: the viewer no longer shares a seek pointer or waits for
   the writer's full multi-megabyte append. The published end excludes any
   incomplete append. Each operation has its own event and buffer lifetime. */
static int transfer(StpStore *s,uint64_t off,void *buf,size_t n,int write){
    HANDLE event=CreateEventW(NULL,TRUE,FALSE,NULL);if(!event)return 0;
    unsigned char *p=buf;int success=1;
    while(n){DWORD want=n>1048576?1048576:(DWORD)n,got=0;
        OVERLAPPED ov={0};ov.Offset=(DWORD)off;ov.OffsetHigh=(DWORD)(off>>32);ov.hEvent=event;ResetEvent(event);
        BOOL ok=write?WriteFile(s->file,p,want,NULL,&ov):ReadFile(s->file,p,want,NULL,&ov);
        if(!ok&&GetLastError()!=ERROR_IO_PENDING){success=0;break;}
        if(!GetOverlappedResult(s->file,&ov,&got,TRUE)||!got||got>want){success=0;break;}
        p+=got;n-=got;off+=got;
    }CloseHandle(event);return success;
}
int stp_store_append(StpStore *s,const void *data,size_t n,uint64_t *off){
    if(!s||!data||!n||!off)return 0;EnterCriticalSection(&s->lock);
    uint64_t end=(uint64_t)InterlockedCompareExchange64(&s->end,0,0);
    int ok=n<=INT64_MAX-end&&transfer(s,end,(void*)data,n,1);
    if(ok){*off=end;InterlockedExchange64(&s->end,(LONG64)(end+n));}LeaveCriticalSection(&s->lock);return ok;
}
int stp_store_append_preview(StpStore *s,const void *data,size_t n,uint64_t *off){
    if(!stp_store_append(s,data,n,off))return 0;
    if(n>PREVIEW_RAM_BYTES)return 1;
    unsigned char *copy=malloc(n);if(!copy)return 1;memcpy(copy,data,n);
    AcquireSRWLockExclusive(&s->ram_lock);
    while(s->count&&(s->count==PREVIEW_RAM_SLOTS||n>PREVIEW_RAM_BYTES-s->ram_bytes)){
        RamPreview *old=&s->ram[s->first];s->ram_bytes-=old->size;SecureZeroMemory(old->data,old->size);free(old->data);memset(old,0,sizeof(*old));s->first=(s->first+1)%PREVIEW_RAM_SLOTS;--s->count;
    }
    unsigned i=(s->first+s->count)%PREVIEW_RAM_SLOTS;s->ram[i]=(RamPreview){*off,n,copy};s->ram_bytes+=n;++s->count;
    ReleaseSRWLockExclusive(&s->ram_lock);return 1;
}
int stp_store_read(StpStore *s,uint64_t off,void *data,size_t n){
    if(!s||!data||!n)return 0;uint64_t end=(uint64_t)InterlockedCompareExchange64(&s->end,0,0);
    if(off>end||n>end-off)return 0;
    AcquireSRWLockShared(&s->ram_lock);
    for(unsigned k=0;k<s->count;k++){RamPreview *p=&s->ram[(s->first+k)%PREVIEW_RAM_SLOTS];if(p->offset==off&&p->size==n){memcpy(data,p->data,n);ReleaseSRWLockShared(&s->ram_lock);return 1;}}
    ReleaseSRWLockShared(&s->ram_lock);return transfer(s,off,data,n,0);
}

int stp_store_parent(StpStore *s,wchar_t *out,size_t cap){
    if(!s||!out||cap>32768||cap<2)return 0;
    DWORD n=GetFinalPathNameByHandleW(s->file,out,(DWORD)cap,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
    if(!n||n>=cap||wcsncmp(out,L"\\\\?\\Volume{",11))return 0;
    wchar_t *p=wcsrchr(out,L'\\');if(!p)return 0;p[1]=0;return 1;
}
