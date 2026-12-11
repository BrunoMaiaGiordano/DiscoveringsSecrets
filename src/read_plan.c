/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "read_plan.h"
int stp_read_plan(uint64_t size,unsigned sector,size_t window,uint64_t offset,
                  uint64_t *base,size_t *length,size_t *skip){
    if(!base||!length||!skip||!sector||!window||window%sector||size%sector||offset>=size)return 0;
    *base=offset-offset%window;
    uint64_t remain=size-*base;
    *length=remain<window?(size_t)remain:window;
    *skip=(size_t)(offset-*base);
    return *skip<*length;
}

unsigned stp_read_slot(StpReadSlot slots[STP_META_SLOTS],uint64_t base,int *hit){
    unsigned oldest=0,chosen=0;uint64_t newest=0;*hit=0;
    for(unsigned i=0;i<STP_META_SLOTS;i++){
        if(slots[i].stamp>newest)newest=slots[i].stamp;
        if(slots[i].stamp<slots[oldest].stamp)oldest=i;
        if(slots[i].len&&slots[i].base==base){chosen=i;*hit=1;}
    }
    if(!*hit)chosen=oldest;
    if(newest==UINT64_MAX){for(unsigned i=0;i<STP_META_SLOTS;i++)slots[i].stamp=0;newest=0;}
    slots[chosen].stamp=newest+1;
    if(!*hit)slots[chosen].len=0;
    return chosen;
}

int stp_known_bad(const uint64_t *offsets,size_t count,unsigned sector,uint64_t off,uint64_t len,uint64_t *bad){
    if(!len||!sector||len>UINT64_MAX-off||!count||!offsets)return 0;
    uint64_t base=off-off%sector;size_t lo=0,hi=count;
    while(lo<hi){size_t m=lo+(hi-lo)/2;if(offsets[m]<base)lo=m+1;else hi=m;}
    if(lo==count||offsets[lo]>=off+len)return 0;
    if(bad)*bad=offsets[lo];return 1;
}
