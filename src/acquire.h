/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_ACQUIRE_H
#define STP_ACQUIRE_H
#include "stp.h"
typedef struct {HWND window;DWORD disk;uint64_t size;unsigned sector;int iso;wchar_t destination[STP_PATH];volatile LONG cancel;} StpAcquire;
DWORD WINAPI stp_acquire_thread(void *arg);
/* Only opens the native interactive Windows format dialog for a verified removable target. */
int stp_prepare_destination(HWND owner,const wchar_t *source,int physical,DWORD disk,const wchar_t *destination);
#endif
