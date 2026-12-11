/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_BRAND_H
#define STP_BRAND_H
#include <windows.h>
#define STP_BRAND_ID 2010
#define STP_BRAND_HEIGHT 108
#define STP_HEADER_SHIFT 86
HWND stp_brand_create(HWND parent, HINSTANCE instance);
void stp_brand_draw(const DRAWITEMSTRUCT *item);
void stp_brand_destroy(void);
#endif
