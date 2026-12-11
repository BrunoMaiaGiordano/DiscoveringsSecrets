/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "preview_data.h"
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
int main(void){
    unsigned w,h;
    assert(stp_fit(1920,1080,640,640,&w,&h)&&w==640&&h==360);
    assert(stp_fit(1080,1920,640,640,&w,&h)&&w==360&&h==640);
    assert(stp_fit(12,8,640,640,&w,&h)&&w==12&&h==8);
    assert(stp_fit(UINT_MAX,1,640,640,&w,&h)&&w==640&&h==1);
    assert(!stp_fit(0,1,640,640,&w,&h));
    assert(!stp_fit(1,1,0,640,&w,&h));
    StpPixels p={1,2,1,1,malloc(8)};assert(p.bgra&&stp_pixels_size(&p)==8);
    stp_pixels_free(&p);assert(!stp_pixels_size(&p)&&!p.bgra);stp_pixels_free(&p);
    assert(stp_pixels_size(NULL)==0);return 0;
}
