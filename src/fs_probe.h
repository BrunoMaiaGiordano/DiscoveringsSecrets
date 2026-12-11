/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_FS_PROBE_H
#define STP_FS_PROBE_H
#include "carve.h"
typedef enum {STP_FS_UNKNOWN,STP_FS_UDF,STP_FS_REFS,STP_FS_XFS,STP_FS_F2FS,STP_FS_BTRFS,STP_FS_ZFS} StpFsKind;
/* Best-effort signature only, never proof of filesystem integrity. Relative reader. */
StpFsKind stp_fs_probe(StpReadAt read,void *ctx,uint64_t size);
const char *stp_fs_kind_name(StpFsKind kind);
#endif
