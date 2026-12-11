/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_CORE_H
#define STP_CORE_H
#include <stddef.h>
double stp_nsfw_score(float normal, float nsfw);
/* UTF-8 CSV field, spreadsheet-formula mitigation; returns bytes excluding NUL, 0 on insufficient capacity. */
size_t stp_csv_field(const char *in, char *out, size_t cap);
int stp_archive_budget(size_t used, size_t next, size_t limit);
/* Types: 0 unknown/error, 1 image, 2 video, 3 PDF; AI: 0 all, 1 flagged, 2 below, 3 unclassified. */
int stp_review_match(double score,double threshold,int type,int ai_filter,int type_filter);
#endif
