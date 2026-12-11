/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "stp.h"
#include "disk_reader.h"
#include <winioctl.h>
#include <bcrypt.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
int stp_open_folder(const wchar_t *path, HANDLE *out) {
    *out = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ|FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (*out == INVALID_HANDLE_VALUE) return 0;
    BY_HANDLE_FILE_INFORMATION i;
    if (!GetFileInformationByHandle(*out,&i) || !(i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        CloseHandle(*out); *out=INVALID_HANDLE_VALUE; return 0;
    }
    return 1;
}
static int volume_map(HANDLE h, wchar_t *path, BYTE *buf, DWORD cap) {
    DWORD n = GetFinalPathNameByHandleW(h,path,STP_PATH,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
    if (!n || n >= STP_PATH || wcsncmp(path,L"\\\\?\\Volume{",11)) return 0;
    wchar_t *end = wcschr(path,L'}');
    if (!end || end[1] != L'\\' || (size_t)(end-path)>100) return 0;
    wchar_t name[128]; size_t len = (size_t)(end-path)+1;
    wmemcpy(name,path,len); name[len]=0;
    HANDLE v=CreateFileW(name,0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
    if (v==INVALID_HANDLE_VALUE) return 0;
    DWORD got=0;
    int ok=DeviceIoControl(v,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,NULL,0,buf,cap,&got,NULL)!=0;
    CloseHandle(v);
    if (!ok || got < FIELD_OFFSET(VOLUME_DISK_EXTENTS,Extents)) return 0;
    VOLUME_DISK_EXTENTS *e=(VOLUME_DISK_EXTENTS*)buf;
    return e->NumberOfDiskExtents && e->NumberOfDiskExtents <=
       (got-FIELD_OFFSET(VOLUME_DISK_EXTENTS,Extents))/sizeof(DISK_EXTENT);
}
int stp_disk_guard(HANDLE source,HANDLE dest,wchar_t *src,wchar_t *dst) {
    /* Heap allocation provides alignment for VOLUME_DISK_EXTENTS. Fail closed on unknown storage. */
    BYTE *a=malloc(65536),*b=malloc(65536); int ok=0;
    if (!a||!b||!volume_map(source,src,a,65536)||!volume_map(dest,dst,b,65536)) goto done;
    VOLUME_DISK_EXTENTS *x=(void*)a,*y=(void*)b;
    for(DWORD i=0;i<x->NumberOfDiskExtents;i++) for(DWORD j=0;j<y->NumberOfDiskExtents;j++)
        if(x->Extents[i].DiskNumber==y->Extents[j].DiskNumber) goto done;
    ok=1;
done: free(a);free(b);return ok;
}
int stp_block_guard(HANDLE source,int kind,HANDLE dest,wchar_t *dst){
    DWORD number; BYTE *buf=malloc(65536);int ok=0;
    if(!buf||!stp_block_info(source,kind,NULL,NULL,&number,NULL)||!volume_map(dest,dst,buf,65536))goto done;
    VOLUME_DISK_EXTENTS *e=(void*)buf;
    for(DWORD i=0;i<e->NumberOfDiskExtents;i++)if(e->Extents[i].DiskNumber==number)goto done;
    ok=1;
done:free(buf);return ok;
}
int stp_physical_guard(HANDLE source,HANDLE dest,wchar_t *dst){return stp_block_guard(source,STP_BLOCK_DISK,dest,dst);}
/* WPD sources are object stores, not mounted volume paths. Require a mapped
   local volume; physical separation from the selected WPD storage is confirmed
   by the operator. A WPD device must not be used as a report destination. */
int stp_mobile_destination(HANDLE dest,wchar_t *dst){
    BYTE *buf=malloc(65536);int ok=buf&&volume_map(dest,dst,buf,65536);free(buf);return ok;
}
static int hash_start(BCRYPT_ALG_HANDLE *alg,BCRYPT_HASH_HANDLE *hash,BYTE **obj) {
    DWORD n=0, got=0; *alg=NULL; *hash=NULL; *obj=NULL;
    if (BCryptOpenAlgorithmProvider(alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0 ||
        BCryptGetProperty(*alg,BCRYPT_OBJECT_LENGTH,(BYTE*)&n,sizeof(n),&got,0)<0) return 0;
    *obj=malloc(n); if(!*obj) return 0;
    return BCryptCreateHash(*alg,hash,*obj,n,NULL,0,0)>=0;
}
static int hash_finish(BCRYPT_HASH_HANDLE h,char hex[65]) {
    BYTE d[32]; if(BCryptFinishHash(h,d,32,0)<0)return 0;
    const char *digits="0123456789abcdef";
    for(int i=0;i<32;i++){hex[2*i]=digits[d[i]>>4];hex[2*i+1]=digits[d[i]&15];}hex[64]=0;return 1;
}
static void hash_clean(BCRYPT_ALG_HANDLE a,BCRYPT_HASH_HANDLE h,BYTE *o) {
    if(h)BCryptDestroyHash(h);if(a)BCryptCloseAlgorithmProvider(a,0);free(o);
}
int stp_sha256(const void *data,size_t len,char hex[65]) {
    BCRYPT_ALG_HANDLE a; BCRYPT_HASH_HANDLE h; BYTE *o;
    int ok=hash_start(&a,&h,&o);
    if(ok) { const BYTE *p=data; while(len){ULONG n=len>1048576?1048576:(ULONG)len;
        if(BCryptHashData(h,(BYTE*)p,n,0)<0){ok=0;break;}p+=n;len-=n;}}
    if(ok)ok=hash_finish(h,hex);hash_clean(a,h,o);return ok;
}
int stp_hash_handle(HANDLE f,char hex[65]) {
    BCRYPT_ALG_HANDLE a; BCRYPT_HASH_HANDLE h; BYTE *o; BYTE *buf=malloc(65536);
    int ok=hash_start(&a,&h,&o); LARGE_INTEGER z; z.QuadPart=0;
    if(!buf||!SetFilePointerEx(f,z,NULL,FILE_BEGIN))ok=0;
    while(ok){DWORD n=0;if(!ReadFile(f,buf,65536,&n,NULL)){ok=0;break;}if(!n)break;
        if(BCryptHashData(h,buf,n,0)<0){ok=0;break;}}
    if(ok)ok=hash_finish(h,hex); hash_clean(a,h,o);free(buf);return ok;
}
int stp_exe_path(wchar_t *out,const wchar_t *relative) {
    DWORD n=GetModuleFileNameW(NULL,out,STP_PATH); if(!n||n>=STP_PATH)return 0;
    wchar_t *p=wcsrchr(out,L'\\');if(!p)return 0;p[1]=0;
    if(wcslen(out)+wcslen(relative)>=STP_PATH)return 0;wcscat_s(out,STP_PATH,relative);return 1;
}

int stp_hash_reader(StpReadAt read_at,void *ctx,uint64_t size,volatile LONG *cancel,char hex[65]){
    BCRYPT_ALG_HANDLE a; BCRYPT_HASH_HANDLE h; BYTE *o; BYTE *buf=malloc(1048576);uint64_t pos=0;
    int ok=hash_start(&a,&h,&o);if(!buf||!read_at||!cancel)ok=0;
    while(ok&&pos<size){if(InterlockedCompareExchange(cancel,0,0)){ok=0;break;}ULONG n=(ULONG)((size-pos)>1048576?1048576:size-pos);if(!read_at(ctx,pos,buf,n)||BCryptHashData(h,buf,n,0)<0){ok=0;break;}pos+=n;}
    if(ok)ok=hash_finish(h,hex);hash_clean(a,h,o);free(buf);return ok;
}
