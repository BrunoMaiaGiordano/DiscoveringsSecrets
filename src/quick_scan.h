/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_QUICK_SCAN_H
#define STP_QUICK_SCAN_H
#include <stddef.h>
#include <math.h>
static inline int stp_quick_score_valid(int rc,unsigned frames,double score){return rc>0&&frames&&isfinite(score)&&score>=0&&score<=1;}
const char *stp_quick_format(const unsigned char *b,size_t n);
int stp_quick_matches(const char *ext,const char *format);
#endif
