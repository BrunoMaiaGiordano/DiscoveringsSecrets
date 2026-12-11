/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_CARVE_H
#define STP_CARVE_H
#include <stddef.h>
#include <stdint.h>
typedef int (*StpReadAt)(void *, uint64_t, unsigned char *, size_t);
typedef int (*StpCarved)(void *, uint64_t, const unsigned char *, size_t, const char *);
typedef int (*StpStop)(void *);
/* Contiguous, explicitly bounded range. Returns 1 complete, 0 read/allocation error, 2 cancelled. */
int stp_carve_range(uint64_t start, uint64_t length, int archives, StpReadAt read_at, StpCarved found, StpStop stop, void *ctx);
typedef void (*StpCarveProgress)(void *,uint64_t,uint64_t);
/* Stream callback: 1 handled, 2 rejected candidate (continue searching), 0 stop. */
typedef int (*StpCarvedRange)(void *,uint64_t,uint64_t,const char *);
int stp_carve_range_stream(uint64_t start,uint64_t length,int archives,StpReadAt read_at,StpCarved found,StpCarvedRange stream,StpStop stop,void *ctx,StpCarveProgress progress);
typedef int (*StpCarveGap)(void *,uint64_t *,uint64_t *);
int stp_carve_range_resilient(uint64_t start,uint64_t length,int archives,StpReadAt read_at,StpCarved found,StpCarvedRange stream,StpStop stop,void *ctx,StpCarveProgress progress,StpCarveGap gap);
int stp_carve_range_progress(uint64_t start,uint64_t length,int archives,StpReadAt read_at,StpCarved found,StpStop stop,void *ctx,StpCarveProgress progress);
#endif
