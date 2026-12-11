/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_DISK_READER_H
#define STP_DISK_READER_H
#include "stp.h"
#include "read_plan.h"
#define STP_DISK_WINDOW (16u*1024u*1024u)
typedef struct StpAhead StpAhead;
typedef struct {
    HANDLE handle; /* borrowed; caller owns handle */
    uint64_t size, device_bytes;
    StpReadSlot slots[STP_META_SLOTS];
    unsigned sector;
    BYTE *cache;
    int physical, owns_handle;
    StpAhead *ahead;
    StpJob *telemetry; /* optional, scan-thread-owned I/O, atomic UI snapshots */
    int skip_bad; unsigned retries;
    uint64_t last_bad, bad_count; int bad_valid;
    uint64_t *bad_offsets; size_t bad_cap;
    void (*bad_report)(void *,uint64_t,unsigned,DWORD); void *bad_ctx;
} StpReader;
enum { STP_BLOCK_IMAGE=0, STP_BLOCK_DISK=1, STP_BLOCK_VOLUME=2 };
int stp_open_physical(DWORD number,HANDLE *out);
int stp_open_volume(const wchar_t *root,HANDLE *out);
int stp_block_info(HANDLE h,int kind,uint64_t *size,unsigned *sector,DWORD *number,uint64_t *offset);
int stp_block_guard(HANDLE source,int kind,HANDLE dest,wchar_t *dst);
int stp_physical_info(HANDLE h,uint64_t *size,unsigned *sector,DWORD *number);
int stp_reader_init(StpReader *r,HANDLE h,int physical);
int stp_reader_init_independent(StpReader *r,HANDLE h,int physical);
void stp_reader_ahead_begin(StpReader *r,uint64_t start,uint64_t length);
void stp_reader_ahead_end(StpReader *r);
void stp_reader_reset(StpReader *r);
void stp_reader_close(StpReader *r);
int stp_reader_read(StpReader *r,uint64_t off,void *data,size_t len);
int stp_reader_has_bad(const StpReader *r,uint64_t off,uint64_t len);
#endif
