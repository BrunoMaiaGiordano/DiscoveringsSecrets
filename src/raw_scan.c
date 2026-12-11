/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "deep.h"
#include "carve.h"
#include <stdio.h>
#include <stdlib.h>
typedef struct { StpReader *reader; const wchar_t *source; const StpDeep *cb; uint64_t size,cursor,headers; ULONGLONG last_update; } Raw;
static void activity(Raw *r,int force){
    ULONGLONG now=GetTickCount64();
    if(force||now-r->last_update>=200){r->last_update=now;
        if(r->cb->activity)r->cb->activity(r->cb->ctx,r->cursor,r->size,r->reader->device_bytes,r->headers);}
}
static int read_at(void *ctx,uint64_t off,unsigned char *data,size_t n){
    Raw *r=ctx;int ok=stp_reader_read(r->reader,off,data,n);activity(r,0);return ok;
}
static int stop(void *ctx){Raw *r=ctx;return r->cb->stop(r->cb->ctx);}
static int hit(void *ctx,uint64_t off,const unsigned char *data,size_t n,const char *ext){
    Raw *r=ctx;++r->headers;activity(r,0); wchar_t suffix[16];wchar_t *label=malloc(STP_PATH*sizeof(*label));
    if(!label||!MultiByteToWideChar(CP_UTF8,0,ext,-1,suffix,16)||swprintf_s(label,STP_PATH,L"%ls!/[raw_signature/offset=%llu/length=%llu].%ls",r->source,(unsigned long long)off,(unsigned long long)n,suffix)<0){free(label);r->cb->error(r->cb->ctx,r->source,"raw_signature_label_error");return 0;}
    r->cb->file(r->cb->ctx,label,data,n);free(label);return !stop(ctx);
}
typedef struct {Raw *r;uint64_t at,len;} RawRegion;
static int region_read(void *ctx,uint64_t at,unsigned char *b,size_t n){RawRegion *r=ctx;return at<=r->len&&n<=r->len-at&&read_at(r->r,r->at+at,b,n);}
static int hit_stream(void *ctx,uint64_t off,uint64_t len,const char *ext){
    Raw *r=ctx;++r->headers;activity(r,0);RawRegion region={r,off,len};wchar_t suffix[16];wchar_t *label=malloc(STP_PATH*sizeof(*label));BYTE head[512];size_t n=len<sizeof(head)?(size_t)len:sizeof(head);
    if(!label||!MultiByteToWideChar(CP_UTF8,0,ext,-1,suffix,16)||swprintf_s(label,STP_PATH,L"%ls!/[raw_signature/offset=%llu/length=%llu].%ls",r->source,(unsigned long long)off,(unsigned long long)len,suffix)<0){free(label);return 0;}
    if(!region_read(&region,0,head,n)){r->cb->error(r->cb->ctx,label,"raw_header_read_error");free(label);return r->reader->skip_bad&&r->reader->bad_valid?2:0;}
    if(r->cb->large)r->cb->large(r->cb->ctx,label,region_read,&region,len,head,n);else r->cb->error(r->cb->ctx,label,"stream_callback_unavailable");free(label);return stop(ctx)?0:stp_reader_has_bad(r->reader,off,len)?2:1;
}
static int gap(void *ctx,uint64_t *a,uint64_t *b){StpReader *r=((Raw*)ctx)->reader;if(!r->skip_bad||!r->bad_valid)return 0;*a=r->last_bad;*b=*a+r->sector;return 1;}
static void progress(void *ctx,uint64_t done,uint64_t total){Raw *r=ctx;if(done>r->cursor&&r->cb->map_range)r->cb->map_range(r->cb->ctx,r->cursor,done-r->cursor,STP_MAP_RAW);r->cursor=done;activity(r,0);if(r->cb->progress)r->cb->progress(r->cb->ctx,done,total);}
int stp_raw_scan(StpReader *reader,const wchar_t *source,const StpDeep *cb){
    Raw r={0};r.reader=reader;r.source=source;r.cb=cb;r.size=reader->size;activity(&r,1);
    stp_reader_ahead_begin(reader,0,r.size);
    int rc=stp_carve_range_resilient(0,r.size,cb->ultra,read_at,hit,hit_stream,stop,&r,progress,gap);
    stp_reader_ahead_end(reader);
    activity(&r,1);
    if(rc==0)cb->error(cb->ctx,source,"raw_signature_read_error");return rc==1;
}
