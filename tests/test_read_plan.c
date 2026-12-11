/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "read_plan.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"failed line %d\n",__LINE__);return 1;}}while(0)
int main(void){
    const size_t w=1048576;uint64_t b;size_t n,k;
    for(unsigned s=512;s<=4096;s*=8){
        uint64_t size=UINT64_C(5)*1024*1024*1024+3*s;
        uint64_t offsets[]={0,1,s-1,s,w-1,w,w+17,size-1,size-3*s};
        for(size_t i=0;i<sizeof(offsets)/sizeof(*offsets);i++){
            CHECK(stp_read_plan(size,s,w,offsets[i],&b,&n,&k));
            CHECK(b%s==0&&n%s==0&&n<=w&&b+n<=size&&b+k==offsets[i]&&k<n);
        }
        CHECK(stp_read_plan(size,s,w,size-1,&b,&n,&k)&&n==3*s&&k==n-1);
        CHECK(!stp_read_plan(size,s,w,size,&b,&n,&k));
        CHECK(!stp_read_plan(size-1,s,w,0,&b,&n,&k));
    }
    CHECK(!stp_read_plan(4096,0,w,0,&b,&n,&k));
    CHECK(!stp_read_plan(4096,512,511,0,&b,&n,&k));
    StpReadSlot slots[STP_META_SLOTS]={0};int hit;
    for(unsigned i=0;i<STP_META_SLOTS;i++){
        unsigned slot=stp_read_slot(slots,(uint64_t)i*STP_META_WINDOW,&hit);
        CHECK(!hit&&slot==i);slots[slot].base=(uint64_t)i*STP_META_WINDOW;slots[slot].len=STP_META_WINDOW;
    }
    CHECK(stp_read_slot(slots,0,&hit)==0&&hit);
    CHECK(stp_read_slot(slots,(uint64_t)STP_META_SLOTS*STP_META_WINDOW,&hit)==1&&!hit);
    CHECK(stp_read_slot(slots,0,&hit)==0&&hit);
    for(unsigned sector=512;sector<=65536;sector*=2){
        CHECK(stp_read_plan(5*STP_META_WINDOW,sector,STP_META_WINDOW,STP_META_WINDOW+17,&b,&n,&k));
        CHECK(b==STP_META_WINDOW&&n==STP_META_WINDOW&&k==17);
    }
    const uint64_t bads[]={512,4096,65536};uint64_t bad=0;
    CHECK(stp_known_bad(bads,3,512,600,1,&bad)&&bad==512);
    CHECK(stp_known_bad(bads,3,512,0,513,&bad)&&bad==512);
    CHECK(!stp_known_bad(bads,3,512,0,512,&bad));
    CHECK(!stp_known_bad(bads,3,512,1024,3072,&bad));
    CHECK(stp_known_bad(bads,3,512,4095,2,&bad)&&bad==4096);
    CHECK(!stp_known_bad(bads,3,512,66048,512,&bad));
    CHECK(!stp_known_bad(bads,3,512,UINT64_MAX-1,2,&bad));
    puts("PASS: sector alignment, 64-bit offsets, tail and invalid range checks");return 0;
}
