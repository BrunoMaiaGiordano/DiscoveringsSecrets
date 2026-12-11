/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "acquire.h"
#include "disk_reader.h"
#include "iso_pack.h"
#include <archive_entry.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
static int read_at(void *ctx,uint64_t off,unsigned char *b,size_t n){return stp_reader_read(ctx,off,b,n);}
static int put(HANDLE h,const void *data,size_t n){const BYTE *p=data;while(n){DWORD got=0,want=(DWORD)(n>1048576?1048576:n);if(!WriteFile(h,p,want,&got,NULL)||!got)return 0;p+=got;n-=got;}return 1;}
typedef struct{HANDLE h;volatile LONG *cancel;} RawRead;
static int raw_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){RawRead *p=ctx;LARGE_INTEGER pos;pos.QuadPart=(LONGLONG)at;DWORD got=0;return !InterlockedCompareExchange(p->cancel,0,0)&&n<=MAXDWORD&&SetFilePointerEx(p->h,pos,NULL,FILE_BEGIN)&&ReadFile(p->h,buf,(DWORD)n,&got,NULL)&&got==n;}
static int mem_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){memcpy(buf,(unsigned char*)ctx+(size_t)at,n);return 1;}
static la_ssize_t iso_out(struct archive *a,void *ctx,const void *b,size_t n){(void)a;return put((HANDLE)ctx,b,n)?(la_ssize_t)n:-1;}
typedef struct{HANDLE h;unsigned char buf[65536];} IsoRead;
static la_ssize_t iso_in(struct archive *a,void *ctx,const void **b){(void)a;IsoRead *p=ctx;DWORD n=0;*b=p->buf;return ReadFile(p->h,p->buf,sizeof(p->buf),&n,NULL)?(la_ssize_t)n:-1;}
static int disk_iso(StpAcquire *j,HANDLE raw,const wchar_t *root,const wchar_t *path,uint64_t size,const char *source_hash,char iso_hash[65]){
    int ok=0,writing=1;HANDLE out=INVALID_HANDLE_VALUE;struct archive *a=NULL;RawRead rr={raw,&j->cancel};wchar_t *name=calloc(STP_PATH,sizeof(wchar_t)),*temp=calloc(STP_PATH,sizeof(wchar_t)),*tmp=calloc(STP_PATH,sizeof(wchar_t)),*tmpdir=calloc(STP_PATH,sizeof(wchar_t)),*actual=calloc(STP_PATH,sizeof(wchar_t));DWORD nt=0,np=0,nd=0;int changed=0;
    if(!name||!temp||!tmp||!tmpdir||!actual)goto done;nt=GetEnvironmentVariableW(L"TEMP",temp,STP_PATH);np=GetEnvironmentVariableW(L"TMP",tmp,STP_PATH);nd=GetEnvironmentVariableW(L"TMPDIR",tmpdir,STP_PATH);if(nt>=STP_PATH||np>=STP_PATH||nd>=STP_PATH)goto done;
    changed=1;if(!SetEnvironmentVariableW(L"TEMP",root)||!SetEnvironmentVariableW(L"TMP",root)||!SetEnvironmentVariableW(L"TMPDIR",root))goto done;
    DWORD got=GetTempPathW(STP_PATH,actual);if(!got||got>=STP_PATH)goto done;HANDLE t=INVALID_HANDLE_VALUE,d=INVALID_HANDLE_VALUE;BY_HANDLE_FILE_INFORMATION ti,di;int same=stp_open_folder(actual,&t)&&stp_open_folder(root,&d)&&GetFileInformationByHandle(t,&ti)&&GetFileInformationByHandle(d,&di)&&ti.dwVolumeSerialNumber==di.dwVolumeSerialNumber&&ti.nFileIndexHigh==di.nFileIndexHigh&&ti.nFileIndexLow==di.nFileIndexLow;if(t!=INVALID_HANDLE_VALUE)CloseHandle(t);if(d!=INVALID_HANDLE_VALUE)CloseHandle(d);if(!same)goto done;
    if(swprintf_s(name,STP_PATH,L"%ls.iso",path)<0)goto done;out=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);if(out==INVALID_HANDLE_VALUE)goto done;
    char manifest[256];int n=snprintf(manifest,sizeof(manifest),"DISK.RAW\r\nsource_sha256=%s\r\nverified_raw_sha256=%s\r\nbytes=%llu\r\n",source_hash,source_hash,(unsigned long long)size);if(n<0||n>=sizeof(manifest))goto done;
    a=archive_write_new();if(!a||archive_write_set_format_iso9660(a)!=ARCHIVE_OK||archive_write_set_format_option(a,"iso9660","iso-level","3")!=ARCHIVE_OK||archive_write_open(a,out,NULL,iso_out,NULL)!=ARCHIVE_OK||!stp_iso_entry(a,"DISK.RAW",size,raw_read,&rr)||!stp_iso_entry(a,"SHA256.TXT",n,mem_read,manifest)||archive_write_close(a)!=ARCHIVE_OK)goto done;
    archive_write_free(a);a=NULL;writing=0;LARGE_INTEGER z;z.QuadPart=0;if(!FlushFileBuffers(out)||!SetFilePointerEx(out,z,NULL,FILE_BEGIN))goto done;
    IsoRead in={0};in.h=out;a=archive_read_new();if(!a||archive_read_support_format_iso9660(a)!=ARCHIVE_OK||archive_read_open(a,&in,NULL,iso_in,NULL)!=ARCHIVE_OK)goto done;
    struct archive_entry *e;int rc,seen=0;while((rc=archive_read_next_header(a,&e))==ARCHIVE_OK){if(InterlockedCompareExchange(&j->cancel,0,0))goto done;if(archive_entry_filetype(e)==AE_IFDIR)continue;const char *nm=archive_entry_pathname_utf8(e);if(!nm)goto done;if(!strcmp(nm,"DISK.RAW")&&!(seen&1)&&archive_entry_size(e)==(int64_t)size&&stp_iso_compare(a,size,raw_read,&rr))seen|=1;else if(!strcmp(nm,"SHA256.TXT")&&!(seen&2)&&archive_entry_size(e)==n&&stp_iso_compare(a,n,mem_read,manifest))seen|=2;else goto done;}
    ok=rc==ARCHIVE_EOF&&seen==3&&!InterlockedCompareExchange(&j->cancel,0,0)&&stp_hash_handle(out,iso_hash);
done:if(a){if(writing)archive_write_free(a);else archive_read_free(a);}if(out!=INVALID_HANDLE_VALUE)CloseHandle(out);if(changed){SetEnvironmentVariableW(L"TEMP",nt?temp:NULL);SetEnvironmentVariableW(L"TMP",np?tmp:NULL);SetEnvironmentVariableW(L"TMPDIR",nd?tmpdir:NULL);}free(name);free(temp);free(tmp);free(tmpdir);free(actual);return ok;
}
DWORD WINAPI stp_acquire_thread(void *arg){
    StpAcquire *j=arg;HANDLE source=INVALID_HANDLE_VALUE,dest=INVALID_HANDLE_VALUE,out=INVALID_HANDLE_VALUE;StpReader r={0};BYTE *buf=NULL;wchar_t *path=calloc(STP_PATH,sizeof(wchar_t)),*root=calloc(STP_PATH,sizeof(wchar_t));int ok=0;char source_hash[65],output_hash[65],iso_hash[65]={0};SYSTEMTIME t;GetSystemTime(&t);wchar_t file[128];
    if(!path||!root||!stp_open_physical(j->disk,&source)||!stp_reader_init(&r,source,1)||r.size!=j->size||r.sector!=j->sector||!stp_open_folder(j->destination,&dest)||!stp_physical_guard(source,dest,root))goto done;
    if(j->iso){ULARGE_INTEGER freebytes;if(!GetDiskFreeSpaceExW(root,&freebytes,NULL,NULL)||r.size>UINT64_MAX/3||freebytes.QuadPart<r.size*3)goto done;}
    /* Full source hash before copying. No silent sector fill; any unreadable sector aborts. */
    if(!stp_hash_reader(read_at,&r,r.size,&j->cancel,source_hash))goto done;stp_reader_reset(&r);
    swprintf_s(file,128,L"PhysicalDrive%lu_%04u%02u%02u_%02u%02u%02u_%03u.raw",(unsigned long)j->disk,t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    if(swprintf_s(path,STP_PATH,L"%ls%ls%ls",root,root[wcslen(root)-1]==L'\\'?L"":L"\\",file)<0)goto done;
    out=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);if(out==INVALID_HANDLE_VALUE)goto done;
    buf=malloc(1048576);if(!buf)goto done;
    for(uint64_t off=0;off<r.size;){size_t n=(size_t)(r.size-off>1048576?1048576:r.size-off);if(InterlockedCompareExchange(&j->cancel,0,0)||!stp_reader_read(&r,off,buf,n)||!put(out,buf,n))goto done;off+=n;PostMessageW(j->window,STP_WM_EXPORT_PROGRESS,(WPARAM)(off/1024),(LPARAM)(r.size/1024));}
    if(!FlushFileBuffers(out)||!stp_hash_handle(out,output_hash)||strcmp(source_hash,output_hash)||InterlockedCompareExchange(&j->cancel,0,0))goto done;
    if(j->iso&&!disk_iso(j,out,root,path,r.size,source_hash,iso_hash))goto done;
    CloseHandle(out);out=INVALID_HANDLE_VALUE;if(wcslen(path)+8>=STP_PATH)goto done;wcscat_s(path,STP_PATH,L".sha256");out=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);if(out==INVALID_HANDLE_VALUE)goto done;
    char msg[384];snprintf(msg,sizeof(msg),"source_sha256=%s\r\noutput_sha256=%s\r\nbytes=%llu\r\niso_container_sha256=%s\r\n",source_hash,output_hash,(unsigned long long)r.size,j->iso?iso_hash:"not applicable");ok=put(out,msg,strlen(msg))&&FlushFileBuffers(out);
done:if(out!=INVALID_HANDLE_VALUE)CloseHandle(out);free(buf);stp_reader_close(&r);if(source!=INVALID_HANDLE_VALUE)CloseHandle(source);if(dest!=INVALID_HANDLE_VALUE)CloseHandle(dest);free(path);free(root);PostMessageW(j->window,STP_WM_EXPORT_DONE,(WPARAM)ok,0);return 0;
}
static int distinct(HANDLE a,HANDLE b){wchar_t *x=malloc(STP_PATH*sizeof(wchar_t)),*y=malloc(STP_PATH*sizeof(wchar_t));int ok=x&&y&&stp_disk_guard(a,b,x,y);free(x);free(y);return ok;}
int stp_prepare_destination(HWND owner,const wchar_t *source,int physical,DWORD disk,const wchar_t *destination){
    /* A format operation is never issued by the scanner. Windows' own dialog
       is restricted to the selected removable volume after independent guards. */
    if(!source||!*source||!destination||wcslen(destination)!=3||destination[1]!=L':'||destination[2]!=L'\\'||GetDriveTypeW(destination)!=DRIVE_REMOVABLE)return 0;
    unsigned letter=(unsigned)(towupper(destination[0])-L'A');if(letter>=26)return 0;
    HANDLE s=INVALID_HANDLE_VALUE,d=INVALID_HANDLE_VALUE,sys=INVALID_HANDLE_VALUE,app=INVALID_HANDLE_VALUE;wchar_t *tmp=malloc(STP_PATH*sizeof(wchar_t)),*win=malloc(STP_PATH*sizeof(wchar_t)),*exe=malloc(STP_PATH*sizeof(wchar_t));int ok=0;
    if(!tmp||!win||!exe)goto done;
    if(physical){if(!stp_open_physical(disk,&s))goto done;}else{s=CreateFileW(source,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);if(s==INVALID_HANDLE_VALUE)goto done;}
    if(!stp_open_folder(destination,&d)||!(physical?stp_physical_guard(s,d,tmp):distinct(s,d)))goto done;
    UINT n=GetWindowsDirectoryW(win,STP_PATH);if(!n||n>=STP_PATH||!stp_exe_path(exe,L"")||!stp_open_folder(win,&sys)||!stp_open_folder(exe,&app)||!distinct(sys,d)||!distinct(app,d))goto done;
    wchar_t warning[512],label[128]={0};GetVolumeInformationW(destination,label,128,NULL,NULL,NULL,NULL,0);swprintf_s(warning,512,L"FORMAT DESTINATION %ls (%ls)?\n\nFormatting can destroy ALL data on this volume. It is not secure sanitization. The source disk, Windows disk and application disk are excluded. Do not disconnect or replace devices. Windows will ask for confirmation again. Continue?",destination,label);
    if(MessageBoxW(owner,warning,L"Destructive operation - destination only",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)goto done;
    /* Recheck after confirmation, then release the volume handle before the native dialog. */
    HANDLE now=INVALID_HANDLE_VALUE;if(!stp_open_folder(destination,&now))goto done;BY_HANDLE_FILE_INFORMATION a,b;
    ok=GetFileInformationByHandle(d,&a)&&GetFileInformationByHandle(now,&b)&&a.dwVolumeSerialNumber==b.dwVolumeSerialNumber&&a.nFileIndexHigh==b.nFileIndexHigh&&a.nFileIndexLow==b.nFileIndexLow&&distinct(sys,now)&&distinct(app,now)&&(physical?stp_physical_guard(s,now,tmp):distinct(s,now));CloseHandle(now);if(!ok)goto done;
    CloseHandle(d);d=INVALID_HANDLE_VALUE;SHFormatDrive(owner,letter,SHFMT_ID_DEFAULT,0);
done:if(s!=INVALID_HANDLE_VALUE)CloseHandle(s);if(d!=INVALID_HANDLE_VALUE)CloseHandle(d);if(sys!=INVALID_HANDLE_VALUE)CloseHandle(sys);if(app!=INVALID_HANDLE_VALUE)CloseHandle(app);free(tmp);free(win);free(exe);return ok;
}
