/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_IMAGE_DECODE_H
#define STP_IMAGE_DECODE_H
#include "preview_data.h"
int stp_image_decode_fallback(const unsigned char *data,size_t len,StpPixels *out);
#endif
