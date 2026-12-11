/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_ISO_PACK_H
#define STP_ISO_PACK_H
#include <archive.h>
#include <stdint.h>
#include <stddef.h>
typedef int (*StpIsoRead)(void *,uint64_t,unsigned char *,size_t);
int stp_iso_entry(struct archive *a,const char *name,uint64_t size,StpIsoRead read_at,void *ctx);
int stp_iso_compare(struct archive *a,uint64_t size,StpIsoRead read_at,void *ctx);
#endif
