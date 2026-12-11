/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_PREVIEW_STORE_H
#define STP_PREVIEW_STORE_H
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
typedef struct StpStore StpStore;
StpStore *stp_store_open(const wchar_t *path);
void stp_store_retain(StpStore *s);
void stp_store_release(StpStore *s);
int stp_store_append(StpStore *s,const void *data,size_t n,uint64_t *offset);
int stp_store_append_preview(StpStore *s,const void *data,size_t n,uint64_t *offset);
int stp_store_read(StpStore *s,uint64_t offset,void *data,size_t n);
int stp_store_parent(StpStore *s,wchar_t *out,size_t cap);
#endif
