/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_PDF_SCAN_H
#define STP_PDF_SCAN_H
#include "ai.h"
#include "preview_data.h"
int stp_pdf_magic(const BYTE *b,size_t n);
int stp_pdf_score(StpAI *ai,const BYTE *bytes,size_t len,double *score,unsigned *frames,StpPixels *best,volatile LONG *cancel);
int stp_pdf_render_page(const BYTE *bytes,size_t len,unsigned page,StpPixels *out);
#endif
