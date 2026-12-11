/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_EVIDENCE_H
#define STP_EVIDENCE_H
#include "stp.h"
/* Export operates only on the validated session cache, not source paths. */
typedef struct { HWND window; StpResult **items; size_t count; int iso; volatile LONG cancel; } StpExport;
DWORD WINAPI stp_export_thread(void *arg);
#endif
