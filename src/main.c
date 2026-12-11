#include "progress_math.h"
#include "metadata_filter.h"
#include "lazy_preview.h"
/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "stp.h"
#include "disk_reader.h"
#include "preview.h"
#include "thumb_cache.h"
#include "brand.h"
#include "brand_resource.h"
#include "evidence.h"
#include "acquire.h"
#include "video_preview.h"
#include "video_player.h"
#include "core.h"
#include "source_mode.h"
#include "analysis_policy.h"
#include "hex_view.h"
#include "disk_manager.h"
#include <limits.h>
#include <winioctl.h>
#include <fpdfview.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define ID_SOURCE 100
#define ID_DEST 101
#define ID_START 102
#define ID_CANCEL 103
#define ID_MODE 104
#define ID_THRESHOLD 105
#define ID_ABOUT 106
#define ID_PHYSICAL 107
#define ID_REVEAL 108
#define ID_GRID 109
#define ID_PREV_PAGE 110
#define ID_NEXT_PAGE 111
#define ID_MOBILE 112
#define ID_RETAIN 113
#define ID_EXPORT 114
#define ID_ACQUIRE 115
#define ID_FORMAT 116
#define ID_AI_FILTER 117
#define ID_TYPE_FILTER 118
#define ID_HEX 119
#define ID_VIDEO 120
#define ID_SELECT_ALL 121
#define ID_ANALYSIS_MODE 122
#define ID_GPU 123
#define ID_HW_VIDEO 128
#define ID_MULTICORE 124
#define ID_CPU_THREADS 125
#define ID_PRIORITY 126
#define ID_SKIP_BAD 129
#define ID_RETRIES 130
#define ID_MTP_MODE 131
#define DS_REFRESH_TIMER 19

static HWND source_edit,dest_edit,mode,threshold,start,cancel,list,status,progress,src_button,dst_button,physical_button,mobile_button,mtp_mode;
static StpJob *job;static HANDLE worker;
static StpExport *export_job;static StpAcquire *acquire_job;static HWND retain_originals,export_button,acquire_button,format_button;
static HFONT font;
static StpSourceKind source_kind;
static int physical_selected;static DWORD selected_disk;static uint64_t selected_size;static unsigned selected_sector;static wchar_t selected_serial[128];
static StpMobileSource mobile_source;static int mobile_selected;
static StpPreview preview;
static HWND brand_header,analysis_mode,gpu_check,hardware_video_check,multicore_check,cpu_threads_combo,priority_check,skip_bad_check,retry_combo;
static size_t displayed_count,media_count;static ULONGLONG last_flush;
static HWND reveal,grid,prev_page,next_page,video_button,selection_label;static HIMAGELIST thumbs;static int visible,grid_mode=1;
static StpResult **results;static size_t result_count,result_capacity;
static size_t *view_ids,view_count;static HWND ai_filter,type_filter,hex_button,percent_label;static double review_threshold=.8;static int ai_choice,type_choice;
static StpThumbCache thumb_cache;
static StpPreviewKey thumb_keys[STP_THUMB_SLOTS];
static unsigned char thumb_hit_logged[STP_THUMB_SLOTS];
static StpPreviewKey result_key(const StpResult *r){return (StpPreviewKey){(uintptr_t)r->preview_source,(uintptr_t)r->store,r->locator,r->bytes,r->pixel_offset,r->pixel_len};}
/* UI owns rows, each lane owns a separate TSK context. Three still-image
   lanes, one selected video lane and one visible video lane; no unbounded queue. */
typedef struct {HANDLE worker;StpLazyPreview *task;StpResult *target;int open_after;} LazyLane;
static LazyLane lazy_lanes[STP_LAZY_LANES];
static StpResult *lazy_pending_open;
static void request_lazy(StpResult *r,int selected,int open_after){
    if(!r||!r->preview_source||r->pixel_len||!visible)return;
    unsigned begin=r->locator.kind==2?(selected?STP_LAZY_VIDEO_LANE:STP_LAZY_VIDEO_BACKGROUND):0;
    unsigned end=r->locator.kind==2?begin+1:STP_LAZY_VIDEO_LANE;
    for(unsigned i=0;i<STP_LAZY_LANES;i++)if(lazy_lanes[i].target==r){if(open_after)lazy_lanes[i].open_after=1;return;}
    if(open_after&&r->preview_state==3)r->preview_state=0; /* explicit retry */
    if(!stp_preview_request_allowed(r->locator.kind,visible,selected,r->preview_state))return;
    for(unsigned i=begin;i<end;i++)if(!lazy_lanes[i].worker){
        StpLazyPreview *t=calloc(1,sizeof(*t));if(!t)return;
        t->source=r->preview_source;stp_preview_source_retain(t->source);
        t->store=r->store;stp_store_retain(t->store);t->locator=r->locator;t->size=r->bytes;t->actual=-1;t->lane=i;t->window=GetParent(list);
        LazyLane *l=&lazy_lanes[i];l->task=t;l->target=r;l->open_after=open_after;r->preview_state=1;
        l->worker=CreateThread(NULL,0,stp_lazy_preview_thread,t,0,NULL);
        if(!l->worker){memset(l,0,sizeof(*l));r->preview_state=0;stp_lazy_preview_dispose(t);return;}
        if(i==STP_LAZY_VIDEO_BACKGROUND)SetThreadPriority(l->worker,THREAD_PRIORITY_BELOW_NORMAL);
        if(lazy_pending_open==r)lazy_pending_open=NULL;
        return;
    }
    if(open_after)lazy_pending_open=r;
}
static void abandon_lazy(void){
    lazy_pending_open=NULL;
    for(unsigned i=0;i<STP_LAZY_LANES;i++){
        LazyLane *l=&lazy_lanes[i];if(l->task)InterlockedExchange(&l->task->cancel,1);
        if(l->target)l->target->preview_state=0;
        l->target=NULL;l->open_after=0;
    }
}
/* New scans must not inherit pending preview readers or their session stores.
   The workers only post completion notifications; they do not need the UI
   thread to finish. Bound the wait so an unresponsive device cannot hang SCAN. */
static int drain_lazy_for_scan(HWND w){
    HANDLE pending[STP_LAZY_LANES];DWORD count=0;
    abandon_lazy();
    for(unsigned i=0;i<STP_LAZY_LANES;i++)if(lazy_lanes[i].worker)pending[count++]=lazy_lanes[i].worker;
    if(count&&WaitForMultipleObjects(count,pending,TRUE,5000)!=WAIT_OBJECT_0)return 0;
    for(unsigned i=0;i<STP_LAZY_LANES;i++){
        LazyLane *l=&lazy_lanes[i];
        if(l->worker)CloseHandle(l->worker);
        if(l->task)stp_lazy_preview_dispose(l->task);
        memset(l,0,sizeof(*l));
    }
    /* These notifications carry no pointers; all old workers are now joined. */
    MSG message;while(PeekMessageW(&message,w,STP_WM_LAZY_READY,STP_WM_LAZY_READY,PM_REMOVE)){}
    return 1;
}
static void poll_lazy(void);

static HWND ctl(HWND parent,const wchar_t *cls,const wchar_t *txt,DWORD style,int x,int y,int w,int h,int id){HWND c=CreateWindowExW(0,cls,txt,WS_CHILD|WS_VISIBLE|style,x,y+STP_HEADER_SHIFT,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);SendMessageW(c,WM_SETFONT,(WPARAM)font,TRUE);return c;}
static int choose(HWND win,HWND edit){BROWSEINFOW bi={0};bi.hwndOwner=win;bi.lpszTitle=L"Select an authorized local folder";bi.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;PIDLIST_ABSOLUTE p=SHBrowseForFolderW(&bi);int ok=0;if(p){wchar_t path[MAX_PATH];if(SHGetPathFromIDListW(p,path))ok=SetWindowTextW(edit,path)!=0;CoTaskMemFree(p);}return ok;}
static int choose_image(HWND win,HWND edit){wchar_t *path=calloc(STP_PATH,sizeof(*path));if(!path)return 0;OPENFILENAMEW of={0};of.lStructSize=sizeof(of);of.hwndOwner=win;of.lpstrFile=path;of.nMaxFile=STP_PATH;of.lpstrFilter=L"RAW disk images (*.raw;*.dd;*.img)\0*.raw;*.dd;*.img\0All files\0*.*\0";of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT;of.lpstrTitle=L"Select an authorized RAW disk image (not a live disk)";int ok=GetOpenFileNameW(&of)&&SetWindowTextW(edit,path);free(path);return ok;}
static void commit_source(StpSourceKind kind){
    source_kind=kind;
    physical_selected=kind==STP_SOURCE_PHYSICAL;
    mobile_selected=kind==STP_SOURCE_MOBILE;
    if(!physical_selected){selected_disk=0;selected_size=0;selected_sector=0;selected_serial[0]=0;}
    if(!mobile_selected)memset(&mobile_source,0,sizeof(mobile_source));
    EnableWindow(mode,!mobile_selected);
    EnableWindow(mtp_mode,mobile_selected);
    SetWindowTextW(status,L"Source selected. Ready to scan.");
}
static void choose_mobile_source(HWND win){
    StpMobileSource *candidate=calloc(1,sizeof(*candidate));if(!candidate)return;
    if(stp_mobile_choose(win,mobile_button,candidate)&&SetWindowTextW(source_edit,candidate->label)){
        mobile_source=*candidate;commit_source(STP_SOURCE_MOBILE);
    }free(candidate);
}
static void disk_letters(DWORD disk,wchar_t *out,size_t cap){
    out[0]=0;DWORD drives=GetLogicalDrives();
    for(unsigned i=0;i<26;i++)if(drives&(1u<<i)){
        wchar_t path[8];swprintf_s(path,8,L"\\\\.\\%lc:",L'A'+i);
        HANDLE h=CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
        if(h==INVALID_HANDLE_VALUE)continue;
        BYTE *buf=malloc(65536);DWORD got=0;
        if(buf&&DeviceIoControl(h,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,NULL,0,buf,65536,&got,NULL)&&got>=FIELD_OFFSET(VOLUME_DISK_EXTENTS,Extents)){
            VOLUME_DISK_EXTENTS *e=(void*)buf;
            if(e->NumberOfDiskExtents<=(got-FIELD_OFFSET(VOLUME_DISK_EXTENTS,Extents))/sizeof(DISK_EXTENT))for(DWORD j=0;j<e->NumberOfDiskExtents;j++)if(e->Extents[j].DiskNumber==disk){wchar_t t[8];swprintf_s(t,8,L"%ls%lc:",out[0]?L" / ":L"",L'A'+i);if(wcslen(out)+wcslen(t)<cap)wcscat_s(out,cap,t);break;}
        }free(buf);CloseHandle(h);
    }if(!out[0])wcscpy_s(out,cap,L"No mapped drive letter");
}
static UINT disk_menu(HWND win,HWND anchor,int destination,uint64_t sizes[64],unsigned sectors[64],int raws[64]){
    HMENU menu=CreatePopupMenu();if(!menu)return 0;unsigned count=0;
    for(DWORD i=0;i<64;i++){HANDLE h;uint64_t size;unsigned sector;if(!stp_open_physical(i,&h))continue;
        int ok=stp_physical_info(h,&size,&sector,NULL);wchar_t details[400]=L"Unknown layout";int raw=0;stp_disk_details(h,details,400,&raw);CloseHandle(h);if(!ok)continue;
        wchar_t text[750],letters[180];disk_letters(i,letters,180);
        swprintf_s(text,750,L"PhysicalDrive%lu | %ls | %.2f GiB | %ls",(unsigned long)i,letters,(double)size/1073741824.0,details);
        UINT flags=MF_STRING;if(destination&&(!physical_selected||!selected_serial[0]||i==selected_disk))flags|=MF_GRAYED;
        if(AppendMenuW(menu,flags,1000+i,text)){sizes[i]=size;sectors[i]=sector;raws[i]=raw;count++;}}
    if(destination){AppendMenuW(menu,MF_SEPARATOR,0,NULL);AppendMenuW(menu,MF_STRING|MF_GRAYED,2000,L"USB destinations only - identity checked before preparation");}
    if(!count&&!destination){DestroyMenu(menu);MessageBoxW(win,L"No readable physical disk found (0-63). Run as administrator.",L"Physical disk",MB_OK|MB_ICONWARNING);return 0;}
    RECT rect;GetWindowRect(anchor,&rect);UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_LEFTALIGN,rect.left,rect.bottom,0,win,NULL);DestroyMenu(menu);return choice;
}
static void choose_physical(HWND win){uint64_t sizes[64]={0};unsigned sectors[64]={0};int raws[64]={0};UINT choice=disk_menu(win,physical_button,0,sizes,sectors,raws);
    if(choice<1000||choice>=1064)return;DWORD n=choice-1000;if(!sizes[n])return;wchar_t path[64];swprintf_s(path,64,L"\\\\.\\PhysicalDrive%lu",(unsigned long)n);
    if(!SetWindowTextW(source_edit,path))return;selected_disk=n;selected_size=sizes[n];selected_sector=sectors[n];selected_serial[0]=0;HANDLE sh;uint64_t ss;if(stp_open_physical(n,&sh)){if(stp_physical_info(sh,&ss,NULL,NULL)&&ss==selected_size)stp_disk_serial(sh,selected_serial);CloseHandle(sh);}commit_source(STP_SOURCE_PHYSICAL);
    if(raws[n]){SetWindowTextW(status,L"Uninitialized disk: metadata may be unavailable. Choose Advanced signatures explicitly if needed.");}}
/* Determinate control throughout the session: no runtime style switching. */
static unsigned current_scan_phase;
static uint64_t scan_start_tick;
static double scan_fraction;
static uint64_t scan_device_bytes,scan_recognized,bad_sectors;
static uint64_t telemetry_tick,telemetry_bytes,telemetry_entries,telemetry_tsk;
static double telemetry_rate;
static uint64_t telemetry_prev_entries;
static void refresh_io(void){
    if(!job||!job->image_source)return;
    uint64_t now=GetTickCount64();if(now-telemetry_tick<1000)return;
    
    uint64_t bytes=(uint64_t)InterlockedCompareExchange64(&job->io_bytes,0,0);
    telemetry_rate=telemetry_tick&&bytes>=telemetry_bytes?(double)(bytes-telemetry_bytes)*1000.0/(double)(now-telemetry_tick)/1048576.0:0;
    double entry_rate=telemetry_tick&&telemetry_entries>=telemetry_prev_entries?(double)(telemetry_entries-telemetry_prev_entries)*1000.0/(double)(now-telemetry_tick):0;
    telemetry_tick=now;telemetry_bytes=bytes;telemetry_prev_entries=telemetry_entries;
    double elapsed=(double)(now-scan_start_tick)/1000.0;
    double read_rate=elapsed>0?(double)bytes/1048576.0/elapsed:0;
    if(current_scan_phase==4)return;
    if(current_scan_phase==11){wchar_t msg[200];swprintf_s(msg,200,L"Discovery complete | AI tasks %llu / %llu | Flagged %llu",(unsigned long long)InterlockedCompareExchange64(&job->ai_finished,0,0),(unsigned long long)InterlockedCompareExchange64(&job->ai_queued,0,0),(unsigned long long)InterlockedCompareExchange64(&job->quick_flagged,0,0));SetWindowTextW(status,msg);return;}
    uint64_t offset=(uint64_t)InterlockedCompareExchange64(&job->io_offset,0,0),started=(uint64_t)InterlockedCompareExchange64(&job->io_started,0,0);
    int active=InterlockedCompareExchange(&job->io_active,0,0)!=0;
    uint64_t calls=(uint64_t)InterlockedCompareExchange64(&job->io_calls,0,0);
    wchar_t b[400];const wchar_t *phase=current_scan_phase==5?(job->catalog_only?L"Extension Scan":job->corruption_only?L"Search Alterations":job->metadata_only?L"Quick metadata":L"Discovery"):current_scan_phase==8?L"Quick metadata":current_scan_phase==9?L"Search Alterations":current_scan_phase==10?L"Extension catalog":current_scan_phase==1?L"Counting metadata entries":current_scan_phase==3?L"Unallocated":current_scan_phase==6?L"Raw partition":current_scan_phase==7?L"Signatures":L"Opening source";
    if(active&&now>=started&&now-started>=2000)
        swprintf_s(b,400,L"%ls | Waiting for read: %.1f s | Offset: 0x%llX | Listed: %llu | Bad: %llu | %.2f MiB/s",phase,(double)(now-started)/1000.0,(unsigned long long)offset,(unsigned long long)media_count,(unsigned long long)bad_sectors,telemetry_rate);
    else if(current_scan_phase==5||current_scan_phase==8||current_scan_phase==9||current_scan_phase==10){
        LONG work=InterlockedCompareExchange(&job->metadata_work,0,0);
        const wchar_t *task=work==1?L"Header":work==2?L"Media":work==3?L"Video/hash":work==4?L"Large/hash":work==5?L"Structural check":work==6?L"AI inference":L"Walk";
        uint64_t skipped=(uint64_t)InterlockedCompareExchange64(&job->metadata_skipped,0,0);
        swprintf_s(b,400,L"%ls/%ls | Scan %.2f MiB/s | Session avg %.2f MiB/s | %.1f entries/s | Entries %llu | Header checks / matches %llu | Listed %llu | Filtered %llu | Bad %llu",phase,task,telemetry_rate,read_rate,entry_rate,(unsigned long long)telemetry_entries,(unsigned long long)scan_recognized,(unsigned long long)media_count,(unsigned long long)skipped,(unsigned long long)bad_sectors);
    }
    else if(current_scan_phase==7)
        swprintf_s(b,400,L"%ls | %.1f / %.1f MiB | %.2f MiB/s | Read calls: %llu | Listed: %llu | Bad: %llu",phase,(double)telemetry_entries/1048576.0,(double)telemetry_tsk/1048576.0,telemetry_rate,(unsigned long long)calls,(unsigned long long)media_count,(unsigned long long)bad_sectors);
    else
        swprintf_s(b,400,L"%ls | %.2f MiB/s | Source: %.1f MiB | Read calls: %llu | Entries: %llu | Header checks / matches: %llu | Listed: %llu | Bad: %llu",phase,telemetry_rate,(double)bytes/1048576.0,(unsigned long long)calls,(unsigned long long)telemetry_entries,(unsigned long long)scan_recognized,(unsigned long long)media_count,(unsigned long long)bad_sectors);
    if(job->analysis_mode!=2){wchar_t ai[140];swprintf_s(ai,140,L" | AI scored %llu | Flagged %llu | AI tasks %llu/%llu",(unsigned long long)InterlockedCompareExchange64(&job->quick_scored,0,0),(unsigned long long)InterlockedCompareExchange64(&job->quick_flagged,0,0),(unsigned long long)InterlockedCompareExchange64(&job->ai_finished,0,0),(unsigned long long)InterlockedCompareExchange64(&job->ai_queued,0,0));wcsncat_s(b,400,ai,_TRUNCATE);}
    if(!job->metadata_only){wchar_t timing[140];uint64_t pos=(uint64_t)InterlockedCompareExchange64(&job->raw_position,0,0);
        if(scan_fraction>=0.01&&scan_fraction<1.0)swprintf_s(timing,140,L" | Raw pos %.2f GiB | Elapsed %.0fs | ETA ~%.0fs",(double)pos/1073741824.0,elapsed,elapsed*(1.0-scan_fraction)/scan_fraction);
        else swprintf_s(timing,140,L" | Raw pos %.2f GiB | Elapsed %.0fs",(double)pos/1073741824.0,elapsed);
        wcsncat_s(b,400,timing,_TRUNCATE);
    }
    SetWindowTextW(status,b);
}
static int discovery_marquee;
static void set_discovery_marquee(int active){
    if(!progress||active==discovery_marquee)return;
    discovery_marquee=active;
    LONG_PTR style=GetWindowLongPtrW(progress,GWL_STYLE);
    if(active){SetWindowLongPtrW(progress,GWL_STYLE,style|PBS_MARQUEE);SendMessageW(progress,PBM_SETMARQUEE,TRUE,35);}
    else {SendMessageW(progress,PBM_SETMARQUEE,FALSE,0);SetWindowLongPtrW(progress,GWL_STYLE,style&~(LONG_PTR)PBS_MARQUEE);}
    InvalidateRect(progress,NULL,TRUE);
}
static void set_percent(int pct){
    set_discovery_marquee(0);
    if(pct<0)pct=0;if(pct>100)pct=100;
    SendMessageW(progress,PBM_SETRANGE32,0,100);
    SendMessageW(progress,PBM_SETPOS,pct,0);
    wchar_t t[24];swprintf_s(t,24,job&&job->image_source&&!job->signature_only?L"%d%% est.":L"%d%%",pct);SetWindowTextW(percent_label,t);
    InvalidateRect(progress,NULL,FALSE);InvalidateRect(percent_label,NULL,TRUE);
}
static void enable_scan(int busy){if(!busy)set_discovery_marquee(0);EnableWindow(retain_originals,!busy);EnableWindow(export_button,!busy);EnableWindow(acquire_button,!busy);EnableWindow(format_button,!busy);EnableWindow(start,!busy);EnableWindow(cancel,busy);EnableWindow(src_button,!busy);EnableWindow(dst_button,!busy);EnableWindow(physical_button,!busy);EnableWindow(mobile_button,!busy);EnableWindow(source_edit,!busy);EnableWindow(dest_edit,!busy);EnableWindow(mode,!busy&&!mobile_selected);EnableWindow(mtp_mode,!busy&&mobile_selected);EnableWindow(analysis_mode,!busy);EnableWindow(gpu_check,!busy);EnableWindow(hardware_video_check,!busy);EnableWindow(multicore_check,!busy);EnableWindow(cpu_threads_combo,!busy);EnableWindow(priority_check,!busy);EnableWindow(skip_bad_check,!busy);EnableWindow(retry_combo,!busy);EnableWindow(threshold,!busy);if(busy){scan_start_tick=GetTickCount64();scan_fraction=0;current_scan_phase=0;scan_device_bytes=scan_recognized=bad_sectors=0;telemetry_tick=GetTickCount64();telemetry_bytes=telemetry_entries=telemetry_tsk=telemetry_prev_entries=0;telemetry_rate=0;set_percent(0);}EnableWindow(hex_button,!export_job&&!acquire_job);}
static StpResult *item_result(int idx){return idx>=0&&(size_t)idx<view_count?results[view_ids[idx]]:NULL;}
static void page_buttons(void){const StpResult *r=preview.result;const StpPixels *p=preview.page.bgra?&preview.page:&preview.base;int ok=!job&&!export_job&&!acquire_job&&visible&&r&&r->pdf_len&&p->bgra;EnableWindow(prev_page,ok&&p->index>1);EnableWindow(next_page,ok&&p->index<p->total);SetWindowTextW(video_button,r&&r->video?L"Play video...":L"Open preview...");EnableWindow(video_button,visible&&r&&!r->document&&(r->video?ds_video_can_play(r):(r->pixel_len||r->preview_source)));}
static void update_preview_from_selection(void){int idx=ListView_GetNextItem(list,-1,LVNI_FOCUSED);if(idx<0||!(ListView_GetItemState(list,idx,LVIS_SELECTED)&LVIS_SELECTED))idx=ListView_GetNextItem(list,-1,LVNI_SELECTED);StpResult *r=item_result(idx);if(selection_label){wchar_t t[64];swprintf_s(t,64,L"%u selected",ListView_GetSelectedCount(list));SetWindowTextW(selection_label,t);}if(r&&ListView_GetSelectedCount(list)==1)request_lazy(r,1,0);if(preview.result!=r||preview.visible!=visible)stp_preview_show(&preview,r,visible);page_buttons();}
static int thumb_for_item(int idx){
    StpResult *r=item_result(idx);if(!r||!grid_mode||!thumbs)return 0;
    if(r->document)return 2;
    if(!visible||!r->pixel_len){
        if(visible&&r->locator.kind==1)request_lazy(r,0,0);
        if(visible&&r->locator.kind==2&&r->preview_state==0){
            RECT item,client,overlap;
            if(ListView_GetItemRect(list,idx,&item,LVIR_BOUNDS)&&GetClientRect(list,&client)&&IntersectRect(&overlap,&item,&client))request_lazy(r,0,0);
        }
        return r->video?1:0;
    }
    StpPreviewKey key=result_key(r);int hit=0;unsigned slot=stp_thumb_slot(&thumb_cache,(int64_t)view_ids[idx],&hit);
    if(hit&&stp_preview_key_equal(thumb_keys[slot],key)){
        if(r->preview_source&&!thumb_hit_logged[slot]){stp_preview_audit(r->preview_source,r->locator,r->bytes,"grid_cache_hit",0,1,NULL,NULL,r->pixel_offset);thumb_hit_logged[slot]=1;}
        return (int)slot+3;
    }
    StpPixels pix={0};int n=stp_result_pixels(r,&pix)?stp_thumb_replace(thumbs,slot,&pix,r->video):0;stp_pixels_free(&pix);
    if(n){thumb_keys[slot]=key;thumb_hit_logged[slot]=0;}else stp_thumb_forget(&thumb_cache,slot);return n?n:(r->video?1:0);
}
static void set_thumbs(void){
    HIMAGELIST next=stp_thumbs_create();if(!next){visible=0;SendMessageW(reveal,BM_SETCHECK,BST_UNCHECKED,0);}
    stp_thumb_reset(&thumb_cache);memset(thumb_keys,0,sizeof(thumb_keys));memset(thumb_hit_logged,0,sizeof(thumb_hit_logged));thumbs=next;
    HIMAGELIST old=ListView_SetImageList(list,next,LVSIL_NORMAL);if(old)ImageList_Destroy(old);
    InvalidateRect(list,NULL,TRUE);update_preview_from_selection();
}
static void free_results(void){
    visible=0;abandon_lazy();stp_detached_close();stp_video_preview_close();stp_hex_close();displayed_count=0;media_count=0;last_flush=0;
    if(reveal)SendMessageW(reveal,BM_SETCHECK,BST_UNCHECKED,0);stp_preview_show(&preview,NULL,0);
    size_t count=result_count;result_count=0;view_count=0;if(list)ListView_SetItemCountEx(list,0,0);
    for(size_t i=0;i<count;i++)stp_result_free(results[i]);free(results);free(view_ids);view_ids=NULL;results=NULL;result_capacity=0;if(list)set_thumbs();
}
static void begin(HWND w){if(job||export_job||acquire_job)return;StpScanPolicy policy=stp_scan_policy(source_kind,(int)SendMessageW(mode,CB_GETCURSEL,0,0),(int)SendMessageW(mtp_mode,CB_GETCURSEL,0,0));if(!policy.valid){MessageBoxW(w,L"Select a source and scan mode first.",L"Source / scan mode",MB_OK|MB_ICONWARNING);return;}if(MessageBoxW(w,L"Examine only your own data or data you have lawful authority to inspect. Intimate media is sensitive.\n\nBrazil: LGPD, arts. 5 and 11; Penal Code art. 154-A. USA: CFAA, ECPA/SCA and applicable state laws. See PRIVACY.md.\n\nThis prototype does not prove viewing, intent, age, consent or a crime. Windows may write to mounted volumes.\n\nIf Retain originals is enabled, original media bytes (all recognized items) are also retained temporarily for export. Temporary preview pixels and PDF bytes are stored on the selected separate destination, deleted when the session closes (not secure erasure). Use an encrypted destination.\n\nDo you confirm lawful authority and understand these limits?",L"Privacy and legal notice",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;job=calloc(1,sizeof(*job));if(!job)return;job->window=w;GetWindowTextW(source_edit,job->source,STP_PATH);GetWindowTextW(dest_edit,job->destination,STP_PATH);wchar_t th[32];GetWindowTextW(threshold,th,32);wchar_t *end=NULL;long n=wcstol(th,&end,10);if(!job->source[0]||!job->destination[0]||end==th||*end||n<1||n>99||!stp_exe_path(job->model,L"models\\nsfw.onnx")){free(job);job=NULL;MessageBoxW(w,L"Select source and destination; enter threshold 1-99.",L"Invalid settings",MB_OK|MB_ICONWARNING);return;}job->analysis_mode=stp_ai_mode_from_menu((int)SendMessageW(analysis_mode,CB_GETCURSEL,0,0));job->use_gpu=SendMessageW(gpu_check,BM_GETCHECK,0,0)==BST_CHECKED;job->hardware_video=SendMessageW(hardware_video_check,BM_GETCHECK,0,0)==BST_CHECKED;job->multicore=SendMessageW(multicore_check,BM_GETCHECK,0,0)==BST_CHECKED;job->prioritize_previews=SendMessageW(priority_check,BM_GETCHECK,0,0)==BST_CHECKED;int ct=(int)SendMessageW(cpu_threads_combo,CB_GETCURSEL,0,0);const int counts[]={0,1,2,4,8,16,32};job->cpu_threads=ct>=0&&ct<7?counts[ct]:0;if(!job->multicore)job->cpu_threads=1;job->skip_bad=SendMessageW(skip_bad_check,BM_GETCHECK,0,0)==BST_CHECKED;job->read_retries=(int)SendMessageW(retry_combo,CB_GETCURSEL,0,0);if(job->read_retries<0)job->read_retries=1;job->retain_originals=SendMessageW(retain_originals,BM_GETCHECK,0,0)==BST_CHECKED;job->threshold=n/100.0;review_threshold=job->threshold;job->ultra=policy.ultra;job->image_source=policy.image_source;job->metadata_only=policy.metadata_only;job->allocated_only=policy.allocated_only;job->extension_only=policy.extension_only;job->physical=policy.volume_source?STP_BLOCK_VOLUME:physical_selected?STP_BLOCK_DISK:STP_BLOCK_IMAGE;job->mobile=policy.mobile;if(job->mobile)job->mobile_source=mobile_source;job->disk_number=selected_disk;job->expected_size=selected_size;job->expected_sector=selected_sector;if(job->metadata_only){job->retain_originals=0;}if(policy.volume_source&&!stp_drive_root(job->source)){free(job);job=NULL;MessageBoxW(w,L"Deep Scan needs a drive root (e.g. F:\\), a physical disk, or a RAW image. A subfolder cannot expose deleted blocks. No folder-only fallback.",L"Deep Scan source",MB_OK|MB_ICONWARNING);return;}
if(job->mobile&&MessageBoxW(w,L"Confirm the selected phone/tablet storage is authorized and the report destination is on a different physical storage device, not an alias of the mobile storage. Only shared files exposed by WPD can be examined. No deleted files or private app data.",L"Confirm mobile scope and destination",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES){free(job);job=NULL;return;}
if(job->physical&&!job->image_source){free(job);job=NULL;MessageBoxW(w,L"Select a valid disk scan mode.",L"Invalid mode",MB_OK|MB_ICONWARNING);return;}
#ifndef STP_HAVE_TSK
if(job->image_source){free(job);job=NULL;MessageBoxW(w,L"Full metadata recovery requires a build with TSK. Choose RAW signatures instead.",L"TSK not installed",MB_OK|MB_ICONWARNING);return;}
#endif
if(job->physical==STP_BLOCK_VOLUME&&MessageBoxW(w,L"Read the selected volume directly, including deleted records and unallocated blocks? No folder-only fallback. Administrator access is required.",L"Confirm volume source",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES){free(job);job=NULL;return;}
if(job->physical==STP_BLOCK_DISK){wchar_t message[256];swprintf_s(message,256,L"Scan PhysicalDrive%lu (%.2f GiB, %u bytes/sector) directly, read-only? Verify the device number and do not disconnect it during scanning.",(unsigned long)job->disk_number,(double)job->expected_size/1073741824.0,job->expected_sector);if(MessageBoxW(w,message,L"Confirm physical source",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES){free(job);job=NULL;return;}}int show_previews=visible;
/* Suppress preview requests during cleanup, including synchronous ListView notifications. */
visible=0;
if(!drain_lazy_for_scan(w)){
    visible=show_previews;free(job);job=NULL;
    SetWindowTextW(status,L"Previous preview tasks are still closing. Wait briefly and press SCAN again.");
    return;
}
free_results();if(show_previews){visible=1;SendMessageW(reveal,BM_SETCHECK,BST_CHECKED,0);set_thumbs();}SetWindowTextW(status,L"Scanning authorized source...");enable_scan(1);worker=CreateThread(NULL,0,stp_scan_thread,job,0,NULL);if(!worker){free(job);job=NULL;enable_scan(0);SetWindowTextW(status,L"Could not start worker.");}}
static int matches(const StpResult *r){return stp_review_match(r->score,review_threshold,r->video?2:r->pdf?3:r->document?r->document+3:r->media?1:0,ai_choice,type_choice);}
static int ai_filter_dirty;
static ULONGLONG ai_filter_tick;
static void refresh_filter(void){
    ai_filter_dirty=0;
    ai_choice=(int)SendMessageW(ai_filter,CB_GETCURSEL,0,0);type_choice=(int)SendMessageW(type_filter,CB_GETCURSEL,0,0);
    wchar_t t[32];GetWindowTextW(threshold,t,32);wchar_t *end=NULL;long n=wcstol(t,&end,10);if(!job&&end!=t&&!*end&&n>=1&&n<=99)review_threshold=n/100.0;
    stp_preview_show(&preview,NULL,visible);ListView_SetItemState(list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
    view_count=0;for(size_t i=0;i<result_count;i++)if(matches(results[i]))view_ids[view_count++]=i;
    ListView_SetItemCountEx(list,(int)view_count,0);displayed_count=view_count;set_thumbs();
}
static void flush_rows(void);
static int add_row(StpResult *r){
    if(result_count>=100000000u)return 0; /* Win32 virtual ListView documented limit. */
    if(result_count==result_capacity){size_t next=result_capacity?result_capacity*2:1024;if(next>100000000u)next=100000000u;void *p=realloc(results,next*sizeof(*results));if(!p)return 0;results=p;void *v=realloc(view_ids,next*sizeof(*view_ids));if(!v)return 0;view_ids=v;result_capacity=next;}
    size_t id=result_count++;results[id]=r;if(r->media)++media_count;if(matches(r)){view_ids[view_count++]=id;if(GetTickCount64()-last_flush>=120)flush_rows();}return 1;
}
static void flush_rows(void){if(list&&displayed_count!=view_count){size_t old=displayed_count;displayed_count=view_count;last_flush=GetTickCount64();ListView_SetItemCountEx(list,(int)view_count,LVSICF_NOINVALIDATEALL|LVSICF_NOSCROLL);if(view_count>old){ListView_RedrawItems(list,(int)old,(int)view_count-1);InvalidateRect(list,NULL,FALSE);}}}
static int replace_row(StpResult *old,StpResult *r){
    for(size_t i=result_count;i>0;i--)if(results[i-1]==old){
        int same=matches(old)==matches(r);int selected=preview.result==old;
        /* The row address is stable for the lifetime of this scan. A viewer may
           hold it while a provisional result is replaced. Preserve a usable
           provisional preview when classification/decoding did not produce one. */
        StpPreviewKey oldkey=result_key(old),newkey=result_key(r);
        if(!r->store)newkey.store=oldkey.store;
        if(!r->pixel_len&&old->pixel_len&&stp_preview_item_equal(oldkey,newkey)&&!wcscmp(old->path,r->path)){
            if(!r->store){r->store=old->store;stp_store_retain(r->store);}
            r->pixels=old->pixels;r->pixel_offset=old->pixel_offset;r->pixel_len=old->pixel_len;
        }
        int changed=!stp_preview_key_equal(result_key(old),result_key(r))||wcscmp(old->path,r->path)!=0;
        StpResult previous=*old;*old=*r;*r=previous;stp_result_free(r);
        stp_detached_refresh(old,!job&&!export_job&&!acquire_job);
        if(!same)refresh_filter();else{
            if(changed)for(unsigned slot=0;slot<STP_THUMB_SLOTS;slot++)if(thumb_cache.item[slot]==(int64_t)(i-1)){stp_thumb_forget(&thumb_cache,slot);break;}
            flush_rows();size_t lo=0,hi=view_count;while(lo<hi){size_t mid=lo+(hi-lo)/2;if(view_ids[mid]<i-1)lo=mid+1;else hi=mid;}
            if(lo<view_count&&view_ids[lo]==i-1)ListView_RedrawItems(list,(int)lo,(int)lo);
            if(selected)stp_preview_show(&preview,old,visible);
        }page_buttons();return 1;
    }return 0;
}
static void poll_lazy(void){
    int changed=0;
    for(unsigned i=0;i<STP_LAZY_LANES;i++){
        LazyLane *l=&lazy_lanes[i];if(!l->worker||WaitForSingleObject(l->worker,0)!=WAIT_OBJECT_0)continue;
        CloseHandle(l->worker);StpLazyPreview *t=l->task;StpResult *r=l->target;int open_after=l->open_after;memset(l,0,sizeof(*l));
        if(r&&r->preview_source==t->source&&r->store==t->store&&r->bytes==t->size&&stp_locator_equal(r->locator,t->locator)){
            if(t->ok&&t->source_verified){r->pixels=t->pixels;r->pixels.bgra=NULL;r->pixel_offset=t->offset;r->pixel_len=t->pixel_len;r->preview_state=2;if(r->video)r->video_best_ms=t->actual;}
            else r->preview_state=InterlockedCompareExchange(&t->cancel,0,0)?0:(i==STP_LAZY_VIDEO_BACKGROUND?4:3);
            if(preview.result==r)stp_preview_show(&preview,r,visible);
            if(t->ok&&open_after&&visible&&preview.result==r)stp_detached_preview(GetParent(list),r,0);
        }else if(r){if(r->preview_state==1)r->preview_state=0;stp_preview_audit(t->source,t->locator,t->size,"result_binding_rejected",0,0,NULL,NULL,t->offset);}
        stp_lazy_preview_dispose(t);changed=1;
    }
    if(changed){if(lazy_pending_open)request_lazy(lazy_pending_open,1,1);update_preview_from_selection();InvalidateRect(list,NULL,FALSE);}
}
static void open_detached(HWND w,StpResult *r){
    if(!visible||!r||r->document)return;
    if(r->video){
        stp_detached_close();stp_video_preview_close();
        if(!ds_video_play(w,r,NULL,SendMessageW(hardware_video_check,BM_GETCHECK,0,0)==BST_CHECKED,0))
            MessageBoxW(w,L"Video data is not available for playback. For this result, try recovery with Retain originals for export.",L"Playback",MB_OK|MB_ICONINFORMATION);
        return;
    }
    if(!r->pixel_len&&r->preview_source){request_lazy(r,1,1);stp_preview_show(&preview,r,visible);return;}
    if(r->pixel_len){stp_video_preview_close();stp_detached_preview(w,r,!job&&!export_job&&!acquire_job);}
}
static void layout_controls(HWND w,int width,int height){if(brand_header&&width>24)MoveWindow(brand_header,12,8,width-24,STP_BRAND_HEIGHT,TRUE);if(progress&&percent_label&&width>180){MoveWindow(progress,12,193+STP_HEADER_SHIFT,width-135,18,TRUE);MoveWindow(percent_label,width-113,190+STP_HEADER_SHIFT,101,24,TRUE);if(status)MoveWindow(status,12,216+STP_HEADER_SHIFT,width-24,22,TRUE);}if(!list||width<=24||height<=425+STP_HEADER_SHIFT)return;int top=410+STP_HEADER_SHIFT;int bottom_margin=12;int content_h=height-top-bottom_margin;int preview_w=width<980?280:330; if(preview_w>width/2) preview_w=width/2; int list_w=width-preview_w-36; if(list_w<360){list_w=360; preview_w=width-list_w-36;} MoveWindow(list,12,top,list_w,content_h,TRUE); MoveWindow(prev_page,24+list_w,242+STP_HEADER_SHIFT,84,25,TRUE);MoveWindow(next_page,114+list_w,242+STP_HEADER_SHIFT,84,25,TRUE);stp_preview_layout(&preview,24+list_w,top,preview_w,content_h);} 
static void begin_acquire(HWND w,int iso);
static int exportable(const StpResult *r){return r&&(r->original_len||(r->preview_source&&r->locator.kind&&r->bytes));}
static void begin_export(HWND w){
    if(job||export_job||acquire_job)return;
    HMENU menu=CreatePopupMenu();if(!menu)return;
    UINT selected=ListView_GetSelectedCount(list);
    AppendMenuW(menu,MF_STRING|(selected?0:MF_GRAYED),1,L"Selected results - original files");
    AppendMenuW(menu,MF_STRING|(selected?0:MF_GRAYED),2,L"Selected results - ISO container");
    AppendMenuW(menu,MF_STRING,3,L"All available results - original files");
    AppendMenuW(menu,MF_STRING,4,L"All available results - ISO container");
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_STRING|(physical_selected?0:MF_GRAYED),5,L"Entire physical disk - RAW / DD");
    AppendMenuW(menu,MF_STRING|(physical_selected?0:MF_GRAYED),6,L"Entire physical disk - ISO containing RAW");
    RECT rc;GetWindowRect(export_button,&rc);UINT m=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,rc.left,rc.bottom,0,w,NULL);DestroyMenu(menu);if(!m)return;
    if(m>=5){begin_acquire(w,m==6);return;}
    size_t count=0,missing=0;int only=m<=2;
    if(only){for(int i=-1;(i=ListView_GetNextItem(list,i,LVNI_SELECTED))>=0;){StpResult *r=item_result(i);if(exportable(r))count++;else missing++;}}
    else for(size_t i=0;i<result_count;i++)if(exportable(results[i]))count++;
    if(missing){MessageBoxW(w,L"At least one selected result has no readable locator or retained original. Nothing exported. Remove unavailable results from the selection.",L"Export evidence",MB_OK|MB_ICONWARNING);return;}
    if(!count){MessageBoxW(w,L"No exportable media in this session.",L"Export evidence",MB_OK|MB_ICONINFORMATION);return;}
    wchar_t notice[640];swprintf_s(notice,640,L"Export %llu %ls result(s) as %ls to the verified SESSION destination? No redaction is applied. Confirm lawful need. All available means across all filters; selected means only the current selection.",(unsigned long long)count,only?L"selected":L"available",m==2||m==4?L"ISO":L"original files");
    if(MessageBoxW(w,notice,L"Export evidence",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
    export_job=calloc(1,sizeof(*export_job));if(!export_job)return;export_job->window=w;export_job->iso=m==2||m==4;export_job->count=count;export_job->items=calloc(count,sizeof(*export_job->items));if(!export_job->items){free(export_job);export_job=NULL;return;}
    size_t k=0;if(only){for(int i=-1;(i=ListView_GetNextItem(list,i,LVNI_SELECTED))>=0;)export_job->items[k++]=item_result(i);}else for(size_t i=0;i<result_count;i++)if(exportable(results[i]))export_job->items[k++]=results[i];
    enable_scan(1);page_buttons();SetWindowTextW(status,L"Reading and verifying source bytes for export...");worker=CreateThread(NULL,0,stp_export_thread,export_job,0,NULL);if(!worker){free(export_job->items);free(export_job);export_job=NULL;enable_scan(0);page_buttons();}
}
static void begin_acquire(HWND w,int iso){
    if(job||export_job||acquire_job)return;if(!physical_selected){MessageBoxW(w,L"Select a physical disk first.",L"Acquire disk",MB_OK);return;}
    if(MessageBoxW(w,iso?L"Acquire the complete physical disk into an ISO container holding DISK.RAW, including unallocated sectors? This is not a filesystem-only copy or a bootable clone. ISO requires at least three times the disk size in free space (RAW, ISO, temporary data). The verified RAW is retained. Use a hardware write blocker and a separate authorized destination.":L"Acquire a complete read-only RAW image of the selected physical disk? This includes allocated and unallocated data. Only proceed with lawful authority and a separate destination with sufficient space. Use a hardware write blocker for forensic work.",L"Forensic acquisition",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
    acquire_job=calloc(1,sizeof(*acquire_job));if(!acquire_job)return;acquire_job->iso=iso;acquire_job->window=w;acquire_job->disk=selected_disk;acquire_job->size=selected_size;acquire_job->sector=selected_sector;GetWindowTextW(dest_edit,acquire_job->destination,STP_PATH);enable_scan(1);page_buttons();SetWindowTextW(status,L"Hashing source before disk acquisition...");worker=CreateThread(NULL,0,stp_acquire_thread,acquire_job,0,NULL);if(!worker){free(acquire_job);acquire_job=NULL;enable_scan(0);page_buttons();}
}
static void prepare_destination(HWND w){
    if(job||export_job||acquire_job||result_count||mobile_selected){MessageBoxW(w,L"Destination preparation is allowed only before scanning, without retained results.",L"Destination protection",MB_OK|MB_ICONWARNING);return;}
    if(!physical_selected||!selected_serial[0]){MessageBoxW(w,L"Select a separate physical evidence source with a readable serial number before preparing a destination.",L"Destination protection",MB_OK|MB_ICONWARNING);return;}
    uint64_t sizes[64]={0};unsigned sectors[64]={0};int raws[64]={0};UINT choice=disk_menu(w,format_button,1,sizes,sectors,raws);
    if(choice>=1000&&choice<1064){DWORD target=choice-1000;if(physical_selected&&target!=selected_disk&&selected_serial[0])stp_prepare_raw_disk(w,selected_disk,selected_size,selected_serial,target,sizes[target]);return;}
}
static void show_hex(HWND w){
    StpResult *r=item_result(ListView_GetNextItem(list,-1,LVNI_SELECTED));
    if(!r||!r->original_len||!r->hash[0]||r->pending){MessageBoxW(w,L"Select a verified item with retained original bytes. Enable Retain originals before scanning.",L"HEX",MB_OK);return;}
    stp_hex_open(w,r);
}
static LRESULT CALLBACK wndproc(HWND w,UINT m,WPARAM wp,LPARAM lp){switch(m){
case WM_CREATE:{font=(HFONT)GetStockObject(DEFAULT_GUI_FONT);brand_header=stp_brand_create(w,GetModuleHandleW(NULL));if(!brand_header)return -1;ctl(w,L"STATIC",L"Source (folder, RAW image, physical disk or mobile)",0,12,43,300,20,0);source_edit=ctl(w,L"EDIT",L"",WS_BORDER|ES_AUTOHSCROLL|ES_READONLY,12,64,408,25,0);src_button=ctl(w,L"BUTTON",L"Browse...",BS_PUSHBUTTON,428,64,100,25,ID_SOURCE);physical_button=ctl(w,L"BUTTON",L"Physical...",BS_PUSHBUTTON,532,64,100,25,ID_PHYSICAL);mobile_button=ctl(w,L"BUTTON",L"Mobile...",BS_PUSHBUTTON,640,64,100,25,ID_MOBILE);ctl(w,L"STATIC",L"MTP / PTP scan mode",0,750,43,210,20,0);mtp_mode=ctl(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,750,64,210,120,ID_MTP_MODE);SendMessageW(mtp_mode,CB_ADDSTRING,0,(LPARAM)L"MTP - Files");SendMessageW(mtp_mode,CB_ADDSTRING,0,(LPARAM)L"MTP - Files + Archives");SendMessageW(mtp_mode,CB_SETCURSEL,0,0);EnableWindow(mtp_mode,FALSE);ctl(w,L"STATIC",L"Report destination (different physical disk)",0,12,97,650,20,0);dest_edit=ctl(w,L"EDIT",L"",WS_BORDER|ES_AUTOHSCROLL|ES_READONLY,12,118,620,25,0);dst_button=ctl(w,L"BUTTON",L"Browse...",BS_PUSHBUTTON,640,118,100,25,ID_DEST);mode=ctl(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,12,156,280,150,ID_MODE);{
    const wchar_t *labels[STP_SCAN_MODE_COUNT]={L"Quick",L"Deep Scan",L"Deep Scan + Archives"};
    for(int row=0;row<STP_SCAN_MODE_COUNT;row++)SendMessageW(mode,CB_ADDSTRING,0,(LPARAM)labels[row]);
    SendMessageW(mode,CB_SETCURSEL,STP_SCAN_QUICK,0);
}ctl(w,L"STATIC",L"AI:",0,302,160,24,20,0);analysis_mode=ctl(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,328,156,222,140,ID_ANALYSIS_MODE);const wchar_t *ai_modes[]={L"Full AI (images + video)",L"Fast AI (images + keyframes)",L"Images Only AI",L"Recovery only (no AI)"};for(int i=0;i<4;i++)SendMessageW(analysis_mode,CB_ADDSTRING,0,(LPARAM)ai_modes[i]);SendMessageW(analysis_mode,CB_SETCURSEL,0,0);ctl(w,L"STATIC",L"Threshold %",0,558,160,80,20,0);threshold=ctl(w,L"EDIT",L"80",WS_BORDER|ES_NUMBER,640,156,44,25,ID_THRESHOLD);SendMessageW(threshold,EM_SETLIMITTEXT,2,0);start=ctl(w,L"BUTTON",L"SCAN",BS_PUSHBUTTON,700,156,80,25,ID_START);cancel=ctl(w,L"BUTTON",L"Cancel",BS_PUSHBUTTON,788,156,80,25,ID_CANCEL);ctl(w,L"BUTTON",L"About",BS_PUSHBUTTON,876,156,80,25,ID_ABOUT);progress=ctl(w,PROGRESS_CLASSW,L"",PBS_SMOOTH,12,193,625,18,0);percent_label=ctl(w,L"STATIC",L"0%",SS_RIGHT,645,190,95,24,0);SendMessageW(progress,PBM_SETRANGE32,0,100);status=ctl(w,L"STATIC",L"Ready. All media are listed; use AI and type filters.",0,12,216,728,22,0);reveal=ctl(w,L"BUTTON",L"Show sensitive previews",BS_AUTOCHECKBOX,12,242,205,25,ID_REVEAL);grid=ctl(w,L"BUTTON",L"Thumbnail grid",BS_AUTOCHECKBOX,232,242,170,25,ID_GRID);SendMessageW(grid,BM_SETCHECK,BST_CHECKED,0);gpu_check=ctl(w,L"BUTTON",L"GPU acceleration (DirectML)",BS_AUTOCHECKBOX,410,242,190,25,ID_GPU);prev_page=ctl(w,L"BUTTON",L"< Page",BS_PUSHBUTTON,740,242,84,25,ID_PREV_PAGE);next_page=ctl(w,L"BUTTON",L"Page >",BS_PUSHBUTTON,830,242,84,25,ID_NEXT_PAGE);retain_originals=ctl(w,L"BUTTON",L"Retain originals for export",BS_AUTOCHECKBOX,12,276,232,25,ID_RETAIN);SendMessageW(retain_originals,BM_SETCHECK,BST_UNCHECKED,0);export_button=ctl(w,L"BUTTON",L"Export evidence...",BS_PUSHBUTTON,250,276,140,25,ID_EXPORT);acquire_button=ctl(w,L"BUTTON",L"Acquire RAW...",BS_PUSHBUTTON,397,276,135,25,ID_ACQUIRE);format_button=ctl(w,L"BUTTON",L"Disk Manager...",BS_PUSHBUTTON,539,276,185,25,ID_FORMAT);ai_filter=ctl(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,12,310,225,140,ID_AI_FILTER);const wchar_t *af[]={L"All results",L"AI flagged (threshold)",L"Below threshold",L"Unclassified / errors"};for(int i=0;i<4;i++)SendMessageW(ai_filter,CB_ADDSTRING,0,(LPARAM)af[i]);SendMessageW(ai_filter,CB_SETCURSEL,0,0);type_filter=ctl(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,245,310,170,140,ID_TYPE_FILTER);const wchar_t *tf[]={L"All result types",L"Images",L"Videos",L"PDFs"};for(int i=0;i<4;i++)SendMessageW(type_filter,CB_ADDSTRING,0,(LPARAM)tf[i]);for(int i=1;i<STP_ART_COUNT;i++)SendMessageW(type_filter,CB_ADDSTRING,0,(LPARAM)stp_artifact_label(i));SendMessageW(type_filter,CB_SETDROPPEDWIDTH,240,0);SendMessageW(type_filter,CB_SETCURSEL,0,0);hex_button=ctl(w,L"BUTTON",L"HEX (read-only)",BS_PUSHBUTTON,423,310,140,25,ID_HEX);video_button=ctl(w,L"BUTTON",L"Open preview...",BS_PUSHBUTTON,570,310,128,25,ID_VIDEO);ctl(w,L"BUTTON",L"Select all",BS_PUSHBUTTON,704,310,80,25,ID_SELECT_ALL);selection_label=ctl(w,L"STATIC",L"0 selected",0,790,314,155,20,0);multicore_check=ctl(w,L"BUTTON",L"Multicore processing",BS_AUTOCHECKBOX,12,344,175,25,ID_MULTICORE);SendMessageW(multicore_check,BM_SETCHECK,BST_CHECKED,0);ctl(w,L"STATIC",L"CPU threads:",0,190,348,85,20,0);cpu_threads_combo=ctl(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,280,344,145,170,ID_CPU_THREADS);const wchar_t *ct[]={L"Automatic",L"1",L"2",L"4",L"8",L"16",L"32"};for(int i=0;i<7;i++)SendMessageW(cpu_threads_combo,CB_ADDSTRING,0,(LPARAM)ct[i]);SendMessageW(cpu_threads_combo,CB_SETCURSEL,0,0);priority_check=ctl(w,L"BUTTON",L"Prioritize thumbnails",BS_AUTOCHECKBOX,440,344,200,25,ID_PRIORITY);SendMessageW(priority_check,BM_SETCHECK,BST_CHECKED,0);hardware_video_check=ctl(w,L"BUTTON",L"Hardware video decoding",BS_AUTOCHECKBOX,650,344,225,25,ID_HW_VIDEO);skip_bad_check=ctl(w,L"BUTTON",L"Skip bad sectors",BS_AUTOCHECKBOX,12,378,175,25,ID_SKIP_BAD);ctl(w,L"STATIC",L"Read retries:",0,190,382,85,20,0);retry_combo=ctl(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST,280,378,80,110,ID_RETRIES);for(int k=0;k<=3;k++){wchar_t v[4];swprintf_s(v,4,L"%d",k);SendMessageW(retry_combo,CB_ADDSTRING,0,(LPARAM)v);}SendMessageW(retry_combo,CB_SETCURSEL,1,0);list=ctl(w,WC_LISTVIEWW,L"",WS_BORDER|LVS_REPORT|LVS_OWNERDATA|LVS_AUTOARRANGE|WS_TABSTOP|LVS_SHAREIMAGELISTS,12,277,440,300,0);ListView_SetUnicodeFormat(list,TRUE);ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_GRIDLINES|LVS_EX_DOUBLEBUFFER);const wchar_t *cols[]={L"Path / archive member",L"NSFW score",L"Status",L"Type"};int widths[]={320,95,140,70};for(int i=0;i<4;i++){LVCOLUMNW c={0};c.mask=LVCF_TEXT|LVCF_WIDTH;c.pszText=(wchar_t*)cols[i];c.cx=widths[i];ListView_InsertColumn(list,i,&c);}if(!stp_preview_init(&preview,w,font,GetModuleHandleW(NULL)))return -1;set_thumbs();SetTimer(w,DS_REFRESH_TIMER,120,NULL);ListView_SetView(list,LV_VIEW_ICON);ListView_SetIconSpacing(list,132,136);enable_scan(0);return 0;}
case WM_DRAWITEM:if(wp==STP_BRAND_ID&&lp){stp_brand_draw((const DRAWITEMSTRUCT*)lp);return TRUE;}break;
case STP_WM_LAZY_READY:poll_lazy();return 0;
case STP_WM_PLAYER_ERROR:if(visible)MessageBoxW(w,L"FFmpeg could not open this video. It may be incomplete, overwritten, or unsupported. If the header is intact, try disabling hardware video decoding.",L"Playback error",MB_OK|MB_ICONWARNING);return 0;
case WM_TIMER:if(wp==DS_REFRESH_TIMER){if(ai_filter_dirty&&GetTickCount64()-ai_filter_tick>=1000){refresh_filter();ai_filter_tick=GetTickCount64();}flush_rows();refresh_io();poll_lazy();return 0;}break;
case WM_SIZE: layout_controls(w,LOWORD(lp),HIWORD(lp)); return 0;
case WM_GETMINMAXINFO: ((MINMAXINFO*)lp)->ptMinTrackSize.x=980;((MINMAXINFO*)lp)->ptMinTrackSize.y=590+STP_HEADER_SHIFT;return 0;
case WM_NOTIFY:{LPNMHDR nh=(LPNMHDR)lp;if(!nh||nh->hwndFrom!=list)return 0;
    if(nh->code==LVN_GETDISPINFOW){NMLVDISPINFOW *d=(NMLVDISPINFOW*)lp;LVITEMW *it=&d->item;StpResult *r=item_result(it->iItem);
        if((it->mask&LVIF_TEXT)&&it->pszText&&it->cchTextMax>0){if(!r)it->pszText[0]=0;else if(it->iSubItem==0)wcsncpy_s(it->pszText,it->cchTextMax,r->path,_TRUNCATE);else if(it->iSubItem==1){if(r->score<0)wcsncpy_s(it->pszText,it->cchTextMax,L"--",_TRUNCATE);else swprintf_s(it->pszText,it->cchTextMax,L"%.1f%%",r->score*100);}else if(it->iSubItem==2)wcsncpy_s(it->pszText,it->cchTextMax,r->status,_TRUNCATE);else wcsncpy_s(it->pszText,it->cchTextMax,r->video?L"VIDEO":r->pdf?L"PDF":r->document?stp_artifact_label(r->document):r->media?L"IMAGE":L"ERROR",_TRUNCATE);}
        if(it->mask&LVIF_IMAGE)it->iImage=thumb_for_item(it->iItem);
        /* Do not set LVIF_DI_SETITEM: slot associations change as the user scrolls. */
    }else if(nh->code==LVN_KEYDOWN){NMLVKEYDOWN *key=(NMLVKEYDOWN*)lp;if(key->wVKey=='A'&&(GetKeyState(VK_CONTROL)&0x8000)){ListView_SetItemState(list,-1,LVIS_SELECTED,LVIS_SELECTED);update_preview_from_selection();}}else if(nh->code==NM_DBLCLK){NMITEMACTIVATE *a=(NMITEMACTIVATE*)lp;if(a->iItem>=0)open_detached(w,item_result(a->iItem));}else if(nh->code==LVN_ITEMCHANGED||nh->code==LVN_ODSTATECHANGED){update_preview_from_selection();}return 0;}
case WM_COMMAND:switch(LOWORD(wp)){case ID_GPU:case ID_HW_VIDEO:break;case ID_AI_FILTER:case ID_TYPE_FILTER:if(HIWORD(wp)==CBN_SELCHANGE)refresh_filter();break;case ID_THRESHOLD:if(HIWORD(wp)==EN_KILLFOCUS&&ai_filter&&list&&!job)refresh_filter();break;case ID_HEX:show_hex(w);break;case ID_SELECT_ALL:ListView_SetItemState(list,-1,LVIS_SELECTED,LVIS_SELECTED);update_preview_from_selection();break;case ID_VIDEO:open_detached(w,(StpResult*)preview.result);break;case ID_EXPORT:begin_export(w);break;case ID_ACQUIRE:begin_acquire(w,0);break;case ID_FORMAT:prepare_destination(w);break;case ID_PREV_PAGE:case ID_NEXT_PAGE:if(!job&&!export_job&&!acquire_job){if(!stp_preview_page(&preview,LOWORD(wp)==ID_PREV_PAGE?-1:1))MessageBoxW(w,L"Page unavailable or outside the document.",L"PDF preview",MB_OK|MB_ICONINFORMATION);page_buttons();}break;case ID_REVEAL:{visible=SendMessageW(reveal,BM_GETCHECK,0,0)==BST_CHECKED;if(visible&&MessageBoxW(w,L"Display sensitive thumbnails from this authorized examination? AI results may be incorrect. Do not share intimate material without lawful basis.",L"Sensitive previews",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES){visible=0;SendMessageW(reveal,BM_SETCHECK,BST_UNCHECKED,0);}if(!visible){abandon_lazy();stp_detached_close();stp_video_preview_close();}set_thumbs();break;}case ID_GRID:{grid_mode=SendMessageW(grid,BM_GETCHECK,0,0)==BST_CHECKED;ListView_SetView(list,grid_mode?LV_VIEW_ICON:LV_VIEW_DETAILS);set_thumbs();break;}case ID_MOBILE:choose_mobile_source(w);break;
case ID_PHYSICAL:choose_physical(w);break;
case ID_SOURCE:{HMENU menu=CreatePopupMenu();if(!menu)break;AppendMenuW(menu,MF_STRING,1,L"Folder...");AppendMenuW(menu,MF_STRING,2,L"RAW disk image...");RECT r;GetWindowRect(src_button,&r);UINT pick=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,r.left,r.bottom,0,w,NULL);DestroyMenu(menu);if(pick==1&&choose(w,source_edit))commit_source(STP_SOURCE_FOLDER);else if(pick==2&&choose_image(w,source_edit))commit_source(STP_SOURCE_RAW);break;}
case ID_MODE:case ID_MTP_MODE:if(HIWORD(wp)==CBN_SELCHANGE&&source_kind!=STP_SOURCE_NONE)SetWindowTextW(status,L"Source retained. Ready to scan.");break;
case ID_DEST:choose(w,dest_edit);break;case ID_START:begin(w);break;case ID_CANCEL:if(job)InterlockedExchange(&job->cancel,1);if(export_job)InterlockedExchange(&export_job->cancel,1);if(acquire_job)InterlockedExchange(&acquire_job->cancel,1);break;case ID_ABOUT:MessageBoxW(w,STP_DISPLAY_TITLE L"\nDeveloped by Bruno Maia Giordano\nGPL-3.0-or-later\nC17 / Win32 / ONNX Runtime / libarchive / WIC\nExperimental: virtual grid and rolling thumbnail cache, image and PDF previews from scanned bytes, including recovered candidates. Mobile MTP/PTP shared files only. Full AI samples every 3s; Fast AI samples video keyframes only (partial); Images Only AI skips video and PDF classification; Recovery only skips AI. Detached read-only previews; silent seekable video frames from retained originals; ADB not supported. See README.md and PRIVACY.md.",L"About",MB_OK);break;}return 0;
case STP_WM_RESULT:return lp?add_row((StpResult*)lp):0;
case STP_WM_AI_RESULT:if(wp&&lp){StpResult *r=(StpResult*)wp;const StpAsyncScore *a=(const StpAsyncScore*)lp;int before=matches(r);r->score=a->score;r->frames=a->frames;wcscpy_s(r->status,64,a->score<0?(a->rc<0?L"AI inference error":L"AI unclassified"):a->score>=review_threshold?(a->rc==2?L"AI flagged (partial)":L"AI flagged"):(a->rc==2?L"Below threshold (partial)":L"Below threshold"));if(before!=matches(r))ai_filter_dirty=1;else InvalidateRect(list,NULL,FALSE);}return 0;
case STP_WM_RESULT_UPDATE:return lp&&wp?replace_row((StpResult*)wp,(StpResult*)lp):0;
case STP_WM_FOLDER_PROGRESS:if(job&&!job->image_source&&!job->mobile){
    uint64_t done=(uint64_t)wp,total=(uint64_t)lp;wchar_t label[32],msg[400];
    if(current_scan_phase==1){set_percent(0);SetWindowTextW(percent_label,L"Counting");swprintf_s(msg,400,L"Counting source files: %llu | %.250ls",(unsigned long long)done,job->source);}
    else {int pct=stp_progress_millipercent(done,total);scan_fraction=(double)pct/100000.0;SendMessageW(progress,PBM_SETRANGE32,0,100000);SendMessageW(progress,PBM_SETPOS,pct,0);swprintf_s(label,32,L"%.3f%% files",(double)pct/1000.0);SetWindowTextW(percent_label,label);swprintf_s(msg,400,L"Source files examined: %llu / %llu | %.220ls",(unsigned long long)done,(unsigned long long)total,job->source);}
    SetWindowTextW(status,msg);
}return 0;
case STP_WM_SCAN_PERCENT:if(job&&!job->signature_only){
    if(lp){scan_fraction=(double)wp/100000.0;wchar_t label[32];SendMessageW(progress,PBM_SETRANGE32,0,100000);SendMessageW(progress,PBM_SETPOS,wp,0);swprintf_s(label,32,job->metadata_only?L"%.3f%%":L"%.3f%% est.",(double)wp/1000.0);SetWindowTextW(percent_label,label);}
    else set_percent((int)wp);
    }return 0;
case STP_WM_SCAN_PHASE:if(job){current_scan_phase=(unsigned)wp;set_discovery_marquee(0);SetWindowTextW(status,wp==1?L"Counting entries (no media decoding; preparing progress total)...":wp==2?L"Analyzing files and media...":wp==3?L"Scanning unallocated blocks...":wp==11?L"Discovery finished; independent AI queue draining...":wp==4?L"Checking report and integrity...":wp==5?(job->catalog_only?L"Listing by extension; thumbnails loaded separately...":job->corruption_only?L"Checking headers and supported structures...":job->metadata_only?L"Checking candidate headers...":L"Discovering files; listing candidates and previews..."):wp==8?L"Reading catalog candidates...":wp==9?L"Checking file structures (not full integrity)...":wp==10?L"Listing extension candidates...":wp==6?L"Raw partition signatures (metadata unavailable)...":wp==7?L"Scanning disk signatures (byte progress)...":L"Scanning authorized source...");}return 0;
case STP_WM_BAD_SECTOR:if(job){bad_sectors=(uint64_t)wp;wchar_t b[160];swprintf_s(b,160,L"Bad sectors skipped: %llu (see CSV for offsets)",(unsigned long long)bad_sectors);SetWindowTextW(status,b);}return 0;
case STP_WM_SCAN_IO:if(job){scan_device_bytes=(uint64_t)wp;scan_recognized=(uint64_t)lp;}return 0;
case STP_WM_SCAN_ACTIVITY:if(job){telemetry_entries=(uint64_t)wp;telemetry_tsk=(uint64_t)lp;}if(job&&current_scan_phase==7){
    uint64_t done=(uint64_t)wp,total=(uint64_t)lp;
    double pct=total?(double)done*100.0/(double)total:0.0;if(pct>=99.999)pct=99.999;scan_fraction=pct/100.0;
    SendMessageW(progress,PBM_SETRANGE32,0,100000);SendMessageW(progress,PBM_SETPOS,(WPARAM)(pct*1000),0);
    wchar_t label[32];swprintf_s(label,32,L"%.3f%%",pct);SetWindowTextW(percent_label,label);
    /* timer owns the source I/O status; do not overwrite throughput */
}return 0;
case STP_WM_PROGRESS:if(job&&(job->image_source||job->mobile)&&current_scan_phase!=7&&current_scan_phase!=5&&current_scan_phase!=6&&!(job&&job->image_source&&!job->signature_only&&current_scan_phase==3)){wchar_t b[160];swprintf_s(b,160,L"Processed: %llu | Flagged: %llu | Select a row to update the preview pane.",(unsigned long long)wp,(unsigned long long)lp);SetWindowTextW(status,b);}return 0;
case STP_WM_DONE:{if(ai_filter_dirty)refresh_filter();for(size_t i=0;i<result_count;i++)if(results[i]->pending){wcscpy_s(results[i]->status,64,L"Unverified preview - not exportable");}flush_rows();InvalidateRect(list,NULL,FALSE);if(preview.result)stp_preview_show(&preview,preview.result,visible);StpDone *d=(void*)lp;if(worker){WaitForSingleObject(worker,INFINITE);CloseHandle(worker);worker=NULL;}free(job);job=NULL;enable_scan(0);for(size_t i=0;i<result_count;i++)stp_detached_refresh(results[i],1);page_buttons();if(d){if(d->metadata_only){if(d->success)set_percent(100);SetWindowTextW(percent_label,d->success?L"100% files":d->partial?L"Partial":L"Incomplete");}else if(d->success)set_percent(100);else SetWindowTextW(percent_label,L"Incomplete");wchar_t b[650];swprintf_s(b,650,L"%ls\nProcessed: %llu | Flagged: %llu | Skipped: %llu | Errors/partial: %llu | Bad sectors: %llu\nQuick AI scored: %llu | Quick AI unclassified: %llu",d->message,d->scanned,d->flagged,d->skipped,d->errors,d->bad_sectors,d->quick_scored,d->quick_unclassified);SetWindowTextW(status,d->message);MessageBoxW(w,b,L"Scan summary",MB_OK|(d->success?MB_ICONINFORMATION:MB_ICONWARNING));free(d);}return 0;}
case STP_WM_EXPORT_PROGRESS:{wchar_t b[128];unsigned long long done=(unsigned long long)wp,total=(unsigned long long)lp;if(total){int pct=(int)((long double)done*100.0L/total);set_percent(pct>99?99:pct);}swprintf_s(b,128,L"Writing evidence: %llu / %llu (verification follows)",done,total);SetWindowTextW(status,b);return 0;}
case STP_WM_EXPORT_DONE:if(worker){WaitForSingleObject(worker,INFINITE);CloseHandle(worker);worker=NULL;}if(export_job){free(export_job->items);free(export_job);export_job=NULL;}free(acquire_job);acquire_job=NULL;enable_scan(0);if(wp)set_percent(100);else SetWindowTextW(percent_label,L"Incomplete");page_buttons();SetWindowTextW(status,wp?L"Export verified. SHA-256 records saved.":L"Export failed or cancelled. Any output without verification marker is incomplete/unverified.");MessageBoxW(w,wp?L"Evidence exported and verified on the selected destination.":L"Export failed or cancelled. Do not treat any remaining files as verified evidence.",L"Evidence export",MB_OK|(wp?MB_ICONINFORMATION:MB_ICONWARNING));return 0;
case WM_CLOSE:if(export_job||acquire_job){if(export_job)InterlockedExchange(&export_job->cancel,1);if(acquire_job)InterlockedExchange(&acquire_job->cancel,1);SetWindowTextW(status,L"Cancelling export; close again after it finishes.");return 0;}if(job){InterlockedExchange(&job->cancel,1);SetWindowTextW(status,L"Cancelling; close again after worker finishes.");return 0;}DestroyWindow(w);return 0;
case WM_DESTROY:KillTimer(w,DS_REFRESH_TIMER);stp_brand_destroy();free_results();for(unsigned i=0;i<STP_LAZY_LANES;i++){LazyLane *l=&lazy_lanes[i];if(l->worker&&WaitForSingleObject(l->worker,0)==WAIT_OBJECT_0){CloseHandle(l->worker);stp_lazy_preview_dispose(l->task);memset(l,0,sizeof(*l));}}if(list){HIMAGELIST old=ListView_SetImageList(list,NULL,LVSIL_NORMAL);if(old)ImageList_Destroy(old);}PostQuitMessage(0);return 0;}return DefWindowProcW(w,m,wp,lp);} 
int WINAPI wWinMain(HINSTANCE h,HINSTANCE prev,PWSTR cmd,int show){(void)prev;(void)cmd;SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_APPLICATION_DIR);HRESULT co=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);FPDF_InitLibrary();INITCOMMONCONTROLSEX cc={sizeof(cc),ICC_LISTVIEW_CLASSES|ICC_PROGRESS_CLASS|ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&cc);WNDCLASSW c={0};c.lpfnWndProc=wndproc;c.hInstance=h;c.lpszClassName=L"STPMain";c.hCursor=LoadCursorW(NULL,IDC_ARROW);c.hIcon=LoadIconW(h,MAKEINTRESOURCEW(IDI_DS_APP));c.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);if(!RegisterClassW(&c)){FPDF_DestroyLibrary();if(SUCCEEDED(co))CoUninitialize();return 1;}HWND w=CreateWindowW(c.lpszClassName,STP_DISPLAY_TITLE L" - Portable experimental",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1040,680+STP_HEADER_SHIFT,NULL,NULL,h,NULL);if(!w){FPDF_DestroyLibrary();if(SUCCEEDED(co))CoUninitialize();return 1;}SendMessageW(w,WM_SETICON,ICON_BIG,(LPARAM)LoadImageW(h,MAKEINTRESOURCEW(IDI_DS_APP),IMAGE_ICON,GetSystemMetrics(SM_CXICON),GetSystemMetrics(SM_CYICON),LR_SHARED));SendMessageW(w,WM_SETICON,ICON_SMALL,(LPARAM)LoadImageW(h,MAKEINTRESOURCEW(IDI_DS_APP),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));ShowWindow(w,show);MSG msg;while(GetMessageW(&msg,NULL,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}FPDF_DestroyLibrary();if(SUCCEEDED(co))CoUninitialize();return 0;}
