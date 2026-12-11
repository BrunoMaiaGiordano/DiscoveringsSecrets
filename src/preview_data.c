/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "preview_data.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
int stp_fit(unsigned w,unsigned h,unsigned mw,unsigned mh,unsigned *ow,unsigned *oh){
    if(!w||!h||!mw||!mh||!ow||!oh)return 0;
    if(w<=mw&&h<=mh){*ow=w;*oh=h;return 1;}
    if((uint64_t)w*mh>(uint64_t)h*mw){*ow=mw;*oh=(unsigned)((uint64_t)h*mw/w);}
    else {*oh=mh;*ow=(unsigned)((uint64_t)w*mh/h);}
    if(!*ow)*ow=1;if(!*oh)*oh=1;return 1;
}
size_t stp_pixels_size(const StpPixels *p){return p&&p->bgra&&p->w<=STP_PREVIEW_SIDE&&p->h<=STP_PREVIEW_SIDE?(size_t)p->w*p->h*4:0;}
void stp_pixels_free(StpPixels *p){if(p){free(p->bgra);memset(p,0,sizeof(*p));}}
