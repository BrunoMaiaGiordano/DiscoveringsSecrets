/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_EXPORT_PATH_H
#define STP_EXPORT_PATH_H
#include <stddef.h>
#include <wchar.h>
/* Caller frees result. Returns a relative slash-separated path, never a device path. */
wchar_t *stp_export_path(const wchar_t *source);
/* Compact, collision-free within one export; original path remains in manifest. */
wchar_t *stp_export_flat_path(const wchar_t *source,int kind,size_t index);
#endif
