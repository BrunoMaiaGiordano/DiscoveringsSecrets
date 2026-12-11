/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "thumb_cache.h"
#include <assert.h>
#include <stdint.h>
int main(void){
    StpThumbCache c;int hit;stp_thumb_reset(&c);assert(c.count==0);
    for(int i=0;i<512;i++){unsigned s=stp_thumb_slot(&c,i,&hit);assert(!hit&&s==(unsigned)i);}
    assert(c.count==512);
    assert(stp_thumb_slot(&c,0,&hit)==0&&hit);
    assert(stp_thumb_slot(&c,512,&hit)==1&&!hit&&c.item[1]==512&&c.item[0]==0);
    for(int i=513;i<100000;i++){unsigned s=stp_thumb_slot(&c,i,&hit);assert(!hit&&s<512&&c.count==512&&c.item[s]==i);}
    for(int i=99999;i>=0;i--){unsigned s=stp_thumb_slot(&c,i,&hit);assert(s<512&&c.count==512&&c.item[s]==i);}
    unsigned s=stp_thumb_slot(&c,123456,&hit);assert(!hit);stp_thumb_forget(&c,s);assert(c.count==511&&c.item[s]==-1);assert(stp_thumb_slot(&c,123456,&hit)==s&&!hit);
    stp_thumb_reset(&c);assert(c.count==0);assert(stp_thumb_slot(&c,0,&hit)==0&&!hit);return 0;
}
