/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_DEEP_H
#define STP_DEEP_H
#include "stp.h"
#include "disk_reader.h"
#include "lazy_preview.h"
int stp_deep_preview(StpLazyPreview *task);
void stp_deep_preview_context_close(void *context);
/* Private playback stream, owned exclusively by the FFmpeg worker. */
typedef struct StpPlaybackReader StpPlaybackReader;
StpPlaybackReader *stp_playback_reader_open(StpPreviewSource *source, StpFileLocator locator, uint64_t size, volatile LONG *cancel);
int stp_playback_reader_read(StpPlaybackReader *r,uint64_t off,unsigned char *buf,size_t n);
void stp_playback_reader_close(StpPlaybackReader *r);
typedef struct {
    void *ctx;
    int ultra;
    int (*stop)(void *);
    int (*accept)(void *, const BYTE *, size_t);
    void (*file)(void *, const wchar_t *, const BYTE *, size_t);
    void (*error)(void *, const wchar_t *, const char *);
    void (*video)(void *,const wchar_t *,StpReadAt,void *,uint64_t,const char *);
    void (*progress)(void *,uint64_t,uint64_t);
    void (*phase)(void *,unsigned);
    void (*activity)(void *,uint64_t entries,uint64_t read_bytes,uint64_t device_bytes,uint64_t recognized);
    void (*coverage_note)(void *,const wchar_t *,const char *);
    void (*large)(void *,const wchar_t *,StpReadAt,void *,uint64_t,const BYTE *,size_t);
    int fast_metadata;
    int metadata_only, catalog_only, alterations;
    void (*inspect)(void *,const wchar_t *,const char *,StpReadAt,void *,uint64_t,const StpFileLocator *);
    /* Quick scan coverage, separately from file-selection policy. */
    void (*region)(void *,uint64_t offset,uint64_t length,int state,uint64_t entries);
    int allocated_only, extension_only;
    void (*map_range)(void *,uint64_t,uint64_t,unsigned);
    /* Optional lightweight publication; no borrowed handle escapes callback. */
    void (*discover)(void *,const wchar_t *,const char *,uint64_t,const StpFileLocator *);
    /* Informational report row; does not change coverage or publish a media item. */
    void (*diagnostic)(void *,const wchar_t *,const char *);
    /* Named document metadata only; never called by the raw carver. */
    void (*document)(void *,const wchar_t *,const char *,StpReadAt,void *,uint64_t,const StpFileLocator *);
} StpDeep;
/* Borrowed reader for a RAW file or a physical disk; no path reopening. */
int stp_deep_scan(StpReader *reader, const wchar_t *source, const StpDeep *callbacks);
int stp_raw_scan(StpReader *reader, const wchar_t *source, const StpDeep *callbacks);
#endif
