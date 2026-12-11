/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "evidence.h"
#include "iso_pack.h"
#include "core.h"
#include "export_path.h"
#include "deep.h"
#include <archive_entry.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {StpResult *r;volatile LONG *cancel;} Region;
static int region_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){Region *p=ctx;return !InterlockedCompareExchange(p->cancel,0,0)&&at<=p->r->original_len&&n<=p->r->original_len-at&&stp_store_read(p->r->store,p->r->original_offset+at,buf,n);}
static int mem_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){memcpy(buf,(unsigned char*)ctx+(size_t)at,n);return 1;}
static int put(HANDLE h,const void *data,size_t len){const unsigned char *p=data;while(len){DWORD n=0,want=(DWORD)(len>65536?65536:len);if(!WriteFile(h,p,want,&n,NULL)||!n)return 0;p+=n;len-=n;}return 1;}
static int stop(StpExport *j){return InterlockedCompareExchange(&j->cancel,0,0)!=0;}
static char *utf8(const wchar_t *w){int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w,-1,NULL,0,NULL,NULL);char *s=n>0?malloc(n):NULL;if(s&&!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w,-1,s,n,NULL,NULL)){free(s);return NULL;}return s;}
static wchar_t *filename(const StpResult *r,size_t index){return stp_export_flat_path(r->path,r->video?2:r->pdf?3:r->document?r->document+2:r->media?1:0,index+1); }
static wchar_t *join(const wchar_t *dir,const wchar_t *name){size_t a=wcslen(dir),b=wcslen(name);if(a+b+2>=STP_PATH)return NULL;wchar_t *p=malloc((a+b+2)*sizeof(*p));if(p)swprintf_s(p,a+b+2,L"%ls%ls%ls",dir,a&&dir[a-1]==L'\\'?L"":L"\\",name);return p;}
static HANDLE create(const wchar_t *dir,const wchar_t *name){wchar_t *p=join(dir,name);if(!p)return INVALID_HANDLE_VALUE;HANDLE h=CreateFileW(p,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);free(p);return h;}
/* Directory is newly created on the validated destination. Never traverse reparse points. */
static HANDLE create_tree(const wchar_t *dir,const wchar_t *name){wchar_t *p=join(dir,name);if(!p)return INVALID_HANDLE_VALUE;HANDLE h=INVALID_HANDLE_VALUE;for(wchar_t *q=p+wcslen(dir)+1;*q;q++){if(*q==L'/')*q=L'\\';if(*q==L'\\'){*q=0;if(!CreateDirectoryW(p,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)goto done;DWORD a=GetFileAttributesW(p);if(a==INVALID_FILE_ATTRIBUTES||!(a&FILE_ATTRIBUTE_DIRECTORY)||(a&FILE_ATTRIBUTE_REPARSE_POINT))goto done;*q=L'\\';}}h=CreateFileW(p,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);done:free(p);return h;}
static int loose(HANDLE h,Region *r){unsigned char *b=malloc(1048576);uint64_t pos=0;int ok=b!=NULL;while(ok&&pos<r->r->original_len){size_t n=(size_t)(r->r->original_len-pos>1048576?1048576:r->r->original_len-pos);ok=region_read(r,pos,b,n)&&put(h,b,n);pos+=n;}char hash[65];if(ok)ok=FlushFileBuffers(h)&&stp_hash_handle(h,hash)&&!strcmp(hash,r->r->hash);free(b);return ok;}
static la_ssize_t archive_out(struct archive *a,void *ctx,const void *b,size_t n){(void)a;return put((HANDLE)ctx,b,n)?(la_ssize_t)n:-1;}
typedef struct{HANDLE h;unsigned char buf[65536];} IsoInput;
static la_ssize_t archive_in(struct archive *a,void *ctx,const void **out){(void)a;IsoInput *p=ctx;DWORD got=0;*out=p->buf;return ReadFile(p->h,p->buf,sizeof(p->buf),&got,NULL)?(la_ssize_t)got:-1;}
static int make_manifest(StpExport *j,char **out,size_t *size){size_t cap=256,used=0;char *s=malloc(cap);if(!s)return 0;const char *head="export_name,sha256_source_at_scan_or_export,sha256_verified_destination_bytes,size,original_path\r\n";used=strlen(head);memcpy(s,head,used);for(size_t i=0;i<j->count;i++){StpResult *r=j->items[i];wchar_t *w=filename(r,i);char *name=w?utf8(w):NULL,*u=utf8(r->path);free(w);if(!name||!u||stop(j)){free(name);free(u);goto fail;}size_t n=strlen(name)*2+4,m=strlen(u)*2+4;char *x=malloc(n),*y=malloc(m);if(!x||!y||!stp_csv_field(name,x,n)||!stp_csv_field(u,y,m)){free(name);free(u);free(x);free(y);goto fail;}free(name);free(u);char tail[180];snprintf(tail,sizeof(tail),",%s,%s,%llu,",r->hash,r->hash,(unsigned long long)r->original_len);size_t need=used+strlen(x)+strlen(y)+strlen(tail)+3;if(need>cap){size_t grown=cap<=SIZE_MAX/2?cap*2:need;if(grown<need)grown=need;char *p=realloc(s,grown);if(!p){free(x);free(y);goto fail;}s=p;cap=grown;}int k=snprintf(s+used,cap-used,"%s%s%s\r\n",x,tail,y);free(x);free(y);if(k<0)goto fail;used+=(size_t)k;}*out=s;*size=used;return 1;fail:free(s);return 0;}
/* ISO writer may use temporary backing storage. Limit its temp path to the
   previously validated destination; no fallback to the default system TEMP. */
static int iso_write_verify(StpExport *j,HANDLE h,const wchar_t *dir,const char *manifest,size_t manifest_len){
    struct archive *a=NULL;int ok=0;unsigned char *seen=NULL;wchar_t old_temp[STP_PATH],old_tmp[STP_PATH],old_dir[STP_PATH],actual[STP_PATH];
    DWORD nt=GetEnvironmentVariableW(L"TEMP",old_temp,STP_PATH),np=GetEnvironmentVariableW(L"TMP",old_tmp,STP_PATH),nd=GetEnvironmentVariableW(L"TMPDIR",old_dir,STP_PATH);
    if(nt>=STP_PATH||np>=STP_PATH||nd>=STP_PATH)return 0;
    if(!SetEnvironmentVariableW(L"TEMP",dir)||!SetEnvironmentVariableW(L"TMP",dir)||!SetEnvironmentVariableW(L"TMPDIR",dir))goto restore;
    DWORD got=GetTempPathW(STP_PATH,actual);if(!got||got>=STP_PATH)goto restore;
    /* Compare actual temp directory with the requested directory by handle identity. */
    HANDLE t=INVALID_HANDLE_VALUE,d=INVALID_HANDLE_VALUE;BY_HANDLE_FILE_INFORMATION ti,di;
    int same=stp_open_folder(actual,&t)&&stp_open_folder(dir,&d)&&GetFileInformationByHandle(t,&ti)&&GetFileInformationByHandle(d,&di)&&ti.dwVolumeSerialNumber==di.dwVolumeSerialNumber&&ti.nFileIndexHigh==di.nFileIndexHigh&&ti.nFileIndexLow==di.nFileIndexLow;
    if(t!=INVALID_HANDLE_VALUE)CloseHandle(t);if(d!=INVALID_HANDLE_VALUE)CloseHandle(d);if(!same)goto restore;
    a=archive_write_new();if(!a)goto restore;
    if(archive_write_set_format_iso9660(a)!=ARCHIVE_OK||archive_write_set_format_option(a,"iso9660","iso-level","3")!=ARCHIVE_OK||archive_write_open(a,h,NULL,archive_out,NULL)!=ARCHIVE_OK)goto restore;
    for(size_t i=0;i<j->count;i++){Region r={j->items[i],&j->cancel};wchar_t *w=filename(r.r,i);char *name=w?utf8(w):NULL;free(w);int good=name&&!stop(j)&&stp_iso_entry(a,name,r.r->original_len,region_read,&r);free(name);if(!good)goto restore;PostMessageW(j->window,STP_WM_EXPORT_PROGRESS,(WPARAM)(i+1),(LPARAM)j->count);}
    if(!stp_iso_entry(a,"MANIFEST.CSV",manifest_len,mem_read,(void*)manifest)||archive_write_close(a)!=ARCHIVE_OK)goto restore;
    archive_write_free(a);a=NULL;if(!FlushFileBuffers(h))goto restore;
    LARGE_INTEGER z;z.QuadPart=0;if(!SetFilePointerEx(h,z,NULL,FILE_BEGIN))goto restore;
    IsoInput in={0};in.h=h;seen=calloc(j->count+1,1);a=archive_read_new();if(!seen||!a||archive_read_support_format_iso9660(a)!=ARCHIVE_OK||archive_read_open(a,&in,NULL,archive_in,NULL)!=ARCHIVE_OK)goto restore;
    struct archive_entry *e;int rc;size_t count=0;
    while((rc=archive_read_next_header(a,&e))==ARCHIVE_OK){if(stop(j))goto restore;if(archive_entry_filetype(e)==AE_IFDIR)continue;const char *name=archive_entry_pathname_utf8(e);if(!name)goto restore;
        if(!_stricmp(name,"MANIFEST.CSV")){if(seen[j->count]||archive_entry_size(e)!=(int64_t)manifest_len||!stp_iso_compare(a,manifest_len,mem_read,(void*)manifest))goto restore;seen[j->count]=1;count++;continue;}
        size_t i=0;for(;i<j->count;i++){wchar_t *w=filename(j->items[i],i);char *want=w?utf8(w):NULL;free(w);int match=want&&!strcmp(name,want);free(want);if(match)break;}if(i==j->count)goto restore;Region r={j->items[i],&j->cancel};if(seen[i]||archive_entry_size(e)!=(int64_t)r.r->original_len||!stp_iso_compare(a,r.r->original_len,region_read,&r))goto restore;seen[i]=1;count++;
    }ok=rc==ARCHIVE_EOF&&count==j->count+1;
restore: if(a){/* libarchive handles read/write state via archive_free. */archive_free(a);}free(seen);SetEnvironmentVariableW(L"TEMP",nt?old_temp:NULL);SetEnvironmentVariableW(L"TMP",np?old_tmp:NULL);SetEnvironmentVariableW(L"TMPDIR",nd?old_dir:NULL);return ok;
}

#ifdef STP_HAVE_TSK
static int source_read(void *p,uint64_t off,unsigned char *b,size_t n){return stp_playback_reader_read(p,off,b,n);}
static int stage_locator(StpExport *j,StpResult *r,StpStore *store){
    if(!r->preview_source||!r->locator.kind||!r->bytes)return 0;
    StpPlaybackReader *reader=stp_playback_reader_open(r->preview_source,r->locator,r->bytes,&j->cancel);if(!reader)return 0;
    unsigned char *buf=malloc(4u*1024u*1024u);uint64_t pos=0,off=0,first=0;int ok=buf!=NULL;
    char hash[65];if(ok)ok=stp_hash_reader(source_read,reader,r->bytes,&j->cancel,hash);
    while(ok&&pos<r->bytes&&!stop(j)){size_t n=(size_t)(r->bytes-pos>4u*1024u*1024u?4u*1024u*1024u:r->bytes-pos);
        ok=source_read(reader,pos,buf,n)&&stp_store_append(store,buf,n,&off);if(!pos)first=off;else if(off!=first+pos)ok=0;if(ok)pos+=n;}
    stp_playback_reader_close(reader);free(buf);if(!ok||pos!=r->bytes||stop(j))return 0;
    r->store=store;r->original_offset=first;r->original_len=pos;memcpy(r->hash,hash,65);return 1;
}
#else
static int stage_locator(StpExport *j,StpResult *r,StpStore *store){(void)j;(void)r;(void)store;return 0;}
#endif

DWORD WINAPI stp_export_thread(void *arg){
    StpExport *j=arg;StpResult **copies=NULL,**original_items=NULL;StpStore *stage=NULL;int ok=0;char *manifest=NULL;size_t manifest_len=0;wchar_t *dir=NULL;HANDLE h=INVALID_HANDLE_VALUE;
    wchar_t parent[STP_PATH],other[STP_PATH],name[100];SYSTEMTIME t;GetSystemTime(&t);
    if(!j->count||j->count>9999999||!stp_store_parent(j->items[0]->store,parent,STP_PATH))goto done;
    /* Work on private copies; preview workers may still access the UI rows. */
    copies=calloc(j->count,sizeof(*copies));if(!copies)goto done;
    for(size_t i=0;i<j->count;i++){
        StpResult *r=j->items[i];if(!stp_store_parent(r->store,other,STP_PATH)||_wcsicmp(parent,other))goto done;
        copies[i]=calloc(1,sizeof(*r));if(!copies[i])goto done;StpResult *c=copies[i];c->path=r->path;c->video=r->video;c->pdf=r->pdf;c->document=r->document;c->media=r->media;c->store=r->store;c->original_len=r->original_len;c->original_offset=r->original_offset;c->bytes=r->bytes;c->locator=r->locator;c->preview_source=r->preview_source;memcpy(c->hash,r->hash,65);
        if(!r->original_len){if(!stage){wchar_t temp[128];swprintf_s(temp,128,L".export-stage-%lu-%llu.tmp",(unsigned long)GetCurrentProcessId(),(unsigned long long)GetTickCount64());wchar_t *path=join(parent,temp);if(!path)goto done;stage=stp_store_open(path);free(path);if(!stage)goto done;}if(!stage_locator(j,copies[i],stage))goto done;}
    }
    /* Keep original cancel flag live: only switch items for this worker, not UI. */
    original_items=j->items;j->items=copies;
    for(size_t i=0;i<j->count;i++){StpResult *r=j->items[i];char hash[65];Region x={r,&j->cancel};if(!r->original_len||!stp_store_parent(r->store,other,STP_PATH)||_wcsicmp(parent,other)||!stp_hash_reader(region_read,&x,r->original_len,&j->cancel,hash)||strcmp(hash,r->hash))goto done;}
    swprintf_s(name,100,L"Evidence_%04u%02u%02u_%02u%02u%02u_%03u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    dir=join(parent,name);if(!dir||!CreateDirectoryW(dir,NULL)||!make_manifest(j,&manifest,&manifest_len))goto done;
    if(j->iso){h=create(dir,L"Evidence.iso");if(h==INVALID_HANDLE_VALUE||!iso_write_verify(j,h,dir,manifest,manifest_len))goto done;char hash[65];if(!stp_hash_handle(h,hash))goto done;CloseHandle(h);h=create(dir,L"Evidence.iso.sha256");if(h==INVALID_HANDLE_VALUE||!put(h,hash,64)||!put(h,"  Evidence.iso\r\n",strlen("  Evidence.iso\r\n"))||!FlushFileBuffers(h))goto done;CloseHandle(h);h=INVALID_HANDLE_VALUE;}
    else {for(size_t i=0;i<j->count;i++){Region r={j->items[i],&j->cancel};wchar_t *wn=filename(r.r,i);if(!wn)goto done;h=create_tree(dir,wn);free(wn);if(h==INVALID_HANDLE_VALUE||!loose(h,&r))goto done;CloseHandle(h);h=INVALID_HANDLE_VALUE;PostMessageW(j->window,STP_WM_EXPORT_PROGRESS,(WPARAM)(i+1),(LPARAM)j->count);}}
    h=create(dir,L"MANIFEST.CSV");if(h==INVALID_HANDLE_VALUE||!put(h,manifest,manifest_len)||!FlushFileBuffers(h))goto done;CloseHandle(h);h=INVALID_HANDLE_VALUE;h=create(dir,L"VERIFIED.txt");if(h==INVALID_HANDLE_VALUE||!put(h,"All exported bytes verified against source SHA-256 at scan or export. This does not prove intact historical content.\r\n",strlen("All exported bytes verified against source SHA-256 at scan or export. This does not prove intact historical content.\r\n"))||!FlushFileBuffers(h))goto done;ok=1;
done: if(original_items)j->items=original_items;if(copies){for(size_t i=0;i<j->count;i++)free(copies[i]);free(copies);}stp_store_release(stage);if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);free(manifest);free(dir);PostMessageW(j->window,STP_WM_EXPORT_DONE,(WPARAM)ok,0);return 0;
}
