/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "deep.h"
#include "carve.h"
#include "video_core.h"
#include "progress_math.h"
#include "fs_probe.h"
#include "udf_scan.h"
#include "metadata_filter.h"
#include "discovery_policy.h"
#include "coverage_state.h"
#include <tsk/libtsk.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    TSK_IMG_INFO base; StpReader *reader; const StpDeep *cb;
    uint64_t entries, read_bytes, recognized, metadata_skipped; ULONGLONG last_activity;
} RawImage;
static void activity(RawImage *r,int force){
    ULONGLONG now=GetTickCount64();
    if(r->cb->activity&&(force||now-r->last_activity>=500)){
        r->last_activity=now;r->cb->activity(r->cb->ctx,r->entries,r->read_bytes,r->reader->device_bytes,r->recognized);
    }
}
typedef struct { TSK_INUM_T inode; uint32_t seq; uint64_t size; int deleted; wchar_t *name; char ext[16]; } Candidate;
typedef struct { TSK_IMG_INFO *img; const StpDeep *cb; const wchar_t *source; uint64_t begin,end,fs_offset; int pending,failed,full_carve,range_failed; uint64_t completed_weight,weight,total_weight,first_block,last_block,block_size; RawImage *raw; Candidate *catalog; size_t count,capacity; int catalog_failed; uint64_t planned_entries, partition_entries, partition_base, counted_entries, next_block, map_start,map_done; int planned_valid, partition_count_valid; unsigned char *deleted_seen; uint64_t seen_first,seen_count,mft_entries,mft_candidates,raw_bytes_completed; } Walk;
static ssize_t raw_read(TSK_IMG_INFO *img, TSK_OFF_T off, char *buf, size_t len){
    RawImage *r=(RawImage*)img;
    if(r->cb->stop(r->cb->ctx)||off<0||off>img->size)return -1;
    if((uint64_t)len>(uint64_t)(img->size-off))len=(size_t)(img->size-off);
    if(!stp_reader_read(r->reader,(uint64_t)off,buf,len))return -1;
    if(UINT64_MAX-r->read_bytes>=len)r->read_bytes+=len;else r->read_bytes=UINT64_MAX;
    activity(r,0);return (ssize_t)len;
}
static void raw_close(TSK_IMG_INFO *img){(void)img;} /* owner closes handle and frees wrapper */
static void raw_stat(TSK_IMG_INFO *img,FILE *f){fprintf(f,"STP RAW image: %llu bytes\n",(unsigned long long)img->size);}
static int stopped(void *p){Walk *w=p;return w->cb->stop(w->cb->ctx);}
static void err(Walk *w,const wchar_t *p,const char *msg){w->failed=1;w->cb->error(w->cb->ctx,p,msg);}
static void diagnostic(Walk *w,const char *msg){if(w->cb->diagnostic)w->cb->diagnostic(w->cb->ctx,w->source,msg);}
static void coverage(Walk *w,const char *msg){if(w->cb->coverage_note)w->cb->coverage_note(w->cb->ctx,w->source,msg);}
/* Keep partition identity and TSK error number in CSV-safe diagnostic codes. */
static void region(Walk *w,uint64_t offset,uint64_t length,int state,uint64_t entries){
    if(w->cb->region)w->cb->region(w->cb->ctx,offset,length,state,entries);
}
static void partition_issue(Walk *w,uint64_t offset,const char *reason,int limited){
    char msg[160];snprintf(msg,sizeof(msg),"%s_offset_%llu_tsk_%lu",reason,(unsigned long long)offset,(unsigned long)tsk_error_get_errno());
    if(limited)coverage(w,msg);else err(w,w->source,msg);
    tsk_error_reset();
}
static wchar_t *label(Walk *w,const char *path,const char *name,uint64_t inode,int deleted){
    if(!path)path="";if(!name)name="[unnamed]";
    int a=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0),b=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,NULL,0);
    if(a<=0||b<=0)return NULL;
    size_t cap=wcslen(w->source)+160+(size_t)a+(size_t)b;if(cap>STP_PATH)return NULL;
    wchar_t *s=calloc(cap,sizeof(*s));if(!s)return NULL;
    int n=swprintf_s(s,cap,L"%ls!/[FS@%llu/%ls/inode=%llu]/",w->source,(unsigned long long)w->fs_offset,deleted?L"deleted_candidate":L"allocated",(unsigned long long)inode);
    if(n<0||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,s+n,a)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,s+n+a-1,b)){free(s);return NULL;}return s;
}
static int video_read_at(void *ctx,uint64_t at,unsigned char *data,size_t n){TSK_FS_FILE *f=ctx;return at<=(uint64_t)f->meta->size&&n<=(uint64_t)f->meta->size-at&&tsk_fs_file_read(f,(TSK_OFF_T)at,(char*)data,n,TSK_FS_FILE_READ_FLAG_NONE)==(ssize_t)n;}
static void part_progress(Walk *w,uint64_t local){
    if(!w->cb->metadata_only&&w->cb->progress&&w->total_weight&&!stopped(w))
        w->cb->progress(w->cb->ctx,stp_progress_weighted(w->completed_weight,w->weight,local),w->total_weight);
}
static int eligible_file(TSK_FS_FILE *f,int allow_empty){
    if(!f->name||!f->name->name||!f->meta||f->meta->type!=TSK_FS_META_TYPE_REG||f->meta->size<0||(!allow_empty&&f->meta->size==0))return 0;
    int deleted=(f->meta->flags&TSK_FS_META_FLAG_UNALLOC)!=0;
    if((f->name->flags&TSK_FS_NAME_FLAG_UNALLOC)&&!deleted)return 0;
    return deleted||(f->meta->flags&TSK_FS_META_FLAG_ALLOC);
}
static void metadata_work(Walk *w,LONG state){if(w->raw->reader->telemetry)InterlockedExchange(&w->raw->reader->telemetry->metadata_work,state);}
/* Catalog owns names; TSK file handles are borrowed only during a callback or
   reopened on this same thread after the directory walk finishes. */
static void scan_one_file(TSK_FS_FILE *f,const Candidate *c,Walk *w){
    const wchar_t *name=c->name;
    if(stopped(w))return;
    int document=w->cb->document&&stp_artifact_category_w(name)&&c->size;
    if(document){
        StpFileLocator loc={w->fs_offset,c->inode,c->seq,c->deleted,3,0};
        if(w->raw->recognized<UINT64_MAX)++w->raw->recognized;
        w->cb->document(w->cb->ctx,name,c->ext,video_read_at,f,c->size,&loc);
        activity(w->raw,0);
        /* Preserve the previous expansion of embedded media in ZIP-based
           documents in the explicit Archives mode. */
        if(stopped(w))return;
        if(stp_document_extension(c->ext)){if(!w->cb->ultra)return;}
        else {
            /* Keep prior header-based media discovery for opaque artifact names. */
            BYTE probe[512];size_t pn=c->size<sizeof(probe)?(size_t)c->size:sizeof(probe);
            if(w->cb->catalog_only||!video_read_at(f,0,probe,pn)||!w->cb->accept(w->cb->ctx,probe,pn))return;
        }
    }
    if(w->cb->discover&&stp_deferred_media_kind(c->ext)){
        StpFileLocator loc={w->fs_offset,c->inode,c->seq,c->deleted,0,0};
        if(w->raw->recognized<UINT64_MAX)++w->raw->recognized;
        w->cb->discover(w->cb->ctx,name,c->ext,c->size,&loc);activity(w->raw,0);return;
    }
    if(w->cb->inspect){metadata_work(w,w->cb->alterations?5:1);if(c->size&&w->raw->recognized<UINT64_MAX)++w->raw->recognized;StpFileLocator loc={w->fs_offset,c->inode,c->seq,c->deleted,0};w->cb->inspect(w->cb->ctx,name,c->ext,video_read_at,f,c->size,&loc);return;}
    metadata_work(w,1);
    BYTE head[512];size_t hn=c->size<sizeof(head)?(size_t)c->size:sizeof(head);
    if(!video_read_at(f,0,head,hn)){err(w,name,"forensic_header_read_error");return;}
    if(document&&stp_document_extension(c->ext)&&!(hn>=4&&(!memcmp(head,"PK\003\004",4)||!memcmp(head,"PK\005\006",4))))return;
    if(!w->cb->accept(w->cb->ctx,head,hn))return;
    if(w->raw->recognized<UINT64_MAX)++w->raw->recognized;
    activity(w->raw,0);
    const char *format=stp_video_format(head,hn);
    if(format&&w->cb->video){metadata_work(w,3);w->cb->video(w->cb->ctx,name,video_read_at,f,c->size,format);return;}
    if(c->size>STP_MAX_BYTES){metadata_work(w,4);if(w->cb->large)w->cb->large(w->cb->ctx,name,video_read_at,f,c->size,head,hn);else err(w,name,"forensic_file_size_limit");return;}
    metadata_work(w,2);
    size_t size=(size_t)c->size,at=hn;BYTE *buf=malloc(size);if(!buf){err(w,name,"forensic_allocation_error");return;}memcpy(buf,head,hn);
    while(at<size&&!stopped(w)){size_t n=size-at>1048576?1048576:size-at;if(!video_read_at(f,at,buf+at,n)){err(w,name,"forensic_file_read_error");break;}at+=n;}
    if(at==size&&!stopped(w))w->cb->file(w->cb->ctx,name,buf,size);
    free(buf);
}
static void catalog_free(Walk *w){for(size_t i=0;i<w->count;i++)free(w->catalog[i].name);free(w->catalog);w->catalog=NULL;w->count=w->capacity=0;}
static int compare_inode(const void *a,const void *b){const Candidate *x=a,*y=b;return x->inode<y->inode?-1:x->inode>y->inode?1:0;}
static void metadata_progress(Walk *w);
static int deleted_seen(Walk *w,uint64_t inode,int mark){
    if(!w->deleted_seen||inode<w->seen_first||inode-w->seen_first>=w->seen_count)return 0;
    uint64_t i=inode-w->seen_first;unsigned char mask=(unsigned char)(1u<<(i%8));
    int old=(w->deleted_seen[i/8]&mask)!=0;if(mark)w->deleted_seen[i/8]|=mask;return old;
}
static TSK_WALK_RET_ENUM file_cb(TSK_FS_FILE *f,const char *path,void *p){
    Walk *w=p;if(stopped(w))return TSK_WALK_STOP;
    if(w->raw->entries<UINT64_MAX)++w->raw->entries;
    metadata_progress(w);
    activity(w->raw,0);
    if(!eligible_file(f,w->cb->inspect!=NULL))return TSK_WALK_CONT;
    int deleted=(f->meta->flags&TSK_FS_META_FLAG_UNALLOC)!=0;
    if((w->cb->allocated_only&&deleted)||(w->cb->extension_only&&!stp_media_name(f->name->name))||!(w->cb->metadata_only?stp_metadata_probe_name(f->name->name,deleted,1,0):stp_metadata_probe_name(f->name->name,deleted,w->cb->fast_metadata,w->cb->ultra))){
        ++w->raw->metadata_skipped;
        if(w->raw->reader->telemetry)InterlockedExchange64(&w->raw->reader->telemetry->metadata_skipped,(LONG64)w->raw->metadata_skipped);
        return TSK_WALK_CONT;
    }
    Candidate c={0};c.inode=f->meta->addr;c.seq=f->meta->seq;c.size=(uint64_t)f->meta->size;c.deleted=deleted;
    const char *ext=strrchr(f->name->name,'.');if(ext&&strlen(ext+1)<sizeof(c.ext))memcpy(c.ext,ext+1,strlen(ext+1)+1);
    c.name=label(w,path,f->name->name,c.inode,deleted);
    if(!c.name){
        /* A malformed/oversized name must not terminate a quick enumeration. */
        if(!w->cb->metadata_only)goto fail;
        char fallback[80];snprintf(fallback,sizeof(fallback),"[unavailable_name_inode_%llu].%s",(unsigned long long)c.inode,c.ext[0]?c.ext:"unknown");
        c.name=label(w,"",fallback,c.inode,deleted);
        if(!c.name){coverage(w,"metadata_candidate_name_unavailable_skipped");return TSK_WALK_CONT;}
        coverage(w,"metadata_candidate_name_replaced_with_inode");
    }
    if(deleted)deleted_seen(w,c.inode,1);
    /* Catalog-only/structural checks can publish immediately. Small images
       feed the existing bounded decode/hash/AI pipeline during discovery.
       Other files are deferred, not discarded. No TSK handle crosses threads. */
    if(w->cb->catalog_only||w->cb->inspect||(w->cb->document&&w->cb->discover&&stp_artifact_category_w(c.name))||(w->cb->discover&&stp_deferred_media_kind(c.ext))||stp_metadata_preview_first(c.ext,c.size)){
        if(w->cb->catalog_only&&!(w->cb->document&&stp_artifact_category_w(c.name)&&c.size)){StpFileLocator loc={w->fs_offset,c.inode,c.seq,c.deleted,0};w->cb->inspect(w->cb->ctx,c.name,c.ext,video_read_at,f,c.size,&loc);}
        else scan_one_file(f,&c,w);
        free(c.name);metadata_work(w,0);
        return stopped(w)?TSK_WALK_STOP:TSK_WALK_CONT;
    }
    if(w->count==w->capacity){size_t next=w->capacity?w->capacity*2:1024;if(next<w->capacity||next>SIZE_MAX/sizeof(Candidate)){free(c.name);goto fail;}Candidate *items=realloc(w->catalog,next*sizeof(*items));if(!items){free(c.name);goto fail;}w->catalog=items;w->capacity=next;}
    w->catalog[w->count++]=c;return TSK_WALK_CONT;
fail:w->catalog_failed=1;err(w,w->source,"metadata_catalog_allocation_or_path_error");return TSK_WALK_STOP;
}
/* The metadata walker has no f->name; NTFS FILE_NAME attributes live in
   meta->name2. Discover deleted records even after parent directory removal. */
static TSK_WALK_RET_ENUM deleted_meta_cb(TSK_FS_FILE *f,void *p){
    Walk *w=p;if(stopped(w))return TSK_WALK_STOP;
    if(w->raw->entries<UINT64_MAX)++w->raw->entries;++w->mft_entries;activity(w->raw,0);
    if(!f->meta||f->meta->type!=TSK_FS_META_TYPE_REG||f->meta->size<=0||!(f->meta->flags&TSK_FS_META_FLAG_UNALLOC)||deleted_seen(w,f->meta->addr,0))return TSK_WALK_CONT;
    const char *name=NULL;
    for(TSK_FS_META_NAME_LIST *n=f->meta->name2;n;n=n->next){
        if(!memchr(n->name,0,sizeof(n->name))||!n->name[0])continue;
        if(stp_media_name(n->name)){name=n->name;break;}
        if(!name&&!w->cb->extension_only)name=n->name;
    }
    if(!name&&w->cb->extension_only)return TSK_WALK_CONT;
    Candidate c={0};c.inode=f->meta->addr;c.seq=f->meta->seq;c.size=(uint64_t)f->meta->size;c.deleted=1;
    const char *ext=name?strrchr(name,'.'):NULL;if(ext&&strlen(ext+1)<sizeof(c.ext))memcpy(c.ext,ext+1,strlen(ext+1)+1);
    c.name=label(w,"[MFT]/",name?name:"[unnamed]",c.inode,1);
    if(!c.name){err(w,w->source,"deleted_mft_candidate_name_error");return TSK_WALK_CONT;}
    ++w->mft_candidates;deleted_seen(w,c.inode,1);scan_one_file(f,&c,w);free(c.name);metadata_work(w,0);
    return stopped(w)?TSK_WALK_STOP:TSK_WALK_CONT;
}
static void process_catalog(Walk *w,TSK_FS_INFO *fs){
    if(w->count>1)qsort(w->catalog,w->count,sizeof(*w->catalog),compare_inode);
    if(w->cb->phase)w->cb->phase(w->cb->ctx,w->cb->catalog_only?10:w->cb->alterations?9:8);
    for(size_t i=0;i<w->count&&!stopped(w);i++){
        Candidate *c=&w->catalog[i];
        TSK_FS_FILE *f=tsk_fs_file_open_meta(fs,NULL,c->inode);
        if(!f||!f->meta||f->meta->size<0||(uint64_t)f->meta->size!=c->size||f->meta->seq!=c->seq||f->meta->type!=TSK_FS_META_TYPE_REG||((f->meta->flags&TSK_FS_META_FLAG_UNALLOC)!=0)!=c->deleted){err(w,c->name,"metadata_candidate_changed_or_unreadable");}
        else scan_one_file(f,c,w);
        if(f)tsk_fs_file_close(f);metadata_work(w,0);
        part_progress(w,STP_PROGRESS_UNIT/4+stp_progress_scale(i+1,w->count,STP_PROGRESS_UNIT/4));
    }
}
/* Physical carving uses the already-open read-only device, avoiding TSK's
   metadata cache for sequential reads. Bounds and cancellation stay enforced. */
static int read_at(void *p,uint64_t at,unsigned char *b,size_t n){
    Walk *w=p;if(stopped(w)||at>(uint64_t)w->img->size||n>(uint64_t)w->img->size-at)return 0;
    if(!stp_reader_read(w->raw->reader,at,b,n))return 0;
    activity(w->raw,0);return 1;
}
static int gap(void *p,uint64_t *a,uint64_t *b){StpReader *r=((Walk*)p)->raw->reader;if(!r->skip_bad||!r->bad_valid)return 0;*a=r->last_bad;*b=*a+r->sector;return 1;}
static int carved(void *p,uint64_t at,const unsigned char *b,size_t n,const char *ext){
    Walk *w=p;wchar_t *s=calloc(STP_PATH,sizeof(*s));if(!s){err(w,w->source,"carve_label_allocation_error");return 0;}
    wchar_t suffix[16];if(!MultiByteToWideChar(CP_UTF8,0,ext,-1,suffix,16)||swprintf_s(s,STP_PATH,w->full_carve?L"%ls!/[raw_signature/offset=%llu/length=%llu].%ls":L"%ls!/[unallocated_carve/offset=%llu/length=%llu].%ls",w->source,(unsigned long long)at,(unsigned long long)n,suffix)<0){free(s);err(w,w->source,"carve_label_error");return 0;}
    if(w->raw->recognized<UINT64_MAX)++w->raw->recognized;
    activity(w->raw,0);
    if(w->cb->discover&&stp_deferred_media_kind(ext)){
        StpFileLocator loc={at,0,0,1,0,1};w->cb->discover(w->cb->ctx,s,ext,n,&loc);
    }else w->cb->file(w->cb->ctx,s,b,n);
    free(s);return !stopped(w);
}
typedef struct {Walk *w;uint64_t at,len;} CarvedRegion;
static int carved_read(void *p,uint64_t at,unsigned char *b,size_t n){CarvedRegion *r=p;return at<=r->len&&n<=r->len-at&&read_at(r->w,r->at+at,b,n);}
static int carved_stream(void *p,uint64_t at,uint64_t len,const char *ext){
    Walk *w=p;CarvedRegion r={w,at,len};BYTE head[512];size_t n=len<sizeof(head)?(size_t)len:sizeof(head);
    wchar_t *s=calloc(STP_PATH,sizeof(*s));wchar_t suffix[16];if(!s||!MultiByteToWideChar(CP_UTF8,0,ext,-1,suffix,16)||swprintf_s(s,STP_PATH,w->full_carve?L"%ls!/[raw_signature/offset=%llu/length=%llu].%ls":L"%ls!/[unallocated_carve/offset=%llu/length=%llu].%ls",w->source,(unsigned long long)at,(unsigned long long)len,suffix)<0){free(s);return 0;}
    if(w->cb->discover&&stp_deferred_media_kind(ext)){
        if(w->raw->recognized<UINT64_MAX)++w->raw->recognized;activity(w->raw,0);
        StpFileLocator loc={at,0,0,1,0,1};w->cb->discover(w->cb->ctx,s,ext,len,&loc);
        free(s);return stopped(w)?0:stp_reader_has_bad(w->raw->reader,at,len)?2:1;
    }
    if(!carved_read(&r,0,head,n)){err(w,s,"carved_header_read_error");free(s);return w->raw->reader->skip_bad&&w->raw->reader->bad_valid?2:0;}
    if(w->raw->recognized<UINT64_MAX)++w->raw->recognized;activity(w->raw,0);
    if(w->cb->large)w->cb->large(w->cb->ctx,s,carved_read,&r,len,head,n);else err(w,s,"stream_callback_unavailable");free(s);return stopped(w)?0:stp_reader_has_bad(w->raw->reader,at,len)?2:1;
}
/* Second half measures filesystem block positions already covered; carved
   ranges report their own progress only after bytes have been processed. */
static void block_progress(Walk *w,uint64_t end_offset){
    if(!w->block_size||end_offset<w->fs_offset)return;
    uint64_t exclusive=(end_offset-w->fs_offset)/w->block_size;
    uint64_t done=exclusive>w->first_block?exclusive-w->first_block:0;
    uint64_t total=w->last_block-w->first_block+1;
    part_progress(w,STP_PROGRESS_UNIT/2+stp_progress_scale(done,total,STP_PROGRESS_UNIT/2));
}
static void map_raw_progress(Walk *w,uint64_t done){
    if(done>w->map_done&&w->cb->map_range){w->cb->map_range(w->cb->ctx,w->map_start+w->map_done,done-w->map_done,STP_MAP_RAW);w->map_done=done;}
}
static void carve_progress(void *p,uint64_t done,uint64_t total){
    Walk *w=p;(void)total;map_raw_progress(w,done);block_progress(w,w->begin+done);
}
static void flush_range(Walk *w){
    if(!w->pending)return;w->pending=0;if(stopped(w))return;
    w->map_start=w->begin;w->map_done=0;
    stp_reader_ahead_begin(w->raw->reader,w->begin,w->end-w->begin);
    int rc=stp_carve_range_resilient(w->begin,w->end-w->begin,w->cb->ultra,read_at,carved,carved_stream,stopped,w,carve_progress,gap);
    stp_reader_ahead_end(w->raw->reader);
    if(rc==0&&!stopped(w)){w->range_failed=1;err(w,w->source,"unallocated_range_read_error");}
    else if(rc==2&&!stopped(w)){w->range_failed=1;err(w,w->source,"unallocated_range_interrupted");}
    else if(rc==1){w->raw_bytes_completed+=w->end-w->begin;block_progress(w,w->end);}
}
static TSK_WALK_RET_ENUM block_cb(const TSK_FS_BLOCK *block,void *p){
    Walk *w=p;if(stopped(w))return TSK_WALK_STOP;
    uint64_t bs=block->fs_info->block_size,addr=(uint64_t)block->addr;
    if(!bs||w->fs_offset>(uint64_t)w->img->size||addr>((uint64_t)w->img->size-w->fs_offset)/bs){err(w,w->source,"invalid_block_offset");return TSK_WALK_ERROR;}
    if(addr!=w->next_block){err(w,w->source,"filesystem_block_walk_gap");return TSK_WALK_ERROR;}
    ++w->next_block;
    uint64_t at=w->fs_offset+addr*bs;if(bs>(uint64_t)w->img->size-at){err(w,w->source,"invalid_block_length");return TSK_WALK_ERROR;}
    if(!(block->flags&TSK_FS_BLOCK_FLAG_UNALLOC)){flush_range(w);if(stopped(w))return TSK_WALK_STOP;block_progress(w,at+bs);return TSK_WALK_CONT;}
    if(w->pending&&w->end!=at)flush_range(w);
    if(stopped(w))return TSK_WALK_STOP;
    if(!w->pending){w->begin=at;w->pending=1;}w->end=at+bs;
    /* Do not split contiguous ranges: objects may cross arbitrary boundaries. */
    return TSK_WALK_CONT;
}
/* Count the same directory callbacks, without opening file content, invoking AI,
   publishing candidates or touching coverage. The real walk remains authoritative. */
static TSK_FS_DIR_WALK_FLAG_ENUM directory_flags(const Walk *w){
    return (TSK_FS_DIR_WALK_FLAG_ENUM)(TSK_FS_DIR_WALK_FLAG_ALLOC| (w->cb->allocated_only?0:TSK_FS_DIR_WALK_FLAG_UNALLOC)|TSK_FS_DIR_WALK_FLAG_RECURSE);
}
static TSK_WALK_RET_ENUM count_entry(TSK_FS_FILE *f,const char *path,void *p){
    Walk *w=p;(void)f;(void)path;
    if(stopped(w))return TSK_WALK_STOP;
    if(w->counted_entries==UINT64_MAX){w->planned_valid=0;return TSK_WALK_STOP;}
    ++w->counted_entries;
    if(w->cb->metadata_only){w->raw->entries=w->counted_entries;activity(w->raw,0);}
    return TSK_WALK_CONT;
}
static void count_fs(Walk *w,TSK_FS_INFO *fs){
    if(stopped(w)||!w->planned_valid)return;
    if(tsk_fs_dir_walk(fs,fs->root_inum,directory_flags(w),count_entry,w)&&!stopped(w)){
        w->planned_valid=0;tsk_error_reset();
    }
}
static void count_start(Walk *w){
    w->planned_valid=1;w->raw->entries=0;w->counted_entries=0;
    if(w->cb->phase)w->cb->phase(w->cb->ctx,1);
    activity(w->raw,1);
}
static void count_finish(Walk *w){
    if(stopped(w))return;
    w->planned_entries=w->counted_entries;w->raw->entries=0;
    if(w->cb->phase)w->cb->phase(w->cb->ctx,5);
    activity(w->raw,1);
    if(w->planned_valid&&w->planned_entries&&w->cb->progress&&!stopped(w))w->cb->progress(w->cb->ctx,0,w->planned_entries);
}
static void metadata_progress(Walk *w){
    if(w->cb->metadata_only&&w->planned_valid&&w->planned_entries&&w->cb->progress&&!stopped(w))
        w->cb->progress(w->cb->ctx,w->raw->entries,w->planned_entries);
    else if(!w->cb->metadata_only&&w->partition_count_valid&&w->partition_entries)
        part_progress(w,stp_progress_scale(w->raw->entries-w->partition_base,w->partition_entries,STP_PROGRESS_UNIT/4));
}
static int scan_fs(Walk *w,TSK_FS_INFO *fs){
    w->fs_offset=(uint64_t)fs->offset;w->pending=0;w->catalog_failed=0;w->range_failed=0;int walk_ok=1;
    TSK_FS_DIR_WALK_FLAG_ENUM flags=directory_flags(w);
    part_progress(w,0);
    if(!w->cb->metadata_only&&!w->cb->discover){
        w->partition_base=w->raw->entries;w->counted_entries=0;w->planned_valid=1;
        if(w->cb->phase)w->cb->phase(w->cb->ctx,1);
        count_fs(w,fs);w->partition_entries=w->counted_entries;w->partition_count_valid=w->planned_valid;
        if(w->cb->phase)w->cb->phase(w->cb->ctx,5);
    }
    if(w->cb->discover){w->partition_count_valid=0;if(w->cb->phase)w->cb->phase(w->cb->ctx,5);}
    int walk_mft=!w->cb->allocated_only&&!w->cb->metadata_only&&TSK_FS_TYPE_ISNTFS(fs->ftype)&&fs->last_inum>=fs->first_inum;
    if(walk_mft){
        uint64_t count=(uint64_t)fs->last_inum-(uint64_t)fs->first_inum;
        if(count<UINT64_C(536870912)){w->seen_count=count+1;w->seen_first=fs->first_inum;w->deleted_seen=calloc((size_t)((w->seen_count+7)/8),1);}
        /* Allocation failure does not prevent recovery; duplicates may occur. */
    }
    activity(w->raw,1);
    if(!stopped(w)&&tsk_fs_dir_walk(fs,fs->root_inum,flags,file_cb,w)&&!stopped(w)){walk_ok=0;partition_issue(w,w->fs_offset,"filesystem_directory_walk_error",0);}
    activity(w->raw,1);
    if(w->catalog_failed)walk_ok=0;
    if(!w->cb->metadata_only&&w->partition_count_valid&&!stopped(w)&&w->raw->entries-w->partition_base!=w->partition_entries){walk_ok=0;err(w,w->source,"metadata_inventory_changed_during_scan");}
    if(!stopped(w)&&!w->cb->metadata_only){part_progress(w,STP_PROGRESS_UNIT/4);process_catalog(w,fs);}
    catalog_free(w);
    if(walk_mft&&!stopped(w)){
        w->mft_entries=w->mft_candidates=0;
        int rc=tsk_fs_meta_walk(fs,fs->first_inum,fs->last_inum,(TSK_FS_META_FLAG_ENUM)(TSK_FS_META_FLAG_UNALLOC|TSK_FS_META_FLAG_USED),deleted_meta_cb,w);
        if(rc&&!stopped(w)){walk_ok=0;partition_issue(w,w->fs_offset,"deleted_mft_walk_error",0);}
        char note[160];snprintf(note,sizeof(note),"deleted_mft_walk_%s_offset_%llu_records_%llu_new_candidates_%llu",stopped(w)||rc?"incomplete":"finished",(unsigned long long)w->fs_offset,(unsigned long long)w->mft_entries,(unsigned long long)w->mft_candidates);diagnostic(w,note);
    }
    free(w->deleted_seen);w->deleted_seen=NULL;w->seen_count=0;
    if(w->cb->metadata_only){if(walk_ok&&!stopped(w))metadata_progress(w);return walk_ok&&!stopped(w);}
    if(!stopped(w))part_progress(w,STP_PROGRESS_UNIT/2);
    w->raw_bytes_completed=0;
    if(!stopped(w)&&fs->last_block_act>=fs->first_block){
        if(w->cb->phase)w->cb->phase(w->cb->ctx,3);
        activity(w->raw,1);
        w->first_block=fs->first_block;w->last_block=fs->last_block_act;w->block_size=fs->block_size;w->next_block=w->first_block;
        TSK_FS_BLOCK_WALK_FLAG_ENUM bf=(TSK_FS_BLOCK_WALK_FLAG_ENUM)(TSK_FS_BLOCK_WALK_FLAG_ALLOC|TSK_FS_BLOCK_WALK_FLAG_UNALLOC|TSK_FS_BLOCK_WALK_FLAG_CONT|TSK_FS_BLOCK_WALK_FLAG_META|TSK_FS_BLOCK_WALK_FLAG_AONLY);
        if(tsk_fs_block_walk(fs,fs->first_block,fs->last_block_act,bf,block_cb,w)&&!stopped(w)){w->pending=0;walk_ok=0;err(w,w->source,"filesystem_block_walk_error");}else {flush_range(w);if(!stopped(w)&&w->next_block!=w->last_block+1){walk_ok=0;err(w,w->source,"filesystem_block_walk_truncated");}}
    }else if(!stopped(w)){walk_ok=0;err(w,w->source,"filesystem_block_range_invalid");}
    if(w->range_failed)walk_ok=0;
    {char note[160];snprintf(note,sizeof(note),"unallocated_block_walk_%s_offset_%llu_completed_raw_bytes_%llu",walk_ok&&!stopped(w)?"finished":"incomplete",(unsigned long long)w->fs_offset,(unsigned long long)w->raw_bytes_completed);diagnostic(w,note);}
    if(walk_ok&&!stopped(w))part_progress(w,STP_PROGRESS_UNIT);
    activity(w->raw,1);
    return walk_ok&&!stopped(w);
}
/* Extra readers are dispatched only for a partition TSK cannot open. */
typedef struct {Walk *w;uint64_t start,length;} Extra;
static int extra_read(void *p,uint64_t at,unsigned char *b,size_t n){Extra *e=p;return at<=e->length&&n<=e->length-at&&read_at(e->w,e->start+at,b,n);}
static int extra_stop(void *p){return stopped(((Extra*)p)->w);}
static void extra_entry(void *p){Walk *w=((Extra*)p)->w;if(w->raw->entries<UINT64_MAX)++w->raw->entries;activity(w->raw,0);}
static void extra_error(void *p,const char *msg){Walk *w=((Extra*)p)->w;err(w,w->source,msg);}
static int udf_file(void *p,const char *path,uint64_t size,StpReadAt read,void *ctx){
    Walk *w=((Extra*)p)->w;BYTE head[512];size_t hn=size<sizeof(head)?(size_t)size:sizeof(head);
    if(stopped(w)||!hn)return 1;
    if(!read(ctx,0,head,hn))return 0;
    if(!w->cb->accept(w->cb->ctx,head,hn))return 1;
    if(w->raw->recognized<UINT64_MAX)++w->raw->recognized;activity(w->raw,0);
    wchar_t *name=label(w,"",path[0]=='/'?path+1:path,0,0);if(!name)return 0;
    const char *format=stp_video_format(head,hn);
    if(format&&w->cb->video){w->cb->video(w->cb->ctx,name,read,ctx,size,format);free(name);return 1;}
    if(size>STP_MAX_BYTES){if(w->cb->large)w->cb->large(w->cb->ctx,name,read,ctx,size,head,hn);else err(w,name,"udf_file_size_limit");free(name);return 1;}
    BYTE *buf=malloc((size_t)size);if(!buf){free(name);return 0;}memcpy(buf,head,hn);
    size_t at=hn;while(at<size&&!stopped(w)){size_t n=size-at>1048576?1048576:(size_t)size-at;if(!read(ctx,at,buf+at,n))break;at+=n;}
    if(at==size&&!stopped(w))w->cb->file(w->cb->ctx,name,buf,(size_t)size);
    free(buf);free(name);return at==size||stopped(w);
}
static void extra_progress(void *p,uint64_t done,uint64_t total){Walk *w=p;map_raw_progress(w,done);part_progress(w,stp_progress_scale(done,total,STP_PROGRESS_UNIT));}
static int scan_raw_region(Walk *w,uint64_t start,uint64_t length,int full){
    if(stopped(w))return 0;
    if(w->cb->metadata_only){region(w,start,length,STP_REGION_RAW_SKIPPED,0);return 1;}
    if(w->cb->phase)w->cb->phase(w->cb->ctx,6);
    w->full_carve=full;
    w->map_start=start;w->map_done=0;
    stp_reader_ahead_begin(w->raw->reader,start,length);
    int rc=stp_carve_range_resilient(start,length,w->cb->ultra,read_at,carved,carved_stream,stopped,w,extra_progress,gap);
    stp_reader_ahead_end(w->raw->reader);
    w->full_carve=0;
    if(rc!=1&&!stopped(w))err(w,w->source,"raw_region_scan_incomplete");
    if(rc==1)part_progress(w,STP_PROGRESS_UNIT);
    region(w,start,length,rc==1?STP_REGION_RAW_SCANNED:STP_REGION_INCOMPLETE,0);
    activity(w->raw,1);return rc==1;
}
static int scan_extra(Walk *w,uint64_t start,uint64_t length){
    if(w->cb->metadata_only){partition_issue(w,start,"metadata_only_filesystem_not_supported",1);region(w,start,length,STP_REGION_UNSUPPORTED,0);return 0;}
    Extra e={w,start,length};w->fs_offset=start;
    StpFsKind kind=stp_fs_probe(extra_read,&e,length);
    if(stopped(w))return 0;
    char note[128];snprintf(note,sizeof(note),"%s_metadata_unavailable_or_partial_raw_signatures",stp_fs_kind_name(kind));
    coverage(w,note);
    if(kind==STP_FS_UDF){
        if(w->cb->phase)w->cb->phase(w->cb->ctx,5);
        StpUdfCallbacks cb={&e,extra_read,extra_stop,udf_file,extra_entry,extra_error};
        int rc=stp_udf_walk(length,&cb);
        if(rc!=1&&!stopped(w))coverage(w,"udf_walk_incomplete_trying_raw_signatures");
    }
    /* UNKNOWN is not a reason to skip the range. No allocation map exists,
       so these are raw candidates, not necessarily deleted files. */
    return scan_raw_region(w,start,length,1);
}
static int data_partition(const TSK_VS_PART_INFO *p){
    return p&&p->len&&!(p->flags&TSK_VS_PART_FLAG_META)&&
        (p->flags&(TSK_VS_PART_FLAG_ALLOC|TSK_VS_PART_FLAG_UNALLOC));
}
typedef struct {uint64_t start,length;int unallocated;} DiskRegion;
static int region_order(const void *a,const void *b){const DiskRegion *x=a,*y=b;return x->start<y->start?-1:x->start>y->start?1:0;}
static int scan_partition(Walk *w,uint64_t start,uint64_t length,int unallocated){
    if(stopped(w)||!length)return 0;
    w->weight=length;
    if(unallocated)return scan_raw_region(w,start,length,1)&&!w->cb->metadata_only;
    TSK_FS_INFO *fs=tsk_fs_open_img(w->img,(TSK_OFF_T)start,TSK_FS_TYPE_DETECT);
    if(!fs)return scan_extra(w,start,length);
    uint64_t before=w->raw->entries,extent=0;
    int geometry=fs->block_size&&fs->last_block_act>=fs->first_block&&fs->last_block_act<UINT64_MAX&&((uint64_t)fs->last_block_act+1)<=length/fs->block_size;
    if(geometry)extent=((uint64_t)fs->last_block_act+1)*fs->block_size;
    if(!geometry||fs->last_block_act<fs->last_block){err(w,w->source,"filesystem_extent_invalid_or_truncated");tsk_fs_close(fs);region(w,start,length,STP_REGION_INCOMPLETE,0);if(!w->cb->metadata_only&&!stopped(w))scan_raw_region(w,start,length,1);return 0;}
    if(!w->cb->metadata_only)w->weight=extent;
    int ok=scan_fs(w,fs);tsk_fs_close(fs);
    region(w,start,extent,ok?STP_REGION_WALKED:STP_REGION_INCOMPLETE,w->raw->entries-before);
    if(!ok&&!w->cb->metadata_only&&!stopped(w)){coverage(w,"metadata_walk_failed_full_raw_fallback_possible_duplicates");w->weight=length;scan_raw_region(w,start,length,1);}
    else if(length>extent&&!stopped(w)){w->completed_weight+=extent;w->weight=length-extent;int tail=scan_raw_region(w,start+extent,length-extent,1);w->completed_weight-=extent;if(!tail)ok=0;}
    w->weight=length;return ok;
}
int stp_deep_scan(StpReader *reader,const wchar_t *source,const StpDeep *cb){
    RawImage *r=calloc(1,sizeof(*r));if(!r)return 0;r->reader=reader;r->cb=cb;r->base.tag=TSK_IMG_INFO_TAG;
    TSK_IMG_INFO *img=tsk_img_open_external(r,(TSK_OFF_T)reader->size,reader->sector,raw_read,raw_close,raw_stat);
    if(!img){free(r);return 0;}
    Walk w={0};w.img=img;w.cb=cb;w.source=source;w.raw=r;w.total_weight=reader->size;int count=0;
    DiskRegion *parts=NULL;size_t n=0;
    TSK_VS_INFO *vs=reader->physical==STP_BLOCK_VOLUME?NULL:tsk_vs_open(img,0,TSK_VS_TYPE_DETECT);
    if(vs){
        if(vs->part_count>SIZE_MAX/sizeof(*parts)||!(parts=calloc((size_t)vs->part_count? (size_t)vs->part_count:1,sizeof(*parts)))){tsk_vs_close(vs);tsk_img_close(img);free(r);return 0;}
        for(TSK_PNUM_T i=0;i<vs->part_count&&!stopped(&w);i++){
            const TSK_VS_PART_INFO *part=tsk_vs_part_get(vs,i);if(!part){err(&w,source,"partition_table_entry_unreadable");continue;}if(!data_partition(part))continue;
            if(!vs->block_size||(uint64_t)part->start>reader->size/vs->block_size){err(&w,source,"partition_offset_error");continue;}
            uint64_t start=(uint64_t)part->start*vs->block_size;
            if((uint64_t)part->len>(reader->size-start)/vs->block_size){err(&w,source,"partition_length_error");continue;}
            parts[n++]=(DiskRegion){start,(uint64_t)part->len*vs->block_size,(part->flags&TSK_VS_PART_FLAG_UNALLOC)!=0};
        }
        tsk_vs_close(vs);qsort(parts,n,sizeof(*parts),region_order);
    }else tsk_error_reset();
    if(!n&&!stopped(&w)){
        free(parts);parts=calloc(1,sizeof(*parts));if(!parts){tsk_img_close(img);free(r);return 0;}parts[0]=(DiskRegion){0,reader->size,0};n=1;
    }
    if(cb->metadata_only){
        count_start(&w);
        for(size_t i=0;i<n&&!stopped(&w)&&w.planned_valid;i++){
            if(parts[i].unallocated)continue;TSK_FS_INFO *fs=tsk_fs_open_img(img,(TSK_OFF_T)parts[i].start,TSK_FS_TYPE_DETECT);
            if(fs){count_fs(&w,fs);tsk_fs_close(fs);}else tsk_error_reset();
        }
        count_finish(&w);
        if(!w.planned_valid&&!stopped(&w))coverage(&w,"metadata_inventory_count_incomplete");
    }
    uint64_t cursor=0;
    for(size_t i=0;i<n&&!stopped(&w);i++){
        DiskRegion part=parts[i];
        if(part.start<cursor){err(&w,source,"partition_overlap_coverage_uncertain");if(part.start+part.length>cursor){uint64_t end=part.start+part.length;w.weight=end-cursor;if(scan_raw_region(&w,cursor,w.weight,1)&&!cb->metadata_only){++count;w.completed_weight+=w.weight;}cursor=end;}continue;}
        if(part.start>cursor){w.weight=part.start-cursor;if(scan_raw_region(&w,cursor,w.weight,1)&&!cb->metadata_only){++count;w.completed_weight+=w.weight;}}
        if(scan_partition(&w,part.start,part.length,part.unallocated)){++count;if(!cb->metadata_only)w.completed_weight+=part.length;}
        cursor=part.start+part.length;
    }
    if(cursor<reader->size&&!stopped(&w)){w.weight=reader->size-cursor;if(scan_raw_region(&w,cursor,w.weight,1)&&!cb->metadata_only){++count;w.completed_weight+=w.weight;}}
    free(parts);
    if(cb->metadata_only&&w.planned_valid&&!stopped(&w)&&r->entries!=w.planned_entries)coverage(&w,"metadata_inventory_changed_during_scan");
    if(!count&&!stopped(&w)&&!w.failed)err(&w,source,"no_supported_filesystem_scanned");
    activity(r,1);tsk_img_close(img);free(r);return count>0&&!w.failed&&!cb->stop(cb->ctx);
}

/* On-demand decoding uses an independent TSK/reader context on the original
   read-only handle, never a borrowed TSK file or a path parsed from a label. */
#include "ai.h"
#include "video_scan.h"
typedef struct {StpLazyPreview *task;TSK_FS_FILE *file;StpReader *reader;uint64_t remaining;ULONGLONG deadline;} LazyRead;
static int lazy_stop(void *p){StpLazyPreview *t=p;return t&&InterlockedCompareExchange(&t->cancel,0,0)!=0;}
static int lazy_read(void *ctx,uint64_t off,unsigned char *buf,size_t n){
    LazyRead *r=ctx;if(lazy_stop(r->task)||GetTickCount64()>=r->deadline||n>r->remaining)return 0;
    r->remaining-=n;
    if(r->task->locator.raw){
        uint64_t base=r->task->locator.fs_offset;
        return off<=r->task->size&&n<=r->task->size-off&&base<=r->reader->size&&r->task->size<=r->reader->size-base&&stp_reader_read(r->reader,base+off,buf,n);
    }
    return video_read_at(r->file,off,buf,n);
}
typedef struct {StpReader reader; RawImage *raw; TSK_IMG_INFO *img; TSK_FS_INFO *fs; StpDeep cb; uint64_t fs_offset;} PreviewContext;
void stp_deep_preview_context_close(void *context){
    PreviewContext *c=context;if(!c)return;c->cb.ctx=NULL;
    if(c->fs)tsk_fs_close(c->fs);if(c->img)tsk_img_close(c->img);free(c->raw);stp_reader_close(&c->reader);free(c);
}
static PreviewContext *preview_context(StpLazyPreview *t){
    void **slot=stp_preview_source_context(t->source,t->lane);if(!slot)return NULL;
    PreviewContext *c=*slot;
    if(!c){
        c=calloc(1,sizeof(*c));if(!c)return NULL;
        c->cb.stop=lazy_stop;c->cb.ctx=t;
        if(!stp_reader_init_independent(&c->reader,stp_preview_source_handle(t->source),stp_preview_source_physical(t->source)))goto fail;
        if(!stp_preview_source_matches(t->source,c->reader.handle)){t->source_blocked=1;goto fail;}
        if(!stp_preview_destination_safe(t->source,c->reader.handle)){t->source_blocked=2;goto fail;}
        c->raw=calloc(1,sizeof(*c->raw));if(!c->raw)goto fail;
        c->raw->reader=&c->reader;c->raw->cb=&c->cb;c->raw->base.tag=TSK_IMG_INFO_TAG;
        c->img=tsk_img_open_external(c->raw,(TSK_OFF_T)c->reader.size,c->reader.sector,raw_read,raw_close,raw_stat);if(!c->img)goto fail;
        *slot=c;
    }
    c->cb.ctx=t;
    if(!stp_preview_source_matches(t->source,c->reader.handle)){t->source_blocked=1;goto fail;}
    t->source_verified=1;
    if(t->locator.fs_offset>=c->reader.size)goto fail;
    if(t->locator.raw)return c;
    if(c->fs&&c->fs_offset!=t->locator.fs_offset){tsk_fs_close(c->fs);c->fs=NULL;}
    if(!c->fs){c->fs=tsk_fs_open_img(c->img,(TSK_OFF_T)t->locator.fs_offset,TSK_FS_TYPE_DETECT);if(!c->fs)goto fail;c->fs_offset=t->locator.fs_offset;}
    return c;
fail: *slot=NULL;stp_deep_preview_context_close(c);return NULL;
}
int stp_deep_preview(StpLazyPreview *t){
    if(!t->source||!t->size||lazy_stop(t))return 0;
    PreviewContext *c=preview_context(t);if(!c)return 0;
    TSK_FS_FILE *file=t->locator.raw?NULL:tsk_fs_file_open_meta(c->fs,NULL,(TSK_INUM_T)t->locator.inode);int ok=0;
    if(t->locator.raw&&t->size>c->reader.size-t->locator.fs_offset)goto done;
    if(!t->locator.raw&&(!file||!file->meta||file->meta->size<0||(uint64_t)file->meta->size!=t->size||file->meta->seq!=t->locator.sequence||file->meta->type!=TSK_FS_META_TYPE_REG||((file->meta->flags&TSK_FS_META_FLAG_UNALLOC)!=0)!=t->locator.deleted))goto done;
    LazyRead read={t,file,&c->reader,t->locator.kind==2?UINT64_C(134217728):UINT64_C(67108864),GetTickCount64()+20000};
    if(t->locator.kind==2){
        BYTE head[512];size_t n=t->size<sizeof(head)?(size_t)t->size:sizeof(head);
        if(!lazy_read(&read,0,head,n))goto done;
        const char *fmt=stp_video_format(head,n);if(!fmt)goto done;
        /* Limit the first attempt to 8 MiB. If the container needs more
           analysis, a selected video can retry within the original total
           128 MiB read budget. Background work must remain short. */
        const uint64_t total=read.remaining,fast=UINT64_C(8388608);
        read.remaining=fast;read.deadline=GetTickCount64()+2000;
        ok=stp_video_thumbnail(lazy_read,&read,t->size,fmt,&t->pixels,&t->actual,&t->cancel,1);
        if(!ok&&!lazy_stop(t)&&t->lane==STP_LAZY_VIDEO_LANE){
            read.remaining=total-(fast-read.remaining);read.deadline=GetTickCount64()+8000;
            ok=stp_video_thumbnail(lazy_read,&read,t->size,fmt,&t->pixels,&t->actual,&t->cancel,0);
        }
    }else if(t->locator.kind==1&&stp_quick_preview_allowed(t->size)){
        size_t size=(size_t)t->size,at=0;BYTE *buf=malloc(size);if(!buf)goto done;
        while(at<size){size_t n=size-at>1048576?1048576:size-at;if(!lazy_read(&read,at,buf+at,n))break;at+=n;}
        StpAI ai={0};if(at==size&&!lazy_stop(t)&&stp_sha256(buf,size,t->bytes_hash)&&stp_ai_open(&ai,NULL,2,0,1)){double score;unsigned frames;stp_ai_image(&ai,buf,size,&score,&frames,&t->pixels);ok=stp_pixels_size(&t->pixels)>0;}stp_ai_close(&ai);free(buf);
    }
done:if(file)tsk_fs_file_close(file);c->cb.ctx=NULL;return ok&&!lazy_stop(t);
}

/* A separate context is essential: the thumbnail lanes may be busy reading
   the same source. Never borrow their TSK objects or a scan-thread file. */
struct StpPlaybackReader { PreviewContext *context; TSK_FS_FILE *file; volatile LONG *cancel; uint64_t raw_offset,raw_size; int raw; };
static int playback_stop(void *p){volatile LONG *stop=p;return stop&&InterlockedCompareExchange(stop,0,0)!=0;}
void stp_playback_reader_close(StpPlaybackReader *r){
    if(!r)return;
    if(r->file)tsk_fs_file_close(r->file);
    stp_deep_preview_context_close(r->context);free(r);
}
StpPlaybackReader *stp_playback_reader_open(StpPreviewSource *source,StpFileLocator loc,uint64_t size,volatile LONG *cancel){
    if(!source||(loc.kind!=1&&loc.kind!=2&&loc.kind!=3)||(loc.kind==3&&loc.raw)||!size||playback_stop((void*)cancel))return NULL;
    StpPlaybackReader *r=calloc(1,sizeof(*r));if(!r)return NULL;
    PreviewContext *c=calloc(1,sizeof(*c));r->context=c;r->cancel=cancel;if(!c)goto fail;
    c->cb.stop=playback_stop;c->cb.ctx=(void*)cancel;
    if(!stp_reader_init_independent(&c->reader,stp_preview_source_handle(source),stp_preview_source_physical(source))||loc.fs_offset>=c->reader.size||!stp_preview_source_matches(source,c->reader.handle)||!stp_preview_destination_safe(source,c->reader.handle))goto fail;
    if(loc.raw){if(size>c->reader.size-loc.fs_offset)goto fail;r->raw=1;r->raw_offset=loc.fs_offset;r->raw_size=size;return r;}
    c->raw=calloc(1,sizeof(*c->raw));if(!c->raw)goto fail;
    c->raw->reader=&c->reader;c->raw->cb=&c->cb;c->raw->base.tag=TSK_IMG_INFO_TAG;
    c->img=tsk_img_open_external(c->raw,(TSK_OFF_T)c->reader.size,c->reader.sector,raw_read,raw_close,raw_stat);if(!c->img)goto fail;
    c->fs=tsk_fs_open_img(c->img,(TSK_OFF_T)loc.fs_offset,TSK_FS_TYPE_DETECT);if(!c->fs)goto fail;
    r->file=tsk_fs_file_open_meta(c->fs,NULL,(TSK_INUM_T)loc.inode);
    if(!r->file||!r->file->meta||r->file->meta->size<0||(uint64_t)r->file->meta->size!=size||r->file->meta->seq!=loc.sequence||r->file->meta->type!=TSK_FS_META_TYPE_REG||((r->file->meta->flags&TSK_FS_META_FLAG_UNALLOC)!=0)!=loc.deleted)goto fail;
    return r;
fail: stp_playback_reader_close(r);return NULL;
}
int stp_playback_reader_read(StpPlaybackReader *r,uint64_t off,unsigned char *buf,size_t n){
    if(!r||playback_stop((void*)r->cancel))return 0;
    if(r->raw)return off<=r->raw_size&&n<=r->raw_size-off&&stp_reader_read(&r->context->reader,r->raw_offset+off,buf,n);
    return video_read_at(r->file,off,buf,n);
}
