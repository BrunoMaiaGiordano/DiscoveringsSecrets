/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_DISCOVERY_POLICY_H
#define STP_DISCOVERY_POLICY_H
#include "metadata_filter.h"
/* Discovery does not wait for AI. Archive traversal and explicit retained evidence retain the legacy path. */
static inline int stp_defer_discovery(int disk,int quick,int archives,int signatures,int analysis,int retain){
    (void)analysis;
    return disk && !quick && !archives && !signatures && !retain;
}
static inline int stp_deferred_media_kind(const char *ext){
    return stp_image_extension(ext)?1:stp_video_extension(ext)?2:0;
}
#endif
