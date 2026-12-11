/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "thumb_cache.h"
#include <string.h>
void stp_thumb_reset(StpThumbCache *c){c->count=0;for(unsigned i=0;i<STP_THUMB_SLOTS;i++)c->item[i]=-1;}
unsigned stp_thumb_slot(StpThumbCache *c,int64_t item,int *hit){
    for(unsigned i=0;i<c->count;i++){
        unsigned slot=c->order[i];if(c->item[slot]==item){
            memmove(c->order+i,c->order+i+1,(c->count-i-1)*sizeof(unsigned));c->order[c->count-1]=slot;*hit=1;return slot;
        }
    }
    *hit=0;unsigned slot;
    if(c->count<STP_THUMB_SLOTS){for(slot=0;slot<STP_THUMB_SLOTS;slot++)if(c->item[slot]<0)break;c->order[c->count++]=slot;}
    else{slot=c->order[0];memmove(c->order,c->order+1,(STP_THUMB_SLOTS-1)*sizeof(unsigned));c->order[c->count-1]=slot;}
    c->item[slot]=item;return slot;
}
void stp_thumb_forget(StpThumbCache *c,unsigned slot){
    for(unsigned i=0;i<c->count;i++)if(c->order[i]==slot){memmove(c->order+i,c->order+i+1,(c->count-i-1)*sizeof(unsigned));c->count--;c->item[slot]=-1;break;}
}
