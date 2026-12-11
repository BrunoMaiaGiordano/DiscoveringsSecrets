#include "corruption.h"
#include "quick_scan.h"
#include "metadata_filter.h"
#include "discovery_policy.h"
#include "analysis_policy.h"
#include <math.h>
/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "stp.h"
#include "ai.h"
#include "core.h"
#include "image_formats.h"
#include "deep.h"
#include "lazy_preview.h"
#include "pdf_scan.h"
#include "video_scan.h"
#include "progress_math.h"
#include "folder_scope.h"
#include <fpdfview.h>
#include <archive.h>
#include <archive_entry.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define ARCHIVE_LIMIT (256u*1024u*1024u)
#define ENTRY_LIMIT 5000u
#define DEPTH_LIMIT 3u
#define DIR_LIMIT 128u
typedef struct Scan Scan;
typedef struct ImagePipeline ImagePipeline;
typedef struct AsyncAI AsyncAI;
#include "coverage_state.h"
struct Scan { StpCoverage coverage; StpJob *job; StpAI ai; HANDLE report; StpDone done; int write_error; size_t budget; StpStore *store; unsigned entries; char model_hash[65]; const StpVideoInfo *video; StpReadAt video_read; void *video_source; const char *video_format; uint64_t video_cached_offset,video_cached_len; uint64_t planned,completed; const wchar_t *folder_root,*folder_destination; wchar_t *folder_resolved; int counting,last_percent,metadata_limited,folder_limited; ULONGLONG last_percent_tick,last_deep_pump; StpResult *pending; ImagePipeline *pipeline; int backend,document; const char *stream_ext; StpPreviewSource *preview_source; StpFileLocator locator; AsyncAI *async; StpResult *published; CRITICAL_SECTION *report_lock; };
static void pipeline_pump(Scan *s,int wait);
static int pipeline_submit(Scan *s,const wchar_t *path,const BYTE *data,size_t len);
static void pipeline_finish(Scan *s);
static int pipeline_open(Scan *s);
static void scan_percent(void *ctx,uint64_t done,uint64_t total){
    Scan *s=ctx;if(!total)return;
    int fine=s->job->image_source&&!s->job->signature_only;
    int pct=fine?stp_progress_millipercent(done,total):stp_progress_percent(done,total);
    ULONGLONG now=GetTickCount64();
    if(pct>s->last_percent&&(!fine||!s->last_percent_tick||now-s->last_percent_tick>=200||pct==99999)){
        s->last_percent=pct;s->last_percent_tick=now;PostMessageW(s->job->window,STP_WM_SCAN_PERCENT,(WPARAM)pct,(LPARAM)fine);
    }
}
static void scan_phase(void *ctx,unsigned phase){Scan *s=ctx;s->last_percent_tick=0;PostMessageW(s->job->window,STP_WM_SCAN_PHASE,(WPARAM)phase,0);}
static void scan_activity(void *ctx,uint64_t entries,uint64_t read_bytes,uint64_t device_bytes,uint64_t recognized){Scan *s=ctx;PostMessageW(s->job->window,STP_WM_SCAN_IO,(WPARAM)device_bytes,(LPARAM)recognized);PostMessageW(s->job->window,STP_WM_SCAN_ACTIVITY,(WPARAM)entries,(LPARAM)read_bytes);}
static int stopped(Scan *s){return s->write_error||InterlockedCompareExchange(&s->job->cancel,0,0);}
static int write_all(HANDLE h,const void *data,size_t len){const BYTE *p=data;while(len){DWORD chunk=len>65536?65536:(DWORD)len,n=0;if(!WriteFile(h,p,chunk,&n,NULL)||!n)return 0;p+=n;len-=n;}return 1;}
static wchar_t *join(const wchar_t *a,const wchar_t *b){size_t x=wcslen(a),y=wcslen(b);int slash=x&&a[x-1]!=L'\\';if(x+y+slash>=STP_PATH)return NULL;wchar_t *p=malloc((x+y+slash+1)*sizeof(*p));if(!p)return NULL;wmemcpy(p,a,x);if(slash)p[x++]=L'\\';wmemcpy(p+x,b,y+1);return p;}
static wchar_t *entry_path(const wchar_t *a,const char *name){if(!name)name="[unknown]";int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,NULL,0);if(n<=0||n>STP_PATH)return NULL;size_t x=wcslen(a);if(x+3+(size_t)n>=STP_PATH)return NULL;wchar_t *p=malloc((x+3+n)*sizeof(*p));if(!p)return NULL;wmemcpy(p,a,x);wmemcpy(p+x,L"!/",2);if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,p+x+2,n)){free(p);return NULL;}return p;}
void stp_result_free(StpResult *r){if(r){stp_store_release(r->store);stp_preview_source_release(r->preview_source);free(r->path);free(r);}}
int stp_result_pixels(const StpResult *r,StpPixels *out){
    if(!r||!r->pixel_len||!out)return 0;
    StpPixels p=r->pixels;p.bgra=malloc(r->pixel_len);if(!p.bgra)return 0;
    if(stp_pixels_size(&p)!=r->pixel_len||!stp_store_read(r->store,r->pixel_offset,p.bgra,r->pixel_len)){stp_pixels_free(&p);return 0;}
    stp_pixels_free(out);*out=p;return 1;
}
static const char *media_ext(const BYTE *b,size_t n,int pdf,const char *vf){
    if(pdf)return "pdf";
    if(vf){if(!strcmp(vf,"avi"))return "avi";if(!strcmp(vf,"matroska"))return "mkv";if(!strcmp(vf,"mov"))return "mp4";if(!strcmp(vf,"flv"))return "flv";if(!strcmp(vf,"asf"))return "asf";if(!strcmp(vf,"mpegts"))return "ts";return "mpg";}
    const char *ext=stp_image_format(b,n);if(ext)return ext;
    return "bin";
}
static int retain_video(Scan *s,StpResult *r){
    BYTE *b=malloc(1048576);uint64_t pos=0,off=0;int ok=b!=NULL;
    while(ok&&pos<r->bytes){size_t n=(size_t)((r->bytes-pos)>1048576?1048576:r->bytes-pos);
        if(stopped(s)||!s->video_read(s->video_source,pos,b,n)||!stp_store_append(s->store,b,n,&off)){ok=0;break;}
        if(!pos)r->original_offset=off;else if(off!=r->original_offset+pos){ok=0;break;}pos+=n;
    }free(b);if(ok)r->original_len=pos;return ok;
}
static void post_row(Scan *s,const wchar_t *path,double score,const wchar_t *status,const char *hash,unsigned frames,size_t bytes,int pdf,StpPixels *pix,const BYTE *original){
    StpResult *r=calloc(1,sizeof(*r));if(!r){s->write_error=1;return;}r->path=_wcsdup(path);if(!r->path){free(r);s->write_error=1;return;}r->score=score;r->bytes=bytes;r->frames=frames;r->pdf=pdf;r->media=(bytes!=0);r->document=s->document;if(s->video){r->video=1;r->video_best_ms=s->video->best_ms;r->video_duration_ms=s->video->duration_ms;r->video_estimated_time=s->video->estimated_time;}
    wcsncpy_s(r->status,64,status,_TRUNCATE);strncpy_s(r->hash,sizeof(r->hash),hash,_TRUNCATE);
    size_t n=stp_pixels_size(pix);
    if(n){
        if(!stp_store_append_preview(s->store,pix->bgra,n,&r->pixel_offset))goto fail;
        r->pixels=*pix;r->pixels.bgra=NULL;r->pixel_len=n;
        if(pdf&&original&&bytes){if(!stp_store_append(s->store,original,bytes,&r->pdf_offset))goto fail;r->pdf_len=bytes;}
    }
    if(s->job->retain_originals&&bytes&&hash[0]){
        const char *ext=s->stream_ext?s->stream_ext:media_ext(original,original?bytes:0,pdf,s->video_format);
        if(s->video_format){const wchar_t *suffix=wcsrchr(path,L'.');if(suffix){if(!strcmp(s->video_format,"mov")&&!_wcsicmp(suffix,L".mov"))ext="mov";else if(!strcmp(s->video_format,"matroska")&&!_wcsicmp(suffix,L".webm"))ext="webm";}}
        strncpy_s(r->extension,sizeof(r->extension),ext,_TRUNCATE);
        if(r->pdf_len){r->original_offset=r->pdf_offset;r->original_len=r->pdf_len;}
        else if(original){if(!stp_store_append(s->store,original,bytes,&r->original_offset))goto fail;r->original_len=bytes;}
        else if(s->video_cached_len==bytes){r->original_offset=s->video_cached_offset;r->original_len=bytes;}
        else if(s->video_read){if(!retain_video(s,r))goto fail;}
    }
    if(s->preview_source&&s->locator.kind){r->preview_source=s->preview_source;stp_preview_source_retain(r->preview_source);r->locator=s->locator;}
    if(r->pixel_len||r->original_len||r->pdf_len||r->preview_source){r->store=s->store;stp_store_retain(r->store);
    }
    /* Synchronous delivery applies backpressure; no unbounded queue of results. */
    if(s->pending){if(!SendMessageW(s->job->window,STP_WM_RESULT_UPDATE,(WPARAM)s->pending,(LPARAM)r))goto fail;s->pending=NULL;}else if(!SendMessageW(s->job->window,STP_WM_RESULT,0,(LPARAM)r))goto fail;
    s->published=r;return;
fail:stp_result_free(r);s->write_error=1;
}
static void row(Scan *s,const wchar_t *path,double score,const char *status,const wchar_t *ws,const char *hash,unsigned frames,int visible,size_t bytes,int pdf,StpPixels *pix,const BYTE *original){
    s->published=NULL;
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path,-1,NULL,0,NULL,NULL);if(n<=0){s->write_error=1;return;}
    char *u=malloc(n),*escaped=malloc((size_t)n*2+4);char tail[400];
    if(!u||!escaped||!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path,-1,u,n,NULL,NULL)||!stp_csv_field(u,escaped,(size_t)n*2+4)){s->write_error=1;goto end;}
    if(score<0)snprintf(tail,sizeof(tail),",,%s,%s,%u,%s,%.3f\r\n",status,hash,frames,s->model_hash,s->job->threshold);else snprintf(tail,sizeof(tail),",%.6f,%s,%s,%u,%s,%.3f\r\n",score,status,hash,frames,s->model_hash,s->job->threshold);
    size_t used=strlen(tail);if(used>=2){tail[used-2]=0;if(s->video){char t[128];snprintf(t,sizeof(t),",video,%lld,%lld,%d,%s",(long long)s->video->best_ms,(long long)s->video->duration_ms,s->video->estimated_time,s->job->analysis_mode==0?"3000":"");strcat_s(tail,sizeof(tail),t);}else if(s->document){char t[96];snprintf(t,sizeof(t),",%s,,,,",stp_artifact_csv_type(s->document));strcat_s(tail,sizeof(tail),t);}else strcat_s(tail,sizeof(tail),",,,,,");strcat_s(tail,sizeof(tail),s->job->metadata_only?(s->job->analysis_mode==2?",quick_recovery_only":s->job->analysis_mode==1?",quick_fast_ai":s->job->analysis_mode==STP_AI_IMAGES?",quick_images_only_ai":",quick_full_ai"):s->job->analysis_mode==2?",recovery_only":s->job->analysis_mode==1?",fast_ai":s->job->analysis_mode==STP_AI_IMAGES?",images_only_ai":",full_ai");strcat_s(tail,sizeof(tail),(s->document||s->job->analysis_mode==2||(s->job->analysis_mode==STP_AI_IMAGES&&(s->video||pdf)))?",none\r\n":s->backend?",directml\r\n":s->job->use_gpu?",cpu_fallback\r\n":",cpu\r\n");}
    if(s->report_lock)EnterCriticalSection(s->report_lock);
    if(!write_all(s->report,escaped,strlen(escaped))||!write_all(s->report,tail,strlen(tail)))s->write_error=1;
    if(s->report_lock)LeaveCriticalSection(s->report_lock);
    if(visible && !s->write_error)post_row(s,path,score,ws,hash,frames,bytes,pdf,pix,original);
end:free(u);free(escaped);
}
static void issue(Scan *s,const wchar_t *p,const char *reason,const wchar_t *ws){if(s->counting){s->folder_limited=1;return;}++s->done.errors;row(s,p,-1,reason,ws,"",0,1,0,0,NULL,NULL);}
static void scan_map(void *ctx,uint64_t off,uint64_t len,unsigned state){
    Scan *s=ctx;
    if(state==STP_MAP_RAW)InterlockedExchange64(&s->job->raw_position,(LONG64)(off+len));
}
static void bad_report(void *ctx,uint64_t off,unsigned len,DWORD e){Scan *s=ctx;scan_map(ctx,off,len,STP_MAP_ERROR);wchar_t p[200];swprintf_s(p,200,L"Physical sector: offset=%llu length=%u Win32=%lu",(unsigned long long)off,len,(unsigned long)e);++s->done.bad_sectors;++s->done.errors;row(s,p,-1,"unreadable_sector",L"Unreadable sector skipped","",0,0,0,0,NULL,NULL);PostMessageW(s->job->window,STP_WM_BAD_SECTOR,(WPARAM)s->done.bad_sectors,0);}
static int archive_magic(const BYTE *p,size_t n){return (n>=4&&!memcmp(p,"PK\003\004",4))||(n>=4&&!memcmp(p,"PK\005\006",4))||(n>=6&&!memcmp(p,"7z\xbc\xaf\x27\x1c",6))||(n>=7&&!memcmp(p,"Rar!\x1a\x07",6))||(n>=2&&p[0]==0x1f&&p[1]==0x8b)||(n>=262&&!memcmp(p+257,"ustar",5));}
static int image_magic(const BYTE *p,size_t n){return stp_image_format(p,n)!=NULL;}
static void process(Scan *s,const wchar_t *p,const BYTE *data,size_t len,unsigned depth);
typedef struct {const BYTE *data;size_t len;} MemVideo;
static int memory_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){MemVideo *m=ctx;if(at>m->len||n>m->len-at)return 0;memcpy(buf,m->data+(size_t)at,n);return 1;}
static int handle_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){HANDLE h=(HANDLE)ctx;LARGE_INTEGER p;p.QuadPart=(LONGLONG)at;if(at>INT64_MAX||!SetFilePointerEx(h,p,NULL,FILE_BEGIN))return 0;while(n){DWORD got=0,want=n>1048576?1048576:(DWORD)n;if(!ReadFile(h,buf,want,&got,NULL)||!got)return 0;buf+=got;n-=got;}return 1;}
typedef struct {StpReadAt read;void *source;StpStore *store;uint64_t start,written;} VideoCopy;
static int copy_hash_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){VideoCopy *v=ctx;uint64_t off;if(at!=v->written||!v->read(v->source,at,buf,n)||!stp_store_append(v->store,buf,n,&off))return 0;if(!at)v->start=off;else if(off!=v->start+at)return 0;v->written+=n;return 1;}
static int cached_video_read(void *ctx,uint64_t at,unsigned char *buf,size_t n){VideoCopy *v=ctx;return at<=v->written&&n<=v->written-at&&stp_store_read(v->store,v->start+at,buf,n);}
/* The document route never invokes a media decoder or the AI queue. For
   disk metadata, retain the checked locator or use the existing chunked
   hash/copy path when the user explicitly requests retained originals. */
static void scan_document(void *ctx,const wchar_t *path,const char *ext,StpReadAt read,void *source,uint64_t len,const StpFileLocator *loc){
    Scan *s=ctx;int category=stp_artifact_category_w(path);if(stopped(s)||!len||len>SIZE_MAX||!category)return;
    s->document=category;
    if(loc&&s->preview_source&&!s->job->retain_originals){
        s->locator=*loc;s->locator.kind=3;
        ++s->done.scanned;
        row(s,path,-1,"document_metadata_candidate_not_verified",L"File candidate - content not checked","",0,1,(size_t)len,0,NULL,NULL);
        s->locator=(StpFileLocator){0};
    }else if(s->job->retain_originals){
        VideoCopy copy={read,source,s->store,0,0};char hash[65],again[65];
        if(stp_hash_reader(copy_hash_read,&copy,len,&s->job->cancel,hash)&&copy.written==len&&
           stp_hash_reader(read,source,len,&s->job->cancel,again)&&!strcmp(hash,again)){
            s->stream_ext=ext;s->video_cached_offset=copy.start;s->video_cached_len=copy.written;
            if(!stopped(s)){++s->done.scanned;row(s,path,-1,"document_bytes_hashed_not_format_verified",L"File bytes hashed - format not verified",hash,0,1,(size_t)len,0,NULL,NULL);}
            s->stream_ext=NULL;s->video_cached_offset=s->video_cached_len=0;
        }else if(!stopped(s)){++s->done.errors;row(s,path,-1,"document_read_or_change_error",L"File read failed or changed","",0,1,(size_t)len,0,NULL,NULL);}
    }else{
        ++s->done.scanned;
        row(s,path,-1,"document_extension_candidate_not_retained",L"File listed - enable Retain originals to export","",0,1,(size_t)len,0,NULL,NULL);
    }
    s->document=0;
}
static void early_video(Scan *s,const wchar_t *path,uint64_t len,const StpPixels *pix,int64_t ms){
    StpResult *r=calloc(1,sizeof(*r));if(!r)return;r->path=_wcsdup(path);if(!r->path){free(r);return;}
    r->score=-1;r->media=1;r->video=1;r->pending=1;r->bytes=(size_t)len;r->video_best_ms=ms;r->video_duration_ms=-1;
    wcscpy_s(r->status,64,L"Provisional preview - verifying source");size_t n=stp_pixels_size(pix);
    if(n&&stp_store_append_preview(s->store,pix->bgra,n,&r->pixel_offset)){r->pixels=*pix;r->pixels.bgra=NULL;r->pixel_len=n;r->store=s->store;stp_store_retain(r->store);}
    if(SendMessageW(s->job->window,STP_WM_RESULT,0,(LPARAM)r))s->pending=r;else stp_result_free(r);
}
static void scan_video(void *ctx,const wchar_t *p,StpReadAt read_at,void *source,uint64_t len,const char *format){
    Scan *s=ctx;pipeline_pump(s,1);if(stopped(s)||len>SIZE_MAX)return;char hash[65];s->pending=NULL;
    StpPixels first={0};int64_t first_ms=-1;StpVideoInfo first_info={-1,-1,0,0};double first_score=0;
    int recovery=!stp_ai_should_score(s->job->analysis_mode,0,0,1);
    StpAI video_ai=s->ai;if(recovery)video_ai.analysis_mode=STP_AI_OFF;
    int first_ok=0;
    if(recovery){first_ok=stp_video_score(&video_ai,read_at,source,len,format,&first_score,&first,&first_info,&s->job->cancel);first_ms=first_info.best_ms;}
    else stp_video_frame_at_ex(read_at,source,len,format,0,&first,&first_ms,s->job->hardware_video);
    if(!stopped(s))early_video(s,p,len,&first,first_ms);
    if(stopped(s)){stp_pixels_free(&first);s->pending=NULL;return;}
    VideoCopy copy={read_at,source,s->store,0,0};int retain=s->job->retain_originals;
    if(!stp_hash_reader(retain?copy_hash_read:read_at,retain?(void*)&copy:source,len,&s->job->cancel,hash)){if(!stopped(s)){StpVideoInfo incomplete={first_ms,-1,0,1};s->video=&incomplete;++s->done.errors;row(s,p,-1,"video_hash_read_error",L"Incomplete - read failed","",0,1,(size_t)len,0,&first,NULL);s->video=NULL;}stp_pixels_free(&first);s->pending=NULL;return;}
    StpVideoInfo info;StpPixels pix={0};double score=0;
    int r;
    if(recovery){r=first_ok;info=first_info;pix=first;memset(&first,0,sizeof(first));}
    else r=stp_video_score(&s->ai,retain?cached_video_read:read_at,retain?(void*)&copy:source,len,format,&score,&pix,&info,&s->job->cancel);
    stp_pixels_free(&first);
    /* Do not publish evidence when cancelled before the second source check. */
    if(stopped(s)){stp_pixels_free(&pix);s->pending=NULL;return;}
    char again[65];if(!stp_hash_reader(read_at,source,len,&s->job->cancel,again)||strcmp(hash,again)){s->pending=NULL;if(!stopped(s))issue(s,p,"video_source_changed",L"Video source changed/read error");stp_pixels_free(&pix);return;}
    if(stopped(s)){stp_pixels_free(&pix);s->pending=NULL;return;}
    s->backend=s->ai.gpu_active;s->video=&info;s->video_read=read_at;s->video_source=source;s->video_format=format;s->video_cached_offset=copy.start;s->video_cached_len=copy.written;
    if(r<=0){if(!stopped(s)){++s->done.errors;row(s,p,-1,r<0?"video_inference_error":"video_decode_error",r<0?L"Video AI error":L"Video decode error",hash,info.samples,1,(size_t)len,0,NULL,NULL);}}
    else if(recovery){++s->done.scanned;row(s,p,-1,"recovered_unclassified",s->job->analysis_mode==STP_AI_IMAGES?L"Video - AI not requested":L"Recovery only - not classified",hash,0,1,(size_t)len,0,&pix,NULL);}
    else {++s->done.scanned;int flag=score>=s->job->threshold;if(flag)++s->done.flagged;if(r==2)++s->done.errors;
        row(s,p,score,r==2?(flag?"video_flagged_partial":"video_below_threshold_partial"):(flag?"video_flagged_sampled":"video_below_threshold_sampled"),s->job->analysis_mode==1?L"Video keyframes (partial)":r==2?L"Video partial sampling":(flag?L"Video AI flagged":L"Video below threshold"),hash,info.samples,1,(size_t)len,0,&pix,NULL);}
    s->pending=NULL;s->video=NULL;s->video_read=NULL;s->video_source=NULL;s->video_format=NULL;s->video_cached_len=0;s->video_cached_offset=0;stp_pixels_free(&pix);PostMessageW(s->job->window,STP_WM_PROGRESS,(WPARAM)s->done.scanned,(LPARAM)s->done.flagged);
}
/* Large media are hashed and optionally retained in bounded chunks. The
   decoder's memory limit is no longer a limit on listing/exporting these files. */
static void scan_large(void *ctx,const wchar_t *path,StpReadAt read,void *source,uint64_t len,const BYTE *head,size_t hn){
    Scan *s=ctx;pipeline_pump(s,1);if(stopped(s)||len>SIZE_MAX)return;
    const char *vf=stp_video_format(head,hn);if(vf){scan_video(s,path,read,source,len,vf);return;}
    if(len<=STP_MAX_BYTES){BYTE *b=malloc((size_t)len);if(!b){issue(s,path,"allocation_error",L"Allocation error");return;}size_t at=0;while(at<len&&!stopped(s)){size_t n=len-at>1048576?1048576:(size_t)(len-at);if(!read(source,at,b+at,n))break;at+=n;}if(at==len&&!stopped(s))process(s,path,b,at,0);else if(!stopped(s)){++s->done.errors;row(s,path,-1,"carved_read_error",L"Incomplete - read failed","",0,1,(size_t)len,stp_pdf_magic(head,hn),NULL,NULL);}free(b);return;}
    int pdf=stp_pdf_magic(head,hn);const char *ext=pdf?"pdf":stp_image_format(head,hn);
    if(!ext){issue(s,path,"large_archive_not_expanded",L"Large archive not expanded");return;}
    VideoCopy copy={read,source,s->store,0,0};char hash[65],again[65];int retain=s->job->retain_originals;
    if(!stp_hash_reader(retain?copy_hash_read:read,retain?(void*)&copy:source,len,&s->job->cancel,hash)||
       !stp_hash_reader(read,source,len,&s->job->cancel,again)||strcmp(hash,again)){
        if(!stopped(s)){++s->done.errors;row(s,path,-1,"large_media_read_or_change",L"Large media read/verification failed","",0,1,(size_t)len,pdf,NULL,NULL);}return;
    }
    if(stopped(s))return;s->stream_ext=ext;s->video_cached_offset=copy.start;s->video_cached_len=copy.written;
    ++s->done.scanned;row(s,path,-1,"large_media_verified_no_preview",L"Verified - preview size limit",hash,0,1,(size_t)len,pdf,NULL,NULL);
    s->stream_ext=NULL;s->video_cached_offset=s->video_cached_len=0;
    PostMessageW(s->job->window,STP_WM_PROGRESS,(WPARAM)s->done.scanned,(LPARAM)s->done.flagged);
}
static void scan_archive(Scan *s,const wchar_t *p,const BYTE *data,size_t len,unsigned depth){
    if(depth>=DEPTH_LIMIT){issue(s,p,"archive_depth_limit",L"Archive depth limit");return;}
    struct archive *a=archive_read_new();if(!a){issue(s,p,"archive_init_error",L"Archive init error");return;}
    archive_read_support_filter_none(a);archive_read_support_filter_gzip(a);
    archive_read_support_format_zip(a);archive_read_support_format_7zip(a);archive_read_support_format_rar(a);archive_read_support_format_rar5(a);archive_read_support_format_tar(a);
    if(archive_read_open_memory(a,data,len)!=ARCHIVE_OK){issue(s,p,"archive_open_error",L"Archive unreadable");goto end;}
    struct archive_entry *e;int rc=ARCHIVE_EOF;
    while(!stopped(s)&&(rc=archive_read_next_header(a,&e))==ARCHIVE_OK){
        if(++s->entries>ENTRY_LIMIT){issue(s,p,"archive_entry_limit",L"Archive entry limit");break;}
        if(archive_entry_filetype(e)!=AE_IFREG||archive_entry_hardlink(e)||archive_entry_symlink(e))continue;
        wchar_t *ep=entry_path(p,archive_entry_pathname_utf8(e));if(!ep){issue(s,p,"archive_name_error",L"Archive name error");continue;}
        if(archive_entry_is_encrypted(e)>0){issue(s,ep,"encrypted",L"Encrypted");free(ep);continue;}
        la_int64_t sz=archive_entry_size(e);
        if(sz<0||sz>STP_MAX_BYTES||!stp_archive_budget(s->budget,(size_t)sz,ARCHIVE_LIMIT)){issue(s,ep,"archive_byte_limit",L"Archive byte limit");free(ep);break;}
        BYTE *buf=malloc((size_t)sz+1);size_t pos=0;int good=buf!=NULL;
        while(good&&!stopped(s)&&pos<(size_t)sz){la_ssize_t got=archive_read_data(a,buf+pos,(size_t)sz-pos);if(got<=0){good=0;break;}pos+=(size_t)got;s->budget+=(size_t)got;}
        BYTE extra; if(good&&!stopped(s)&&archive_read_data(a,&extra,1)!=0)good=0;
        if(!stopped(s)){if(good&&pos==(size_t)sz)process(s,ep,buf,pos,depth+1);else issue(s,ep,"archive_read_error",L"Archive read error");}
        free(buf);free(ep);
    }
    if(!stopped(s)&&rc!=ARCHIVE_OK&&rc!=ARCHIVE_EOF)issue(s,p,"archive_header_error",L"Archive header error");
end:archive_read_free(a);
}
static void image_result(Scan *s,const wchar_t *p,const BYTE *data,size_t len,int pdf,const char *hash,int r,double score,unsigned frames,StpPixels *pix){
    ++s->done.scanned;
    if(r<=0){++s->done.errors;row(s,p,-1,r<0?"inference_error":"decode_error",r<0?L"AI error":L"Decode error",hash,frames,1,len,pdf,pix,data);}
    else if(!stp_ai_should_score(s->job->analysis_mode,!pdf,pdf,0)){row(s,p,-1,"recovered_unclassified",s->job->analysis_mode==STP_AI_IMAGES?L"PDF - AI not requested":L"Recovery only - not classified",hash,0,1,len,pdf,pix,data);}
    else {int flag=score>=s->job->threshold;if(flag)++s->done.flagged;if(r==2)++s->done.errors;row(s,p,score,r==2?(flag?"flagged_partial":"below_threshold_partial"):(flag?"flagged":"below_threshold"),r==2?L"Partial frames":(flag?L"AI flagged":L"Below threshold"),hash,frames,1,len,pdf,pix,data);}
    if((s->done.scanned%10)==0)PostMessageW(s->job->window,STP_WM_PROGRESS,(WPARAM)s->done.scanned,(LPARAM)s->done.flagged);
}
static void process(Scan *s,const wchar_t *p,const BYTE *data,size_t len,unsigned depth){
    if(stopped(s))return;
    if(archive_magic(data,len)){if(s->job->ultra)scan_archive(s,p,data,len,depth);else ++s->done.skipped;return;}
    const char *format=stp_video_format(data,len<512?len:512);if(format){MemVideo mv={data,len};scan_video(s,p,memory_read,&mv,len,format);return;}
    int pdf=stp_pdf_magic(data,len);
    if(!pdf&&!image_magic(data,len)){++s->done.skipped;return;}
    if(!pdf&&s->pipeline&&pipeline_submit(s,p,data,len))return;
    pipeline_pump(s,1);if(stopped(s))return;
    char hash[65];if(!stp_sha256(data,len,hash)){issue(s,p,"sha256_error",L"SHA-256 error");return;}
    double score=0;unsigned frames=0;StpPixels pix={0};StpAI pdf_ai=s->ai;if(pdf&&!stp_ai_should_score(s->job->analysis_mode,0,1,0))pdf_ai.analysis_mode=STP_AI_OFF;int r=pdf?stp_pdf_score(&pdf_ai,data,len,&score,&frames,&pix,&s->job->cancel):stp_ai_image(&s->ai,data,len,&score,&frames,&pix);
    s->backend=s->ai.gpu_active;image_result(s,p,data,len,pdf,hash,r,score,frames,&pix);stp_pixels_free(&pix);
}

/* Bounded three-stage pipeline. Only the scanner reads the original device,
   writes the report/cache and owns published results. Workers never access TSK. */
#define PIPE_SLOTS 8u
#define PIPE_BYTES (128u*1024u*1024u)
typedef struct {wchar_t *path; BYTE *data; size_t len; HANDLE done[3]; char hash[65]; int hash_ok, result, backend; double score; unsigned frames; StpPixels thumb,best; StpResult *pending;} ImageTask;
typedef struct {ImagePipeline *p; unsigned stage;} PipeWorker;
struct ImagePipeline {Scan *s; ImageTask slots[PIPE_SLOTS]; HANDLE sem[3],threads[3],quit; PipeWorker args[3]; unsigned head,count; size_t bytes;};
static DWORD WINAPI pipe_worker(void *arg){
    PipeWorker *w=arg;ImagePipeline *p=w->p;Scan *s=p->s;unsigned stage=w->stage,index=0;
    HRESULT co=stage?CoInitializeEx(NULL,COINIT_MULTITHREADED):S_OK;StpAI preview_ai={0};int decoder=0;
    if(stage&&SUCCEEDED(co))decoder=stp_ai_open(&preview_ai,NULL,2,0,1);
    HANDLE waits[]={p->quit,p->sem[stage]};
    while(WaitForMultipleObjects(2,waits,FALSE,INFINITE)==WAIT_OBJECT_0+1){
        ImageTask *t=&p->slots[index];index=(index+1)%PIPE_SLOTS;
        if(!InterlockedCompareExchange(&s->job->cancel,0,0)){
            if(stage==0)t->hash_ok=stp_sha256(t->data,t->len,t->hash);
            else if(stage==1&&decoder&&(s->job->prioritize_previews||s->job->analysis_mode==2)){
                double score;unsigned frames;stp_ai_image(&preview_ai,t->data,t->len,&score,&frames,&t->thumb);
            }else if(stage==2&&s->job->analysis_mode!=2){
                /* One inference worker, including DirectML. The coordinator drains
                   the queue before using the model for PDFs or videos. WIC is per apartment. */
                if(decoder){IWICImagingFactory *old=s->ai.wic;s->ai.wic=preview_ai.wic;
                    t->result=stp_ai_image(&s->ai,t->data,t->len,&t->score,&t->frames,&t->best);s->ai.wic=old;t->backend=s->ai.gpu_active;
                }else t->result=-1;
            }
        }
        SetEvent(t->done[stage]);
    }
    if(stage){stp_ai_close(&preview_ai);if(SUCCEEDED(co))CoUninitialize();}return 0;
}
static void pipeline_close_handles(ImagePipeline *p){
    if(p->quit)SetEvent(p->quit);
    for(unsigned i=0;i<3;i++){if(p->threads[i]){WaitForSingleObject(p->threads[i],INFINITE);CloseHandle(p->threads[i]);}if(p->sem[i])CloseHandle(p->sem[i]);}
    for(unsigned i=0;i<PIPE_SLOTS;i++)for(unsigned j=0;j<3;j++)if(p->slots[i].done[j])CloseHandle(p->slots[i].done[j]);
    if(p->quit)CloseHandle(p->quit);free(p);
}
static int pipeline_open(Scan *s){
    ImagePipeline *p=calloc(1,sizeof(*p));if(!p)return 0;p->s=s;p->quit=CreateEventW(NULL,TRUE,FALSE,NULL);if(!p->quit)goto fail;
    for(unsigned i=0;i<PIPE_SLOTS;i++)for(unsigned j=0;j<3;j++)if(!(p->slots[i].done[j]=CreateEventW(NULL,TRUE,FALSE,NULL)))goto fail;
    for(unsigned i=0;i<3;i++){p->sem[i]=CreateSemaphoreW(NULL,0,PIPE_SLOTS,NULL);if(!p->sem[i])goto fail;p->args[i]=(PipeWorker){p,i};p->threads[i]=CreateThread(NULL,0,pipe_worker,&p->args[i],0,NULL);if(!p->threads[i])goto fail;}
    s->pipeline=p;return 1;
fail:pipeline_close_handles(p);return 0;
}
static void provisional_image(Scan *s,ImageTask *t){
    if(t->pending||!t->thumb.bgra||stopped(s))return;
    StpResult *r=calloc(1,sizeof(*r));if(!r)return;r->path=_wcsdup(t->path);if(!r->path){free(r);return;}
    r->score=-1;r->media=1;r->pending=1;r->bytes=t->len;wcscpy_s(r->status,64,L"Provisional preview - verification pending");
    size_t n=stp_pixels_size(&t->thumb);if(!n||!stp_store_append_preview(s->store,t->thumb.bgra,n,&r->pixel_offset)){stp_result_free(r);return;}
    r->pixels=t->thumb;r->pixels.bgra=NULL;r->pixel_len=n;r->store=s->store;stp_store_retain(r->store);
    if(SendMessageW(s->job->window,STP_WM_RESULT,0,(LPARAM)r))t->pending=r;else stp_result_free(r);
}
static void pipeline_pump(Scan *s,int wait){
    ImagePipeline *p=s->pipeline;if(!p)return;
    do {
        /* Publish ready thumbnails even when an earlier AI inference is slow. */
        if(s->job->prioritize_previews&&!stopped(s))for(unsigned i=0;i<p->count;i++){
            ImageTask *t=&p->slots[(p->head+i)%PIPE_SLOTS];if(WaitForSingleObject(t->done[1],0)==WAIT_OBJECT_0)provisional_image(s,t);
        }
        if(!p->count)return;ImageTask *t=&p->slots[p->head];
        DWORD state=WaitForMultipleObjects(3,t->done,TRUE,wait?25:0);
        if(state!=WAIT_OBJECT_0){if(!wait)return;continue;}
        if(!stopped(s)){
            if(!t->hash_ok)issue(s,t->path,"sha256_error",L"SHA-256 error");
            else {s->pending=t->pending;s->backend=t->backend;StpPixels *pix=t->best.bgra?&t->best:&t->thumb;
                int r=s->job->analysis_mode==2?(t->thumb.bgra?1:0):t->result;
                image_result(s,t->path,t->data,t->len,0,t->hash,r,t->score,t->frames,pix);s->pending=NULL;}
        }
        p->bytes-=t->len;free(t->path);free(t->data);stp_pixels_free(&t->thumb);stp_pixels_free(&t->best);
        HANDLE ev[3];memcpy(ev,t->done,sizeof(ev));memset(t,0,sizeof(*t));memcpy(t->done,ev,sizeof(ev));
        p->head=(p->head+1)%PIPE_SLOTS;--p->count;
        if(wait==2)return; /* make room, do not drain all outstanding jobs */
    }while(p->count);
}
static int pipeline_submit(Scan *s,const wchar_t *path,const BYTE *data,size_t len){
    ImagePipeline *p=s->pipeline;if(!p||len>PIPE_BYTES)return 0;pipeline_pump(s,0);
    while(p->count&&(p->count==PIPE_SLOTS||len>PIPE_BYTES-p->bytes)&&!stopped(s))pipeline_pump(s,2);
    if(stopped(s))return 1;
    ImageTask *t=&p->slots[(p->head+p->count)%PIPE_SLOTS];t->path=_wcsdup(path);t->data=malloc(len);
    if(!t->path||!t->data){free(t->path);free(t->data);t->path=NULL;t->data=NULL;return 0;}
    memcpy(t->data,data,len);t->len=len;for(unsigned i=0;i<3;i++)ResetEvent(t->done[i]);
    ++p->count;p->bytes+=len;for(unsigned i=0;i<3;i++)ReleaseSemaphore(p->sem[i],1,NULL);return 1;
}
static void pipeline_finish(Scan *s){if(s->pipeline){pipeline_pump(s,1);pipeline_close_handles(s->pipeline);s->pipeline=NULL;}}
/* Resolve the actual opened object before reading content or enumerating children.
   A mounted volume, junction, substituted path or changed drive must not widen scope. */
static int folder_handle_in_scope(Scan *s,HANDLE h){
    if(!s->folder_root||!s->folder_destination||!s->folder_resolved)return 0;
    DWORD n=GetFinalPathNameByHandleW(h,s->folder_resolved,STP_PATH,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
    return n&&n<STP_PATH&&stp_folder_contains(s->folder_root,s->folder_resolved)&&
        !stp_folder_contains(s->folder_destination,s->folder_resolved);
}
static void folder_issue(Scan *s,const wchar_t *p,const char *code,const wchar_t *message);
static void scan_file(Scan *s,const wchar_t *p){
    if(s->job->extension_only||s->job->allocated_only){const wchar_t *ext=wcsrchr(p,L'.');char name[32]={0};if(ext)WideCharToMultiByte(CP_UTF8,0,ext,-1,name,sizeof(name),NULL,NULL);if(!stp_artifact_category_w(p)&&(s->job->extension_only?!stp_media_name(name):!stp_metadata_probe_name(name,0,1,0))){++s->done.skipped;return;}}

    HANDLE h=CreateFileW(p,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if(h==INVALID_HANDLE_VALUE){folder_issue(s,p,"open_error",L"Open error");return;}
    if(!folder_handle_in_scope(s,h)){folder_issue(s,p,"folder_file_outside_source",L"File outside verified source or unresolved");CloseHandle(h);return;}
    BY_HANDLE_FILE_INFORMATION i;LARGE_INTEGER len;BYTE head[512];DWORD n=0;BYTE *data=NULL;
    if(!GetFileInformationByHandle(h,&i)||i.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)||!GetFileSizeEx(h,&len)||len.QuadPart<0||!ReadFile(h,head,sizeof(head),&n,NULL)){folder_issue(s,p,"read_error",L"Read error");goto end;}
    const wchar_t *suffix=wcsrchr(p,L'.');char doc_ext[16]={0};int artifact=stp_artifact_category_w(p)&&len.QuadPart>0;
    if(suffix&&!WideCharToMultiByte(CP_UTF8,0,suffix+1,-1,doc_ext,sizeof(doc_ext),NULL,NULL))doc_ext[0]=0;
    if(artifact){
        scan_document(s,p,doc_ext,handle_read,h,(uint64_t)len.QuadPart,NULL);
        if(stopped(s)||stp_document_extension(doc_ext))goto end;
        /* Restore the sequential read position after the optional hash/copy. */
        LARGE_INTEGER resume;resume.QuadPart=n;
        if(!SetFilePointerEx(h,resume,NULL,FILE_BEGIN)){folder_issue(s,p,"read_error",L"Read error");goto end;}
        /* Preserve signature detection for actual media with artifact names. */
    }
    const char *format=stp_video_format(head,n);if(format){scan_video(s,p,handle_read,h,(uint64_t)len.QuadPart,format);goto end;}
    int isarch=archive_magic(head,n);
    if(!stp_pdf_magic(head,n)&&!image_magic(head,n)&&!(s->job->ultra&&isarch)){if(!artifact)++s->done.skipped;goto end;}
    if(len.QuadPart>STP_MAX_BYTES){scan_large(s,p,handle_read,h,(uint64_t)len.QuadPart,head,n);goto end;}
    size_t size=(size_t)len.QuadPart,pos=n;data=malloc(size+1);if(!data||pos>size){folder_issue(s,p,"allocation_error",L"Allocation error");goto end;}memcpy(data,head,pos);
    while(pos<size&&!stopped(s)){DWORD got=0, want=(DWORD)(size-pos);if(want>1048576)want=1048576;if(!ReadFile(h,data+pos,want,&got,NULL)||!got){folder_issue(s,p,"read_error",L"Read error");goto end;}pos+=got;}
    if(!stopped(s)){s->budget=0;s->entries=0;process(s,p,data,size,0);}
end:free(data);CloseHandle(h);
}
static void folder_issue(Scan *s,const wchar_t *p,const char *code,const wchar_t *message){
    s->folder_limited=1;++s->done.errors;row(s,p,-1,code,message,"",0,0,0,0,NULL,NULL);
}
static void folder_progress(Scan *s,int force){
    ULONGLONG now=GetTickCount64();if(!force&&now-s->last_percent_tick<200)return;
    s->last_percent_tick=now;
    PostMessageW(s->job->window,STP_WM_FOLDER_PROGRESS,(WPARAM)(s->counting?s->planned:s->completed),(LPARAM)(s->counting?0:s->planned));
}
static void scan_dir(Scan *s,const wchar_t *p,unsigned depth){
    pipeline_pump(s,0);if(stopped(s))return;if(depth>DIR_LIMIT){folder_issue(s,p,"directory_depth_limit",L"Directory depth limit");return;}
    HANDLE dh=CreateFileW(p,FILE_LIST_DIRECTORY|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);BY_HANDLE_FILE_INFORMATION info;
    if(dh==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(dh,&info)||!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT){if(dh!=INVALID_HANDLE_VALUE)CloseHandle(dh);folder_issue(s,p,"directory_open_error",L"Directory inaccessible");return;}
    if(!folder_handle_in_scope(s,dh)){folder_issue(s,p,"folder_directory_outside_source",L"Directory outside verified source or unresolved");CloseHandle(dh);return;}
    wchar_t *pattern=join(p,L"*");WIN32_FIND_DATAW fd;
    if(!pattern){folder_issue(s,p,"path_limit",L"Search pattern allocation/path limit");CloseHandle(dh);return;}
    HANDLE f=FindFirstFileExW(pattern,FindExInfoBasic,&fd,FindExSearchNameMatch,NULL,0);
    DWORD err=f==INVALID_HANDLE_VALUE?GetLastError():ERROR_SUCCESS;free(pattern);
    if(f==INVALID_HANDLE_VALUE){if(err!=ERROR_FILE_NOT_FOUND)folder_issue(s,p,"enumeration_error",L"Enumeration error");CloseHandle(dh);return;}
    do{if(stopped(s))break;if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue;if(fd.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT){if(!s->counting)++s->done.skipped;continue;}
       wchar_t *child=join(p,fd.cFileName);if(!child){folder_issue(s,p,"path_limit",L"Path limit");continue;}
       if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)scan_dir(s,child,depth+1);else if(s->counting){if(s->planned<UINT64_MAX)s->planned++;folder_progress(s,0);}else {pipeline_pump(s,0);scan_file(s,child);if(s->completed<UINT64_MAX)s->completed++;folder_progress(s,0);}free(child);
    }while(FindNextFileW(f,&fd));
    if(!stopped(s)&&GetLastError()!=ERROR_NO_MORE_FILES)folder_issue(s,p,"enumeration_error",L"Enumeration error");FindClose(f);CloseHandle(dh);
}
static int deep_stop(void *p){Scan *s=p;ULONGLONG now=GetTickCount64();if(now-s->last_deep_pump>=20){s->last_deep_pump=now;pipeline_pump(s,0);}return stopped(s);}
static int deep_accept(void *p,const BYTE *b,size_t n){Scan *s=p;return stp_pdf_magic(b,n)||image_magic(b,n)||stp_video_format(b,n)||(s->job->ultra&&archive_magic(b,n));}
/* Quick discovery and AI are orthogonal. Scores here describe sampled content,
   never a verified or retained original. Read still images in bounded chunks. */
static int quick_score(Scan *s,StpReadAt read,void *ctx,uint64_t size,int image,int pdf,int video,StpVideoInfo *vi,StpPixels *pix,double *score,unsigned *frames){
    if(!size||stopped(s))return 0;
    if(video){BYTE head[512];size_t n=size<sizeof(head)?(size_t)size:sizeof(head);
        if(!read(ctx,0,head,n))return 0;
        const char *format=stp_video_format(head,n);if(!format)return 0;
        int rc=stp_video_score(&s->ai,read,ctx,size,format,score,pix,vi,&s->job->cancel);
        *frames=vi->samples;return rc;
    }
    if((!image&&!pdf)||size>STP_MAX_BYTES)return 0;
    BYTE *data=malloc((size_t)size);if(!data)return 0;
    size_t at=0;while(at<size&&!stopped(s)){size_t n=size-at>1048576?1048576:(size_t)(size-at);if(!read(ctx,at,data+at,n))break;at+=n;}
    int rc=0;if(at==size&&!stopped(s))rc=pdf?stp_pdf_score(&s->ai,data,at,score,frames,pix,&s->job->cancel):stp_ai_image(&s->ai,data,at,score,frames,pix);
    free(data);return rc;
}

#ifdef STP_HAVE_TSK
typedef struct AsyncItem { struct AsyncItem *next; StpResult *result; StpFileLocator loc; uint64_t size; } AsyncItem;
struct AsyncAI { Scan local; HANDLE thread,event; CRITICAL_SECTION lock,report_lock; AsyncItem *head,*tail; int closed; };
static int async_read(void *ctx,uint64_t off,BYTE *buf,size_t n){return stp_playback_reader_read(ctx,off,buf,n);}
static DWORD WINAPI async_ai_thread(void *arg){
    AsyncAI *a=arg;Scan *s=&a->local;HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    int ready=SUCCEEDED(hr)&&stp_ai_open(&s->ai,s->job->model,s->job->analysis_mode,s->job->use_gpu,s->job->cpu_threads);
    s->ai.hardware_video=s->job->hardware_video;s->backend=s->ai.gpu_active;
    for(;;){
        WaitForSingleObject(a->event,INFINITE);
        EnterCriticalSection(&a->lock);AsyncItem *item=a->head;int closed=a->closed;
        if(item){a->head=item->next;if(!a->head)a->tail=NULL;}
        else ResetEvent(a->event);
        LeaveCriticalSection(&a->lock);
        if(!item){if(closed)break;continue;}
        if(!stopped(s)){
            StpAsyncScore score={-1,0,0};StpPixels pix={0};StpVideoInfo vi={-1,-1,0,1};
            StpPlaybackReader *r=ready?stp_playback_reader_open(s->preview_source,item->loc,item->size,&s->job->cancel):NULL;
            if(r){score.rc=quick_score(s,async_read,r,item->size,item->loc.kind==1,0,item->loc.kind==2,&vi,&pix,&score.score,&score.frames);stp_playback_reader_close(r);}else if(!ready)score.rc=-1;
            stp_pixels_free(&pix);
            if(!stopped(s)){
                int valid=stp_quick_score_valid(score.rc,score.frames,score.score);
                if(valid){++s->done.quick_scored;InterlockedIncrement64(&s->job->quick_scored);if(score.score>=s->job->threshold){++s->done.flagged;InterlockedIncrement64(&s->job->quick_flagged);}}
                else{score.score=-1;score.frames=0;++s->done.quick_unclassified;if(score.rc<0)++s->done.errors;}
                const char *code=valid?(score.score>=s->job->threshold?"async_ai_flagged":"async_ai_below_threshold"):(score.rc<0?"async_ai_error":"async_ai_unclassified");
                if(valid&&score.rc==2)code=score.score>=s->job->threshold?"async_ai_flagged_partial":"async_ai_below_threshold_partial";
                if(item->loc.kind==2)s->video=&vi;
                row(s,item->result->path,score.score,code,L"","",score.frames,0,0,0,NULL,NULL);s->video=NULL;
                SendMessageW(s->job->window,STP_WM_AI_RESULT,(WPARAM)item->result,(LPARAM)&score);
            }
        }
        InterlockedIncrement64(&s->job->ai_finished);free(item);
    }
    stp_ai_close(&s->ai);if(SUCCEEDED(hr))CoUninitialize();return 0;
}
static int async_open(Scan *s){
    AsyncAI *a=calloc(1,sizeof(*a));if(!a)return 0;
    InitializeCriticalSection(&a->lock);InitializeCriticalSection(&a->report_lock);
    a->event=CreateEventW(NULL,TRUE,FALSE,NULL);a->local.job=s->job;a->local.report=s->report;a->local.preview_source=s->preview_source;a->local.report_lock=&a->report_lock;memcpy(a->local.model_hash,s->model_hash,sizeof(s->model_hash));
    if(a->event)a->thread=CreateThread(NULL,0,async_ai_thread,a,0,NULL);
    if(!a->thread){if(a->event)CloseHandle(a->event);DeleteCriticalSection(&a->lock);DeleteCriticalSection(&a->report_lock);free(a);return 0;}
    SetThreadPriority(a->thread,THREAD_PRIORITY_BELOW_NORMAL);s->async=a;s->report_lock=&a->report_lock;return 1;
}
static void async_submit(Scan *s,StpFileLocator loc,uint64_t size){
    if(!s->async||!s->published||s->write_error||stopped(s)||!stp_ai_should_score(s->job->analysis_mode,loc.kind==1,0,loc.kind==2))return;
    AsyncItem *i=calloc(1,sizeof(*i));if(!i){s->write_error=1;return;}
    i->result=s->published;i->loc=loc;i->size=size;AsyncAI *a=s->async;
    EnterCriticalSection(&a->lock);if(a->tail)a->tail->next=i;else a->head=i;a->tail=i;InterlockedIncrement64(&s->job->ai_queued);SetEvent(a->event);LeaveCriticalSection(&a->lock);
}
static void async_finish(Scan *s){
    AsyncAI *a=s->async;if(!a)return;EnterCriticalSection(&a->lock);a->closed=1;SetEvent(a->event);LeaveCriticalSection(&a->lock);
    WaitForSingleObject(a->thread,INFINITE);CloseHandle(a->thread);CloseHandle(a->event);
    s->done.quick_scored+=a->local.done.quick_scored;s->done.quick_unclassified+=a->local.done.quick_unclassified;s->done.flagged+=a->local.done.flagged;s->done.errors+=a->local.done.errors;
    if(a->local.write_error)s->write_error=1;s->report_lock=NULL;s->async=NULL;DeleteCriticalSection(&a->lock);DeleteCriticalSection(&a->report_lock);free(a);
}
#else
static int async_open(Scan *s){(void)s;return 0;}
static void async_submit(Scan *s,StpFileLocator loc,uint64_t size){(void)s;(void)loc;(void)size;}
static void async_finish(Scan *s){(void)s;}
#endif

static void deferred_discover(void *p,const wchar_t *name,const char *ext,uint64_t size,const StpFileLocator *loc){
    Scan *s=p;int kind=stp_deferred_media_kind(ext);if(stopped(s)||!kind||!size||size>SIZE_MAX)return;
    s->locator=*loc;s->locator.kind=kind;
    StpVideoInfo vi={-1,-1,0,1};if(kind==2)s->video=&vi;
    ++s->done.scanned;
    row(s,name,-1,loc->raw?"raw_signature_candidate_not_verified":"metadata_extension_candidate_not_verified",s->async&&stp_ai_should_score(s->job->analysis_mode,kind==1,0,kind==2)?L"AI pending - candidate not verified":loc->raw?L"Raw signature candidate - not verified":L"Metadata candidate - not verified","",0,1,(size_t)size,0,NULL,NULL);
    StpFileLocator task=*loc;task.kind=kind;async_submit(s,task,size);
    s->video=NULL;s->locator=(StpFileLocator){0};
}
static void deep_inspect(void *p,const wchar_t *name,const char *ext,StpReadAt read,void *ctx,uint64_t size,const StpFileLocator *loc){
    Scan *s=p;if(stopped(s))return;
    const char *code="extension_candidate_not_verified";const wchar_t *status=L"Extension candidate - content not checked";
    const char *fmt=NULL;BYTE head[512];size_t n=size<sizeof(head)?(size_t)size:sizeof(head);StpPixels pix={0};
    int named=0;char synthetic[32];snprintf(synthetic,sizeof(synthetic),"x.%s",ext);named=stp_named_candidate(synthetic);
    if(!s->job->catalog_only){
        if(n&&!read(ctx,0,head,n)){++s->done.errors;if(!named&&!s->job->corruption_only)return;code="header_read_error";status=L"Header unreadable";}
        else {
            fmt=stp_quick_format(head,n);
            /* TGA has no reliable magic; avoid claiming renamed TGA from an unrelated header. */
            if(fmt&&!strcmp(fmt,"tga")&&!stp_ext_equal(ext,"tga"))fmt=NULL;
            if(!named&&!fmt)return;
            int mismatch=fmt&&!stp_quick_matches(ext,fmt);
            if(!fmt){code="header_unrecognized";status=L"Header unrecognized - review required";}
            else if(mismatch){code="extension_signature_mismatch";status=L"Extension / signature mismatch";}
            else {code="header_matches_not_verified";status=L"Header matches - content not verified";}
            if(s->job->corruption_only){
                StpCheck check=stp_check_structure(fmt&&mismatch?fmt:ext,size,read,ctx);
                if(check==STP_CHECK_READ_ERROR){++s->done.errors;code="structure_read_error";status=L"Structure unreadable";}
                else if(check==STP_CHECK_SUSPECT){code=mismatch?"mismatch_and_suspect_structure":"structure_suspect";status=mismatch?L"Extension mismatch + suspect structure":L"Suspect structure - review required";}
                else if(!mismatch){if(check==STP_CHECK_PLAUSIBLE)return; if(fmt)return;}
            }
        }
    }
    if(fmt&&(!strcmp(fmt,"zip")||!strcmp(fmt,"rar")||!strcmp(fmt,"7z")||!strcmp(fmt,"gz")||!strcmp(fmt,"tar")))return;
    int pdf=fmt?!strcmp(fmt,"pdf"):stp_ext_equal(ext,"pdf");
    int video=fmt?stp_video_format(head,n)!=NULL:stp_video_extension(ext);
    int image=fmt?stp_image_format(head,n)!=NULL:stp_image_extension(ext);
    if(loc&&size&&(video||image)){s->locator=*loc;s->locator.kind=video?2:1;}
    StpVideoInfo vi={-1,-1,0,1};if(video)s->video=&vi;
    double score=-1;unsigned frames=0;char scored_code[160];wchar_t scored_status[64];
    int score_requested=stp_ai_should_score(s->job->analysis_mode,image,pdf,video);
    if(score_requested&&!(s->async&&(image||video)&&loc)){
        InterlockedExchange(&s->job->metadata_work,6);
        int rc=quick_score(s,read,ctx,size,image,pdf,video,&vi,&pix,&score,&frames);
        InterlockedExchange(&s->job->metadata_work,0);
        if(!stopped(s)){
            if(stp_quick_score_valid(rc,frames,score)){
                int flag=score>=s->job->threshold;++s->done.quick_scored;InterlockedIncrement64(&s->job->quick_scored);if(flag){++s->done.flagged;InterlockedIncrement64(&s->job->quick_flagged);}
                snprintf(scored_code,sizeof(scored_code),"%s_%s%s",code,flag?"ai_flagged":"ai_below_threshold",rc==2?"_partial":"");
                swprintf_s(scored_status,64,L"%ls%ls - content not verified",flag?L"AI flagged":L"Below threshold",rc==2?L" (partial)":L"");
            }else{score=-1;frames=0;++s->done.quick_unclassified;if(rc<0)++s->done.errors;
                snprintf(scored_code,sizeof(scored_code),"%s_%s",code,rc<0?"ai_error":"ai_unclassified");
                wcscpy_s(scored_status,64,rc<0?L"AI inference error":L"AI unclassified - decode or size limit");}
            code=scored_code;status=scored_status;s->backend=s->ai.gpu_active;
        }
    }
    if(s->async&&loc&&(image||video)&&score_requested)status=L"AI pending - candidate not verified";
    if(!stopped(s)){++s->done.scanned;row(s,name,score,code,status,"",frames,1,(size_t)size,pdf,&pix,NULL);if(s->done.scanned%10==0)PostMessageW(s->job->window,STP_WM_PROGRESS,(WPARAM)s->done.scanned,(LPARAM)s->done.flagged);}
    if(s->async&&loc&&(image||video)&&score_requested&&!stopped(s)){StpFileLocator task=*loc;task.kind=video?2:1;async_submit(s,task,size);}
    stp_pixels_free(&pix);s->video=NULL;s->locator=(StpFileLocator){0};
}
static void deep_file(void *p,const wchar_t *name,const BYTE *b,size_t n){Scan *s=p;s->budget=0;s->entries=0;process(s,name,b,n,0);}
static void deep_error(void *p,const wchar_t *name,const char *msg){
    Scan *s=p;++s->done.errors;
    row(s,name,-1,msg,L"Forensic read/coverage issue","",0,0,0,0,NULL,NULL);
}
static void deep_coverage_note(void *p,const wchar_t *name,const char *msg){
    Scan *s=p;if(!stp_coverage_policy_note(msg))s->metadata_limited=1;
    row(s,name,-1,msg,L"Metadata coverage limited; see report", "",0,0,0,0,NULL,NULL);
}
static void deep_diagnostic(void *p,const wchar_t *name,const char *msg){row((Scan*)p,name,-1,msg,L"Block scan diagnostic","",0,0,0,0,NULL,NULL);}
static void deep_region(void *p,uint64_t offset,uint64_t length,int state,uint64_t entries){
    Scan *s=p;stp_coverage_record(&s->coverage,state,entries,length);
    scan_map(p,offset,length,state==STP_REGION_WALKED?STP_MAP_META:state==STP_REGION_RAW_SCANNED?STP_MAP_RAW:state==STP_REGION_RAW_SKIPPED?STP_MAP_OMIT:STP_MAP_ERROR);
    char code[200];const char *kind=state==STP_REGION_WALKED?"metadata_region_walked":state==STP_REGION_UNSUPPORTED?"metadata_region_unsupported":state==STP_REGION_INCOMPLETE?"region_incomplete":state==STP_REGION_RAW_SCANNED?"raw_region_scanned":"raw_region_not_requested";
    snprintf(code,sizeof(code),"%s_offset_%llu_length_%llu_entries_%llu",kind,(unsigned long long)offset,(unsigned long long)length,(unsigned long long)entries);
    row(s,s->job->source,-1,code,L"Region coverage; see report","",0,0,0,0,NULL,NULL);
}
static void mobile_skip(void *p){++((Scan*)p)->done.skipped;}
static int open_image(const wchar_t *path,HANDLE *out){
    *out=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(*out==INVALID_HANDLE_VALUE)return 0;
    BY_HANDLE_FILE_INFORMATION i;LARGE_INTEGER size;
    if(GetFileType(*out)!=FILE_TYPE_DISK||!GetFileInformationByHandle(*out,&i)||(i.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||!GetFileSizeEx(*out,&size)||size.QuadPart<=0){CloseHandle(*out);*out=INVALID_HANDLE_VALUE;return 0;}return 1;
}
DWORD WINAPI stp_scan_thread(void *arg){
    StpJob *j=arg;Scan s={0};s.last_percent=-1;s.job=j;s.report=INVALID_HANDLE_VALUE;HANDLE sh=INVALID_HANDLE_VALUE,dh=INVALID_HANDLE_VALUE;
    StpReader reader={0};
    wchar_t *src=calloc(STP_PATH,sizeof(wchar_t)),*dst=calloc(STP_PATH,sizeof(wchar_t)),*report=NULL,*side=NULL,*cache_path=NULL,*session=NULL,*reports=NULL;HRESULT com=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    wcscpy_s(s.done.message,256,L"Scan failed.");
    if(FAILED(com)||!src||!dst)goto finish;
    int opened=j->mobile?1:j->physical==STP_BLOCK_VOLUME?stp_open_volume(j->source,&sh):j->physical?stp_open_physical(j->disk_number,&sh):(j->image_source?open_image(j->source,&sh):stp_open_folder(j->source,&sh));
    if(!opened){swprintf_s(s.done.message,256,L"Cannot open source read-only (Win32 error %lu). Physical disks usually require administrator rights.",(unsigned long)GetLastError());goto finish;}
    if(j->physical||j->mobile)wcscpy_s(src,STP_PATH,j->source);
    if(!stp_open_folder(j->destination,&dh)||!(j->mobile?stp_mobile_destination(dh,dst):j->physical?stp_block_guard(sh,j->physical,dh,dst):stp_disk_guard(sh,dh,src,dst))){wcscpy_s(s.done.message,256,L"Destination rejected: physical disks overlap or mapping could not be verified.");goto finish;}
    if(!j->mobile&&!j->image_source){
        s.folder_root=src;s.folder_destination=dst;s.folder_resolved=calloc(STP_PATH,sizeof(wchar_t));
        if(!s.folder_resolved||!folder_handle_in_scope(&s,sh)||stp_folder_contains(src,dst)||stp_folder_contains(dst,src)){
            wcscpy_s(s.done.message,256,L"Source folder identity could not be verified or overlaps destination.");goto finish;
        }
    }
    if(j->image_source&&!stp_reader_init(&reader,sh,j->physical)){wcscpy_s(s.done.message,256,L"Cannot initialize bounded block reader (volume geometry or full sector access unavailable). No folder fallback.");goto finish;}

    if(j->physical==STP_BLOCK_DISK&&(reader.size!=j->expected_size||reader.sector!=j->expected_sector)){wcscpy_s(s.done.message,256,L"Disk geometry changed. Re-select the source.");goto finish;}
    int deferred=stp_defer_discovery(j->image_source,j->metadata_only,j->ultra,j->signature_only,j->analysis_mode,j->retain_originals);
    if(j->metadata_only||deferred||(j->image_source&&!j->signature_only&&!j->retain_originals)){s.preview_source=stp_preview_source_open(sh,j->physical,dh);if(!s.preview_source){wcscpy_s(s.done.message,256,L"Cannot retain the read-only source for previews.");goto finish;}}if(j->analysis_mode==2){if(!j->metadata_only&&!stp_ai_open(&s.ai,NULL,2,0,j->cpu_threads)){wcscpy_s(s.done.message,256,L"Image decoder initialization failed.");goto finish;}}else {
    HANDLE model_file=CreateFileW(j->model,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if(model_file==INVALID_HANDLE_VALUE){wcscpy_s(s.done.message,256,L"Missing model: models\\nsfw.onnx.");goto finish;}
    int model_ok=stp_hash_handle(model_file,s.model_hash)&&stp_ai_open(&s.ai,j->model,j->analysis_mode,j->use_gpu,j->cpu_threads);CloseHandle(model_file);
    if(!model_ok){wcscpy_s(s.done.message,256,L"AI initialization failed. Check ONNX Runtime and models\\nsfw.onnx.");goto finish;}}
    
    /* Model contract is checked on each actual inference; never fake scores. */
    SYSTEMTIME t;GetSystemTime(&t);wchar_t name[128];swprintf_s(name,128,L"STP_%04u%02u%02u_%02u%02u%02u_%03u.csv",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    wchar_t session_name[128];swprintf_s(session_name,128,L"Scan_%04u%02u%02u_%02u%02u%02u_%03u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    session=join(dst,session_name);if(!session||!CreateDirectoryW(session,NULL))goto finish;
    reports=join(session,L"Reports");if(!reports||!CreateDirectoryW(reports,NULL))goto finish;
    report=join(reports,name);if(!report)goto finish;
    s.report=CreateFileW(report,GENERIC_WRITE|GENERIC_READ,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);if(s.report==INVALID_HANDLE_VALUE){wcscpy_s(s.done.message,256,L"Could not create new report.");goto finish;}
    wchar_t cache_name[160];swprintf_s(cache_name,160,L"%ls.preview-cache",name);cache_path=join(session,cache_name);
    if(!cache_path||!(s.store=stp_store_open(cache_path))){wcscpy_s(s.done.message,256,L"Cannot create temporary preview cache on the authorized destination.");goto finish;}
    if(s.preview_source){wchar_t *audit=join(reports,L"THUMBNAIL_SOURCE_AUDIT.csv");int ok=audit&&stp_preview_source_audit_open(s.preview_source,audit);free(audit);if(!ok){wcscpy_s(s.done.message,256,L"Cannot create thumbnail source audit.");goto finish;}}
    const char *header="\xef\xbb\xbfpath,nsfw_score,status,sha256_source_bytes,frames_scored,sha256_model,threshold,media_type,best_video_ms,duration_ms,estimated_time,sample_interval_ms,analysis_mode,ai_backend\r\n";
    if(!write_all(s.report,header,strlen(header)))s.write_error=1;
    if(j->physical==STP_BLOCK_VOLUME){
        DWORD disk;uint64_t offset,size;unsigned sector;char code[180];
        if(!stp_block_info(sh,STP_BLOCK_VOLUME,&size,&sector,&disk,&offset)||size!=reader.size||sector!=reader.sector){wcscpy_s(s.done.message,256,L"Volume mapping changed. Scan stopped.");goto finish;}
        snprintf(code,sizeof(code),"block_volume_disk_%lu_offset_%llu_length_%llu_sector_%u",(unsigned long)disk,(unsigned long long)offset,(unsigned long long)size,sector);
        row(&s,j->source,-1,code,L"Read-only volume; following offsets are volume-relative","",0,0,0,0,NULL,NULL);
    }
    if(s.folder_root){
        row(&s,j->source,-1,"folder_source_selected",L"Selected source","",0,0,0,0,NULL,NULL);
        row(&s,src,-1,"folder_source_resolved",L"Verified source root","",0,0,0,0,NULL,NULL);
        row(&s,j->destination,-1,"folder_destination_selected",L"Selected destination (not scanned)","",0,0,0,0,NULL,NULL);
        row(&s,dst,-1,"folder_destination_resolved",L"Verified destination (not scanned)","",0,0,0,0,NULL,NULL);
    }
    InterlockedExchange64(&j->disk_size,(LONG64)reader.size);
    reader.telemetry=j;reader.skip_bad=j->skip_bad;reader.retries=(unsigned)j->read_retries;reader.bad_report=bad_report;reader.bad_ctx=&s;
    s.ai.hardware_video=j->hardware_video;s.backend=s.ai.gpu_active;
    if((deferred||j->metadata_only)&&j->analysis_mode!=2&&!async_open(&s)){wcscpy_s(s.done.message,256,L"Cannot start independent AI worker.");goto finish;}
    if(!j->metadata_only&&j->multicore&&j->cpu_threads!=1) pipeline_open(&s);
    int coverage_ok=1;
    if(j->mobile){StpMobileCallbacks m={&s,deep_stop,deep_accept,deep_file,deep_error,mobile_skip,scan_percent,scan_phase};coverage_ok=stp_mobile_scan(&j->mobile_source,&m);if(!coverage_ok&&!stopped(&s))issue(&s,src,"mobile_scan_incomplete",L"Mobile scan incomplete");}
    else if(j->image_source){StpDeep d={&s,j->ultra,deep_stop,deep_accept,deep_file,deep_error,scan_video,scan_percent,scan_phase,scan_activity,deep_coverage_note,scan_large,j->fast_metadata,j->metadata_only,j->catalog_only,j->corruption_only,j->metadata_only?deep_inspect:NULL,deep_region,j->allocated_only,j->extension_only,scan_map,deferred?deferred_discover:NULL,deep_diagnostic,scan_document};if(j->signature_only){scan_phase(&s,7);scan_percent(&s,0,reader.size);coverage_ok=stp_raw_scan(&reader,src,&d);}
#ifdef STP_HAVE_TSK
    else coverage_ok=stp_deep_scan(&reader,src,&d);
#else
    else {coverage_ok=0;issue(&s,src,"tsk_unavailable",L"TSK not included");}
#endif
    if(!coverage_ok&&!stopped(&s))row(&s,src,-1,"deep_scan_incomplete",L"Scan coverage incomplete","",0,0,0,0,NULL,NULL);}
    else {scan_phase(&s,1);s.counting=1;folder_progress(&s,1);scan_dir(&s,src,0);folder_progress(&s,1);s.counting=0;
        scan_phase(&s,2);folder_progress(&s,1);
        if(!stopped(&s)&&s.planned)scan_dir(&s,src,0);
        folder_progress(&s,1);
        if(!stopped(&s)&&s.completed!=s.planned){coverage_ok=0;folder_issue(&s,src,"inventory_changed",L"Folder contents changed during scan");}
        if(!s.planned&&!s.folder_limited&&!stopped(&s))row(&s,src,-1,"folder_empty",L"No accessible files found in selected folder","",0,0,0,0,NULL,NULL);
    }
    if(s.folder_limited)coverage_ok=0;
    if(j->image_source&&!j->signature_only&&!j->metadata_only&&!stp_coverage_disk_complete(&s.coverage,reader.size))coverage_ok=0;
    pipeline_finish(&s);
    if(s.async&&!stopped(&s))scan_phase(&s,11);
    async_finish(&s);
    if(!stopped(&s))scan_phase(&s,4);
    char digest[65],again[65];
    if(s.write_error||!FlushFileBuffers(s.report)||!stp_hash_handle(s.report,digest)||!stp_hash_handle(s.report,again)||strcmp(digest,again)){wcscpy_s(s.done.message,256,L"Report/cache write or result delivery failed. Output may be incomplete.");goto finish;}
    wchar_t side_name[150];swprintf_s(side_name,150,L"%ls.sha256",name);side=join(reports,side_name);if(!side)goto finish;
    HANDLE hashfile=CreateFileW(side,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);if(hashfile==INVALID_HANDLE_VALUE)goto finish;
    char utf[150],line[240];WideCharToMultiByte(CP_UTF8,0,name,-1,utf,sizeof(utf),NULL,NULL);snprintf(line,sizeof(line),"%s  %s\r\n",digest,utf);
    int good=write_all(hashfile,line,strlen(line))&&FlushFileBuffers(hashfile);CloseHandle(hashfile);if(!good)goto finish;
    s.done.metadata_only=j->metadata_only;
    s.done.partial=j->metadata_only&&(stp_coverage_partial(&s.coverage)||s.metadata_limited||!coverage_ok||reader.bad_count);
    s.done.success=!stopped(&s)&&coverage_ok&&!reader.bad_count&&!s.done.partial;
    const wchar_t *summary;
    if(InterlockedCompareExchange(&j->cancel,0,0))summary=L"Scan cancelled by user. Partial CSV and report SHA-256 saved.";
    else if(s.folder_root&&(!coverage_ok||reader.bad_count)){swprintf_s(s.done.message,256,L"Folder scan incomplete: %llu of %llu entries visited; source access, read or inventory error. See CSV for verified paths and error codes.",(unsigned long long)s.completed,(unsigned long long)s.planned);summary=NULL;}
    else if(!j->metadata_only&&(!coverage_ok||reader.bad_count))summary=L"Scan incomplete: filesystem coverage or disk read failure. See CSV status codes. Partial report SHA-256 saved.";
    else if(j->metadata_only){
        swprintf_s(s.done.message,256,L"%ls. Filesystems walked: %llu; unsupported: %llu; incomplete: %llu; raw gaps omitted: %llu. Entries: %llu. See CSV offsets. No raw carving.",s.done.partial?L"Partial Quick metadata coverage":L"Quick scan finished (allocated files only)",(unsigned long long)s.coverage.walked,(unsigned long long)s.coverage.unsupported,(unsigned long long)s.coverage.incomplete,(unsigned long long)s.coverage.raw_regions,(unsigned long long)s.coverage.entries);
        summary=NULL;
    }
    else if(s.folder_root){swprintf_s(s.done.message,256,L"Folder scan finished: %llu of %llu files examined. Only existing files in selected source; see CSV for source and destination identity.",(unsigned long long)s.completed,(unsigned long long)s.planned);summary=NULL;}
    else if(s.metadata_limited)summary=L"Deep scan finished with raw fallback where metadata was unavailable. See CSV for coverage. Report SHA-256 saved.";
    else summary=L"Scan finished. CSV and SHA-256 saved. Review errors and partial frames.";
    if(summary)wcscpy_s(s.done.message,256,summary);
finish: pipeline_finish(&s);async_finish(&s);stp_preview_source_release(s.preview_source);stp_store_release(s.store);free(cache_path);stp_reader_close(&reader);if(s.report!=INVALID_HANDLE_VALUE)CloseHandle(s.report);stp_ai_close(&s.ai);if(sh!=INVALID_HANDLE_VALUE)CloseHandle(sh);if(dh!=INVALID_HANDLE_VALUE)CloseHandle(dh);if(SUCCEEDED(com))CoUninitialize();free(s.folder_resolved);free(src);free(dst);free(report);free(side);free(session);free(reports);
    StpDone *out=malloc(sizeof(*out));if(out){*out=s.done;if(!PostMessageW(j->window,STP_WM_DONE,0,(LPARAM)out))free(out);}else PostMessageW(j->window,STP_WM_DONE,0,0);return 0;
}
