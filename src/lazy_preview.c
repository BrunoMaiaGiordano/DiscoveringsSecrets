/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "lazy_preview.h"
#include <objbase.h>
#include "deep.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "disk_reader.h"
struct StpPreviewSource { HANDLE handle,audit,destination; int physical; DWORD disk; uint64_t size,extent_offset; unsigned sector; BY_HANDLE_FILE_INFORMATION file_id; CRITICAL_SECTION audit_lock; volatile LONG refs; void *contexts[STP_LAZY_LANES]; };
static int same_file(const BY_HANDLE_FILE_INFORMATION *a,const BY_HANDLE_FILE_INFORMATION *b){
    return a->dwVolumeSerialNumber==b->dwVolumeSerialNumber&&a->nFileIndexHigh==b->nFileIndexHigh&&a->nFileIndexLow==b->nFileIndexLow&&a->nFileSizeHigh==b->nFileSizeHigh&&a->nFileSizeLow==b->nFileSizeLow;
}
int stp_preview_source_matches(StpPreviewSource *s,HANDLE h){
    if(!s||h==INVALID_HANDLE_VALUE)return 0;
    if(s->physical){DWORD disk;uint64_t size,offset;unsigned sector;return stp_block_info(h,s->physical,&size,&sector,&disk,&offset)&&disk==s->disk&&size==s->size&&offset==s->extent_offset&&sector==s->sector;}
    BY_HANDLE_FILE_INFORMATION i;return GetFileInformationByHandle(h,&i)&&same_file(&s->file_id,&i);
}
/* Repeat the physical separation check on the actual preview reader when a
   new decoding context is opened. The destination handle is pinned, not a
   mutable drive letter or a pathname used for media decoding. */
int stp_preview_destination_safe(StpPreviewSource *s,HANDLE reader){
    if(!s)return 0;
    wchar_t *dst=calloc(STP_PATH,sizeof(wchar_t)),*src=s->physical?NULL:calloc(STP_PATH,sizeof(wchar_t));
    int ok=dst&&(s->physical?stp_block_guard(reader,s->physical,s->destination,dst):src&&stp_disk_guard(reader,s->destination,src,dst));
    free(dst);free(src);return ok;
}
int stp_preview_source_audit_open(StpPreviewSource *s,const wchar_t *path){
    if(!s||s->audit!=INVALID_HANDLE_VALUE)return 0;
    s->audit=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(s->audit==INVALID_HANDLE_VALUE)return 0;
    const char *header="event,source_kind,physical_disk,volume_serial,file_index,source_size,locator_kind,offset,inode,sequence,deleted,media_kind,candidate_size,source_verified,cache_hit,sha256_input_image,sha256_preview_pixels,pixel_offset,source_extent_offset\r\n";
    DWORD n=0;return WriteFile(s->audit,header,(DWORD)strlen(header),&n,NULL)&&n==strlen(header);
}
int stp_preview_audit(StpPreviewSource *s,StpFileLocator loc,uint64_t size,const char *event,int guard,int cache_hit,const char *bytes_hash,const char *pixels_hash,uint64_t pixel_offset){
    if(!s||s->audit==INVALID_HANDLE_VALUE)return 0;
    char line[768],disk[32]="",vol[32]="",file[32]="";
    if(s->physical)snprintf(disk,sizeof(disk),"%lu",(unsigned long)s->disk);
    else{snprintf(vol,sizeof(vol),"%08lx",(unsigned long)s->file_id.dwVolumeSerialNumber);snprintf(file,sizeof(file),"%08lx%08lx",(unsigned long)s->file_id.nFileIndexHigh,(unsigned long)s->file_id.nFileIndexLow);}
    int len=snprintf(line,sizeof(line),"%s,%s,%s,%s,%s,%llu,%s,%llu,%llu,%u,%d,%d,%llu,%s,%d,%s,%s,%llu,%llu\r\n",event,s->physical==STP_BLOCK_VOLUME?"volume":s->physical?"physical":"raw_image",disk,vol,file,(unsigned long long)s->size,loc.raw?"raw_bytes":"filesystem_inode",(unsigned long long)loc.fs_offset,(unsigned long long)loc.inode,(unsigned)loc.sequence,loc.deleted,loc.kind,(unsigned long long)size,guard>0?"yes":guard<0?"blocked":"not_checked",cache_hit,bytes_hash?bytes_hash:"",pixels_hash?pixels_hash:"",(unsigned long long)pixel_offset,(unsigned long long)s->extent_offset);
    if(len<=0||len>=(int)sizeof(line))return 0;
    DWORD n=0;EnterCriticalSection(&s->audit_lock);int ok=WriteFile(s->audit,line,(DWORD)len,&n,NULL)&&n==(DWORD)len;LeaveCriticalSection(&s->audit_lock);return ok;
}
StpPreviewSource *stp_preview_source_open(HANDLE h,int physical,HANDLE destination){
    StpPreviewSource *s=calloc(1,sizeof(*s));if(!s)return NULL;
    if(!DuplicateHandle(GetCurrentProcess(),h,GetCurrentProcess(),&s->handle,0,FALSE,DUPLICATE_SAME_ACCESS)){free(s);return NULL;}
    s->physical=physical;s->audit=INVALID_HANDLE_VALUE;s->destination=INVALID_HANDLE_VALUE;
    if(!DuplicateHandle(GetCurrentProcess(),destination,GetCurrentProcess(),&s->destination,0,FALSE,DUPLICATE_SAME_ACCESS))goto fail;
    if(physical){if(!stp_block_info(s->handle,physical,&s->size,&s->sector,&s->disk,&s->extent_offset))goto fail;}
    else{LARGE_INTEGER size;if(!GetFileInformationByHandle(s->handle,&s->file_id)||!GetFileSizeEx(s->handle,&size)||size.QuadPart<=0)goto fail;s->size=(uint64_t)size.QuadPart;}
    InitializeCriticalSection(&s->audit_lock);s->refs=1;return s;
fail:if(s->destination!=INVALID_HANDLE_VALUE)CloseHandle(s->destination);CloseHandle(s->handle);free(s);return NULL;
}
void stp_preview_source_retain(StpPreviewSource *s){if(s)InterlockedIncrement(&s->refs);}
void stp_preview_source_release(StpPreviewSource *s){if(s&&InterlockedDecrement(&s->refs)==0){
#ifdef STP_HAVE_TSK
    for(unsigned i=0;i<STP_LAZY_LANES;i++)stp_deep_preview_context_close(s->contexts[i]);
#endif
    if(s->audit!=INVALID_HANDLE_VALUE)CloseHandle(s->audit);DeleteCriticalSection(&s->audit_lock);CloseHandle(s->destination);CloseHandle(s->handle);free(s);}}
void **stp_preview_source_context(StpPreviewSource *s,unsigned lane){return s&&lane<STP_LAZY_LANES?&s->contexts[lane]:NULL;}
HANDLE stp_preview_source_handle(StpPreviewSource *s){return s->handle;}
int stp_preview_source_physical(StpPreviewSource *s){return s->physical;}
DWORD WINAPI stp_lazy_preview_thread(void *arg){
    StpLazyPreview *t=arg;HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
#ifdef STP_HAVE_TSK
    if(SUCCEEDED(hr)&&stp_deep_preview(t)&&t->source_verified){
        size_t n=stp_pixels_size(&t->pixels);char pixel_hash[65]={0};
        if(n&&!InterlockedCompareExchange(&t->cancel,0,0)&&stp_sha256(t->pixels.bgra,n,pixel_hash)&&stp_store_append_preview(t->store,t->pixels.bgra,n,&t->offset)){
            if(stp_preview_audit(t->source,t->locator,t->size,"decoded",1,0,t->bytes_hash,pixel_hash,t->offset)){t->pixel_len=n;t->ok=1;}
        }
    }
    if(!t->ok)stp_preview_audit(t->source,t->locator,t->size,t->source_blocked==2?"destination_guard_rejected":t->source_blocked?"source_guard_rejected":"preview_unavailable",t->source_blocked?-1:t->source_verified,0,t->bytes_hash,NULL,0);
#endif
    free(t->pixels.bgra);t->pixels.bgra=NULL;if(SUCCEEDED(hr))CoUninitialize();PostMessageW(t->window,STP_WM_LAZY_READY,0,0);return 0;
}
void stp_lazy_preview_dispose(StpLazyPreview *t){if(t){stp_pixels_free(&t->pixels);stp_preview_source_release(t->source);stp_store_release(t->store);free(t);}}
