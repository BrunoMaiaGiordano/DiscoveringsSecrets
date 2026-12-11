/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_DISK_MAP_H
#define STP_DISK_MAP_H
#include <stdint.h>
#define STP_MAP_CELLS 256u
enum {STP_MAP_META=1,STP_MAP_RAW=2,STP_MAP_OMIT=4,STP_MAP_ERROR=8};
static inline int stp_map_span(uint64_t size,uint64_t off,uint64_t len,unsigned *first,unsigned *last){
    if(!size||!len||off>=size||len>size-off)return 0;
    uint64_t width=size/STP_MAP_CELLS+(size%STP_MAP_CELLS!=0);
    *first=(unsigned)(off/width);*last=(unsigned)((off+len-1)/width);return 1;
}
#endif
