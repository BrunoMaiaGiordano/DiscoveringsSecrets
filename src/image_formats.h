/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_IMAGE_FORMATS_H
#define STP_IMAGE_FORMATS_H
#include <stddef.h>
/* Header recognition, not proof of valid content. TIFF RAW subtype may need full file. */
const char *stp_image_format(const unsigned char *p,size_t n);
#endif
