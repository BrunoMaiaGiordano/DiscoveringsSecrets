/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_CORRUPTION_H
#define STP_CORRUPTION_H
#include "carve.h"
typedef enum { STP_CHECK_UNSUPPORTED, STP_CHECK_PLAUSIBLE, STP_CHECK_SUSPECT, STP_CHECK_READ_ERROR } StpCheck;
/* Bounded structural triage, not a content checksum or decoder. ext excludes dot. */
StpCheck stp_check_structure(const char *ext, uint64_t size, StpReadAt read, void *ctx);
#endif
