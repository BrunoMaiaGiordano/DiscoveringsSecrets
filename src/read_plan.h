/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_READ_PLAN_H
#define STP_READ_PLAN_H
#include <stdint.h>
#include <stddef.h>
/* Plan a single aligned, bounded window containing the next requested byte. */
int stp_read_plan(uint64_t size, unsigned sector, size_t window, uint64_t offset,
                  uint64_t *base, size_t *length, size_t *skip);
/* Fixed-size metadata cache, selected with LRU; bulk reads bypass it. */
#define STP_META_WINDOW (64u*1024u)
#define STP_META_SLOTS 512u
/* First known unreadable sector overlapping a bounded request. Sorted offsets. */
int stp_known_bad(const uint64_t *offsets,size_t count,unsigned sector,uint64_t off,uint64_t len,uint64_t *bad);
typedef struct { uint64_t base, stamp; size_t len; } StpReadSlot;
unsigned stp_read_slot(StpReadSlot slots[STP_META_SLOTS],uint64_t base,int *hit);
#endif
