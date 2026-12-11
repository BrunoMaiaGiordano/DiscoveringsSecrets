/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DS_DISK_MANAGER_H
#define DS_DISK_MANAGER_H
#include "stp.h"
int stp_disk_details(HANDLE h,wchar_t *out,size_t cap,int *raw);
int stp_disk_serial(HANDLE h,wchar_t out[128]);
void stp_prepare_raw_disk(HWND owner,DWORD source,uint64_t source_size,const wchar_t *source_serial,DWORD target,uint64_t target_size);
#endif
