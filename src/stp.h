/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_H
#define STP_H
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#include <wchar.h>
#include "mobile.h"
#include "preview_data.h"
#include "preview_store.h"
#include "carve.h"
#include "disk_map.h"
#define STP_PATH 32768
#define STP_MAX_BYTES (64u * 1024u * 1024u)
#define STP_WM_RESULT (WM_APP+1)
#define STP_WM_DONE (WM_APP+2)
#define STP_WM_PROGRESS (WM_APP+3)
#include "stp_version.h"
#define STP_WM_EXPORT_DONE (WM_APP+4)
#define STP_WM_EXPORT_PROGRESS (WM_APP+5)
#define STP_WM_SCAN_PERCENT (WM_APP+6)
#define STP_WM_SCAN_PHASE (WM_APP+7)
#define STP_WM_SCAN_ACTIVITY (WM_APP+8)
#define STP_WM_SCAN_IO (WM_APP+9)
#define STP_WM_RESULT_UPDATE (WM_APP+10)
#define STP_WM_BAD_SECTOR (WM_APP+11)
#define STP_WM_PLAYER_ERROR (WM_APP+12)
#define STP_WM_AI_RESULT (WM_APP+14)
#define STP_WM_FOLDER_PROGRESS (WM_APP+15)
typedef struct { double score; unsigned frames; int rc; } StpAsyncScore;
typedef struct StpPreviewSource StpPreviewSource;
#include "preview_identity.h"
/* kind: 1 still image, 2 video, 3 document (metadata only). A locator is not evidence of intact bytes. */
typedef struct { HWND window; wchar_t source[STP_PATH], destination[STP_PATH], model[STP_PATH]; int ultra, image_source, signature_only, physical, mobile, retain_originals, analysis_mode, use_gpu, hardware_video, multicore, cpu_threads, prioritize_previews, skip_bad, read_retries, fast_metadata, metadata_only, corruption_only, catalog_only, allocated_only, extension_only; StpMobileSource mobile_source; DWORD disk_number; uint64_t expected_size; unsigned expected_sector; double threshold; volatile LONG cancel; volatile LONG io_active; volatile LONG64 io_offset,io_started,io_bytes,io_calls,io_ticks,metadata_skipped,quick_scored,quick_flagged,ai_queued,ai_finished; volatile LONG metadata_work; volatile LONG64 disk_size,raw_position; } StpJob;
typedef struct { wchar_t *path; double score; wchar_t status[64]; char hash[65]; size_t bytes; unsigned frames; int pdf,video,media,pending,document; /* nonzero: STP_ART_* category */ int64_t video_best_ms,video_duration_ms; int video_estimated_time; StpPixels pixels; StpStore *store; uint64_t pixel_offset,pdf_offset; size_t pixel_len,pdf_len; uint64_t original_offset,original_len; char extension[8]; StpPreviewSource *preview_source; StpFileLocator locator; int preview_state; } StpResult;
void stp_result_free(StpResult *r);
int stp_result_pixels(const StpResult *r,StpPixels *out);
typedef struct { int success,partial,metadata_only; unsigned long long scanned, flagged, skipped, errors, bad_sectors, quick_scored, quick_unclassified; wchar_t message[256]; } StpDone;
int stp_disk_guard(HANDLE source, HANDLE dest, wchar_t *src, wchar_t *dst);
int stp_physical_guard(HANDLE source, HANDLE dest, wchar_t *dst);
int stp_mobile_destination(HANDLE dest,wchar_t *dst);
int stp_open_folder(const wchar_t *path, HANDLE *out);
int stp_sha256(const void *data, size_t len, char hex[65]);
int stp_hash_handle(HANDLE file, char hex[65]);
int stp_hash_reader(StpReadAt read_at,void *ctx,uint64_t size,volatile LONG *cancel,char hex[65]);
int stp_exe_path(wchar_t *out, const wchar_t *relative);
DWORD WINAPI stp_scan_thread(void *arg);
#endif
