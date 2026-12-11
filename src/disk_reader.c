/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "disk_reader.h"
#include "read_plan.h"
#include "source_mode.h"
#include <winioctl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
int stp_physical_info(HANDLE h,uint64_t *size,unsigned *sector,DWORD *number){
    GET_LENGTH_INFORMATION len; DISK_GEOMETRY geometry; STORAGE_DEVICE_NUMBER dev; DWORD got=0;
    if(!DeviceIoControl(h,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,&dev,sizeof(dev),&got,NULL)||got<sizeof(dev)||dev.DeviceType!=FILE_DEVICE_DISK||dev.PartitionNumber!=0)return 0;
    if(!DeviceIoControl(h,IOCTL_DISK_GET_LENGTH_INFO,NULL,0,&len,sizeof(len),&got,NULL)||got<sizeof(len)||len.Length.QuadPart<=0)return 0;
    if(!DeviceIoControl(h,IOCTL_DISK_GET_DRIVE_GEOMETRY,NULL,0,&geometry,sizeof(geometry),&got,NULL)||got<sizeof(geometry))return 0;
    unsigned s=geometry.BytesPerSector;
    if(s<512||s>65536||(s&(s-1))||STP_DISK_WINDOW%s||(uint64_t)len.Length.QuadPart%s)return 0;
    if(size)*size=(uint64_t)len.Length.QuadPart;if(sector)*sector=s;if(number)*number=dev.DeviceNumber;return 1;
}
int stp_open_physical(DWORD number,HANDLE *out){
    wchar_t path[64];DWORD actual;
    swprintf_s(path,64,L"\\\\.\\PhysicalDrive%lu",(unsigned long)number);
    *out=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
    if(*out==INVALID_HANDLE_VALUE)return 0;
    if(!stp_physical_info(*out,NULL,NULL,&actual)||actual!=number){CloseHandle(*out);*out=INVALID_HANDLE_VALUE;SetLastError(ERROR_INVALID_DATA);return 0;}
    return 1;
}
/* A mounted volume is a bounded block device, not a directory or RAW file.
   Restrict to a single physical extent; reject dynamic/spanned volumes. */
int stp_block_info(HANDLE h,int kind,uint64_t *size,unsigned *sector,DWORD *number,uint64_t *offset){
    if(kind==STP_BLOCK_DISK){if(offset)*offset=0;return stp_physical_info(h,size,sector,number);}
    if(kind!=STP_BLOCK_VOLUME)return 0;
    VOLUME_DISK_EXTENTS ext={0};GET_LENGTH_INFORMATION len;DISK_GEOMETRY geo;DWORD got=0;
    if(!DeviceIoControl(h,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,NULL,0,&ext,sizeof(ext),&got,NULL)||got<sizeof(ext)||ext.NumberOfDiskExtents!=1)return 0;
    if(ext.Extents[0].StartingOffset.QuadPart<0||ext.Extents[0].ExtentLength.QuadPart<=0)return 0;
    if(!DeviceIoControl(h,IOCTL_DISK_GET_LENGTH_INFO,NULL,0,&len,sizeof(len),&got,NULL)||got<sizeof(len)||len.Length.QuadPart<=0||len.Length.QuadPart!=ext.Extents[0].ExtentLength.QuadPart)return 0;
    if(!DeviceIoControl(h,IOCTL_DISK_GET_DRIVE_GEOMETRY,NULL,0,&geo,sizeof(geo),&got,NULL)||got<sizeof(geo))return 0;
    unsigned s=geo.BytesPerSector;
    if(s<512||s>65536||(s&(s-1))||STP_DISK_WINDOW%s||(uint64_t)len.Length.QuadPart%s||(uint64_t)ext.Extents[0].StartingOffset.QuadPart%s)return 0;
    if(size)*size=(uint64_t)len.Length.QuadPart;if(sector)*sector=s;if(number)*number=ext.Extents[0].DiskNumber;if(offset)*offset=(uint64_t)ext.Extents[0].StartingOffset.QuadPart;return 1;
}
int stp_open_volume(const wchar_t *root,HANDLE *out){
    *out=INVALID_HANDLE_VALUE;
    if(!stp_drive_root(root)){SetLastError(ERROR_INVALID_NAME);return 0;}
    wchar_t guid[128],again[128];
    if(!GetVolumeNameForVolumeMountPointW(root,guid,128))return 0;
    size_t n=wcslen(guid);if(n<2||guid[n-1]!=L'\\'){SetLastError(ERROR_INVALID_DATA);return 0;}
    guid[n-1]=0;
    *out=CreateFileW(guid,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
    if(*out==INVALID_HANDLE_VALUE)return 0;
    guid[n-1]=L'\\';
    if(!stp_block_info(*out,STP_BLOCK_VOLUME,NULL,NULL,NULL,NULL)||!GetVolumeNameForVolumeMountPointW(root,again,128)||_wcsicmp(guid,again)){
        CloseHandle(*out);*out=INVALID_HANDLE_VALUE;SetLastError(ERROR_INVALID_DATA);return 0;
    }
    return 1;
}
/* Windows requires extended DASD access for the final sectors of a mounted
   volume. The handle remains GENERIC_READ; stp_reader_read and the read-ahead
   queue independently enforce the verified volume size. No writes or locks. */
static int volume_read_all_sectors(HANDLE h,int overlapped){
    DWORD got=0;
    if(!overlapped)return DeviceIoControl(h,FSCTL_ALLOW_EXTENDED_DASD_IO,NULL,0,NULL,0,&got,NULL)!=0;
    OVERLAPPED ov={0};ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);if(!ov.hEvent)return 0;
    BOOL ok=DeviceIoControl(h,FSCTL_ALLOW_EXTENDED_DASD_IO,NULL,0,NULL,0,&got,&ov);
    if(!ok&&GetLastError()==ERROR_IO_PENDING)ok=GetOverlappedResult(h,&ov,&got,TRUE);
    CloseHandle(ov.hEvent);return ok!=0;
}
int stp_reader_init(StpReader *r,HANDLE h,int physical){
    memset(r,0,sizeof(*r));r->handle=h;r->physical=physical;
    if(physical){
        if(!stp_block_info(h,physical,&r->size,&r->sector,NULL,NULL))return 0;
        if(physical==STP_BLOCK_VOLUME&&!volume_read_all_sectors(h,0))return 0;
        r->cache=VirtualAlloc(NULL,STP_DISK_WINDOW+STP_META_WINDOW*STP_META_SLOTS,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
        if(!r->cache)return 0;
    }else{
        LARGE_INTEGER size;if(!GetFileSizeEx(h,&size)||size.QuadPart<=0)return 0;
        r->size=(uint64_t)size.QuadPart;r->sector=512; /* default RAW image geometry */
    }
    return 1;
}
int stp_reader_init_independent(StpReader *r,HANDLE h,int physical){
    HANDLE own=ReOpenFile(h,GENERIC_READ,physical?FILE_SHARE_READ|FILE_SHARE_WRITE:FILE_SHARE_READ,0);
    if(own==INVALID_HANDLE_VALUE)return stp_reader_init(r,h,physical);
    if(!stp_reader_init(r,own,physical)){CloseHandle(own);r->handle=INVALID_HANDLE_VALUE;return 0;}
    r->owns_handle=1;return 1;
}
void stp_reader_reset(StpReader *r){stp_reader_ahead_end(r);memset(r->slots,0,sizeof(r->slots));}
void stp_reader_close(StpReader *r){stp_reader_ahead_end(r);if(r->cache){SecureZeroMemory(r->cache,STP_DISK_WINDOW+STP_META_WINDOW*STP_META_SLOTS);VirtualFree(r->cache,0,MEM_RELEASE);}free(r->bad_offsets);if(r->owns_handle)CloseHandle(r->handle);memset(r,0,sizeof(*r));}
static SRWLOCK read_position_lock=SRWLOCK_INIT;
static int read_exact_unlocked(StpReader *r,uint64_t off,BYTE *buf,size_t n){
    LARGE_INTEGER at;at.QuadPart=(LONGLONG)off;
    if(!SetFilePointerEx(r->handle,at,NULL,FILE_BEGIN))return 0;
    while(n){DWORD want=n>STP_DISK_WINDOW?STP_DISK_WINDOW:(DWORD)n,got=0;
        StpJob *j=r->telemetry;
        if(j){InterlockedExchange64(&j->io_offset,(LONG64)off);InterlockedExchange64(&j->io_started,(LONG64)GetTickCount64());InterlockedIncrement64(&j->io_calls);InterlockedExchange(&j->io_active,1);}
        LARGE_INTEGER t0={0},t1={0};if(j)QueryPerformanceCounter(&t0);
        BOOL ok=ReadFile(r->handle,buf,want,&got,NULL);DWORD e=ok?ERROR_SUCCESS:GetLastError();
        if(j){QueryPerformanceCounter(&t1);if(t1.QuadPart>=t0.QuadPart)InterlockedAdd64(&j->io_ticks,t1.QuadPart-t0.QuadPart);}
        if(ok){r->device_bytes=got>UINT64_MAX-r->device_bytes?UINT64_MAX:r->device_bytes+got;if(j)InterlockedExchange64(&j->io_bytes,(LONG64)r->device_bytes);}
        if(j)InterlockedExchange(&j->io_active,0);
        if(!ok){SetLastError(e);return 0;}
        if(got!=want){SetLastError(ERROR_HANDLE_EOF);return 0;}
        buf+=got;n-=got;off+=got;
    }return 1;
}
/* DuplicateHandle shares a seek pointer. Protect seek+read, not decoding or cache work. */
static int read_exact(StpReader *r,uint64_t off,BYTE *buf,size_t n){
    if(r->owns_handle)return read_exact_unlocked(r,off,buf,n);
    AcquireSRWLockExclusive(&read_position_lock);
    int ok=read_exact_unlocked(r,off,buf,n);DWORD error=GetLastError();
    ReleaseSRWLockExclusive(&read_position_lock);SetLastError(error);return ok;
}
static int known_bad(StpReader *r,uint64_t off,uint64_t len){
    uint64_t bad;
    if(!r->skip_bad||!stp_known_bad(r->bad_offsets,(size_t)r->bad_count,r->sector,off,len,&bad))return 0;
    r->last_bad=bad;r->bad_valid=1;SetLastError(ERROR_CRC);return 1;
}
static int sector_error(DWORD e){return e==ERROR_CRC||e==ERROR_SECTOR_NOT_FOUND||e==ERROR_READ_FAULT||e==ERROR_IO_DEVICE;}
static void bad_sector(StpReader *r,uint64_t off,DWORD e){
    r->last_bad=off;r->bad_valid=1;
    size_t lo=0,hi=(size_t)r->bad_count;
    while(lo<hi){size_t m=lo+(hi-lo)/2;if(r->bad_offsets[m]<off)lo=m+1;else hi=m;}
    if(lo<r->bad_count&&r->bad_offsets[lo]==off)return;
    if(r->bad_count==r->bad_cap){size_t cap=r->bad_cap?r->bad_cap*2:128;uint64_t *v=cap>SIZE_MAX/sizeof(*v)?NULL:realloc(r->bad_offsets,cap*sizeof(*v));if(!v){r->bad_valid=0;return;}r->bad_offsets=v;r->bad_cap=cap;}
    memmove(r->bad_offsets+lo+1,r->bad_offsets+lo,((size_t)r->bad_count-lo)*sizeof(uint64_t));r->bad_offsets[lo]=off;++r->bad_count;
    if(r->bad_report)r->bad_report(r->bad_ctx,off,r->sector,e);
}
static int device_read(StpReader *r,uint64_t off,BYTE *buf,size_t n){
    if(known_bad(r,off,n))return 0;
    if(read_exact(r,off,buf,n))return 1;
    DWORD e=GetLastError();if(!r->physical||!r->skip_bad||!sector_error(e))return 0;
    if(n>r->sector){size_t half=(n/2/r->sector)*r->sector;if(!half)half=r->sector;return device_read(r,off,buf,half)&&device_read(r,off+half,buf+half,n-half);}
    for(unsigned i=0;i<r->retries;i++){if(read_exact(r,off,buf,n))return 1;e=GetLastError();if(!sector_error(e))return 0;}
    bad_sector(r,off,e);return 0;
}
/* Independent overlapped handle: never share a synchronous seek pointer.
   Up to 32 aligned 16 MiB slots, issued ahead of the signature parser. Failed speculative
   reads are retried on the original reader, with its normal bad-sector policy. */
#define AHEAD_SLOTS 32u
#define AHEAD_BYTES STP_DISK_WINDOW
typedef struct {OVERLAPPED ov; BYTE *data; uint64_t base; DWORD len; int pending,ready;} AheadSlot;
struct StpAhead {HANDLE h; uint64_t end,next; unsigned count; AheadSlot slots[AHEAD_SLOTS];};
static void ahead_count(StpReader *r,DWORD got){
    r->device_bytes=got>UINT64_MAX-r->device_bytes?UINT64_MAX:r->device_bytes+got;
    if(r->telemetry)InterlockedExchange64(&r->telemetry->io_bytes,(LONG64)r->device_bytes);
}
static int ahead_wait(StpReader *r,AheadSlot *s){
    if(!s->pending)return s->ready;
    LARGE_INTEGER a={0},b={0};QueryPerformanceCounter(&a);
    DWORD got=0;BOOL ok=GetOverlappedResult(r->ahead->h,&s->ov,&got,TRUE);
    QueryPerformanceCounter(&b);s->pending=0;
    if(r->telemetry&&b.QuadPart>=a.QuadPart)InterlockedAdd64(&r->telemetry->io_ticks,b.QuadPart-a.QuadPart);
    if(ok)ahead_count(r,got);s->ready=ok&&got==s->len;return s->ready;
}
static void ahead_issue(StpReader *r,AheadSlot *s){
    StpAhead *a=r->ahead;HANDLE event=s->ov.hEvent;
    s->ready=s->pending=0;s->len=0;
    if(a->next>=a->end)return;
    s->base=a->next;s->len=(DWORD)((a->end-a->next)>AHEAD_BYTES?AHEAD_BYTES:(a->end-a->next));a->next+=s->len;
    memset(&s->ov,0,sizeof(s->ov));s->ov.hEvent=event;ResetEvent(event);
    s->ov.Offset=(DWORD)s->base;s->ov.OffsetHigh=(DWORD)(s->base>>32);
    if(r->telemetry)InterlockedIncrement64(&r->telemetry->io_calls);
    DWORD got=0;BOOL ok=ReadFile(a->h,s->data,s->len,&got,&s->ov);
    if(ok){ahead_count(r,got);s->ready=got==s->len;}
    else if(GetLastError()==ERROR_IO_PENDING)s->pending=1;
}
void stp_reader_ahead_end(StpReader *r){
    StpAhead *a=r->ahead;if(!a)return;
    if(a->h!=INVALID_HANDLE_VALUE)CancelIoEx(a->h,NULL);
    for(unsigned i=0;i<a->count;i++){
        AheadSlot *s=&a->slots[i];if(s->pending)ahead_wait(r,s);
        if(s->ov.hEvent)CloseHandle(s->ov.hEvent);
        if(s->data)VirtualFree(s->data,0,MEM_RELEASE);
    }
    if(a->h!=INVALID_HANDLE_VALUE)CloseHandle(a->h);free(a);r->ahead=NULL;
}
void stp_reader_ahead_begin(StpReader *r,uint64_t start,uint64_t length){
    stp_reader_ahead_end(r);
    if(length<2u*AHEAD_BYTES||start>r->size||length>r->size-start)return;
    if(r->physical&&(start%r->sector||length%r->sector))return;
    StpAhead *a=calloc(1,sizeof(*a));if(!a)return;
    a->h=ReOpenFile(r->handle,GENERIC_READ,r->physical?FILE_SHARE_READ|FILE_SHARE_WRITE:FILE_SHARE_READ,FILE_FLAG_OVERLAPPED);
    if(a->h==INVALID_HANDLE_VALUE){free(a);return;}
    if(r->physical==STP_BLOCK_VOLUME){
        /* ReOpenFile reopens the pinned volume, not a mutable drive letter.
           If extended DASD is unavailable here, use the original reader. */
        if(!volume_read_all_sectors(a->h,1)){CloseHandle(a->h);free(a);return;}
    }
    r->ahead=a;a->next=start;a->end=start+length;
    /* Cap committed cache by available RAM and actual range length. */
    MEMORYSTATUSEX mem={0};mem.dwLength=sizeof(mem);unsigned count=4;
    if(GlobalMemoryStatusEx(&mem)){
        if(mem.ullAvailPhys>=UINT64_C(8)*1024*1024*1024)count=32;
        else if(mem.ullAvailPhys>=UINT64_C(4)*1024*1024*1024)count=16;
        else if(mem.ullAvailPhys>=UINT64_C(2)*1024*1024*1024)count=8;
    }
    uint64_t chunks=length/AHEAD_BYTES+(length%AHEAD_BYTES!=0);
    if(count>chunks)count=(unsigned)chunks;
    a->count=count;
    for(unsigned i=0;i<a->count;i++){
        AheadSlot *s=&a->slots[i];s->ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);s->data=VirtualAlloc(NULL,AHEAD_BYTES,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        if(!s->ov.hEvent||!s->data){stp_reader_ahead_end(r);return;}
    }
    for(unsigned i=0;i<a->count;i++)ahead_issue(r,&a->slots[i]);
}
static int ahead_read(StpReader *r,uint64_t off,BYTE *out,size_t len){
    StpAhead *a=r->ahead;if(!a)return 0;
    /* Only slide the queue for sequential scan-sized requests. Validation
       reads behind/ahead of the current window must not discard the queue. */
    if(len>=AHEAD_BYTES/2){
        for(unsigned i=0;i<a->count;i++){
            AheadSlot *s=&a->slots[i];if(s->len&&s->base+s->len<=off){if(s->pending)ahead_wait(r,s);ahead_issue(r,s);}
        }
    }
    while(len){AheadSlot *s=NULL;
        for(unsigned i=0;i<a->count;i++){AheadSlot *v=&a->slots[i];if(v->len&&off>=v->base&&off-v->base<v->len){s=v;break;}}
        if(!s||!ahead_wait(r,s))return 0;
        size_t delta=(size_t)(off-s->base),n=s->len-delta;if(n>len)n=len;
        memcpy(out,s->data+delta,n);out+=n;off+=n;len-=n;
    }return 1;
}
int stp_reader_read(StpReader *r,uint64_t off,void *data,size_t len){
    BYTE *out=data;r->bad_valid=0;
    if(off>r->size||len>r->size-off||(!out&&len))return 0;
    if(!len)return 1;
    if(known_bad(r,off,len))return 0;
    if(ahead_read(r,off,out,len))return 1;
    if(!r->physical)return device_read(r,off,out,len);
    while(len){
        /* Large aligned requests bypass the metadata cache. Use the aligned
           VirtualAlloc scratch buffer for device I/O, not the caller's buffer. */
        if(!(off%r->sector)&&len>STP_META_WINDOW){
            size_t take=len>STP_DISK_WINDOW?STP_DISK_WINDOW:len;
            take-=take%r->sector;
            if(!device_read(r,off,r->cache,take))return 0;
            memcpy(out,r->cache,take);out+=take;off+=take;len-=take;continue;
        }
        uint64_t base;size_t length,skip;
        if(!stp_read_plan(r->size,r->sector,STP_META_WINDOW,off,&base,&length,&skip))return 0;
        int hit;unsigned slot=stp_read_slot(r->slots,base,&hit);
        BYTE *window=r->cache+STP_DISK_WINDOW+(size_t)slot*STP_META_WINDOW;
        if(!hit){
            if(!device_read(r,base,window,length)){
                if(!r->skip_bad)return 0;
                /* A speculative cache fill may fail outside the requested bytes. */
                r->bad_valid=0;
                if(known_bad(r,off,len))return 0;
                uint64_t aligned=off-off%r->sector;size_t delta=(size_t)(off-aligned),take=length-skip;
                if(take>len)take=len;
                size_t exact=((delta+take+r->sector-1)/r->sector)*r->sector;
                if(!device_read(r,aligned,r->cache,exact))return 0;
                memcpy(out,r->cache+delta,take);out+=take;off+=take;len-=take;continue;
            }
            r->slots[slot].base=base;r->slots[slot].len=length;
        }
        size_t take=r->slots[slot].len-skip;if(take>len)take=len;
        memcpy(out,window+skip,take);out+=take;off+=take;len-=take;
    }return 1;
}

int stp_reader_has_bad(const StpReader *r,uint64_t off,uint64_t len){
    if(!len||off>r->size||len>r->size-off)return 0;
    return stp_known_bad(r->bad_offsets,(size_t)r->bad_count,r->sector,off,len,NULL);
}
