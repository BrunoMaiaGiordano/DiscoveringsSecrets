/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_THUMB_CACHE_H
#define STP_THUMB_CACHE_H
#include <stdint.h>
#define STP_THUMB_SLOTS 512
/* Slots are 0-based internally; image-list index 0 is the placeholder. */
typedef struct { int64_t item[STP_THUMB_SLOTS]; unsigned order[STP_THUMB_SLOTS]; unsigned count; } StpThumbCache;
void stp_thumb_reset(StpThumbCache *c);
unsigned stp_thumb_slot(StpThumbCache *c,int64_t item,int *hit);
void stp_thumb_forget(StpThumbCache *c,unsigned slot);
#endif
