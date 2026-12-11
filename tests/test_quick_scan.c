/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "quick_scan.h"
#include "metadata_filter.h"
#include <assert.h>
#include "coverage_state.h"
int main(void){
    assert(stp_quick_candidate("image.JPG",1,0));
    assert(!stp_quick_candidate("hidden.bin",1,0));
    assert(!stp_quick_candidate("hidden.exe",0,0));
    assert(stp_quick_candidate("hidden.exe",0,1));
    assert(stp_quick_candidate("hidden.bin",0,0));
    assert(stp_quick_candidate("unnamed",0,0));
    assert(!stp_quick_candidate("unnamed",1,0));
    const unsigned char jpg[]={0xff,0xd8,0xff};
    const char *f=stp_quick_format(jpg,sizeof jpg);
    assert(f&&stp_quick_matches("JPEG",f)&&!stp_quick_matches("exe",f));
    const unsigned char zip[]={'P','K',3,4};
    f=stp_quick_format(zip,sizeof zip);
    assert(f&&stp_quick_matches("docx",f)&&!stp_quick_matches("jpg",f));
    const unsigned char mov[]={0,0,0,16,'f','t','y','p','i','s','o','m',0,0,0,0};
    f=stp_quick_format(mov,sizeof mov);
    assert(f&&stp_quick_matches("mp4",f)&&!stp_quick_matches("png",f));
    assert(stp_quick_matches("WMV","asf"));
    assert(stp_quick_matches("M2TS","mpegts"));
    assert(!stp_quick_format(NULL,0));
    assert(stp_preview_request_allowed(1,1,0,0));
    assert(!stp_preview_request_allowed(1,0,0,0));
    assert(stp_preview_request_allowed(2,1,0,0));
    assert(!stp_preview_request_allowed(2,1,0,4));
    assert(stp_preview_request_allowed(2,1,1,4));
    assert(!stp_preview_request_allowed(2,0,1,4));
    assert(!stp_preview_request_allowed(1,1,1,4));
    assert(!stp_preview_request_allowed(2,1,0,1));
    assert(stp_preview_request_allowed(2,1,1,0));
    assert(!stp_preview_request_allowed(2,0,1,0));
    assert(!stp_preview_request_allowed(1,1,1,1));
    assert(!stp_preview_request_allowed(2,1,1,3));
    assert(stp_image_extension("JPEG")&&!stp_image_extension("mp4"));
    assert(stp_video_extension("M2TS")&&!stp_video_extension("png"));
    assert(!stp_quick_preview_allowed(0));
    assert(stp_quick_preview_allowed(1048576));
    assert(stp_quick_preview_allowed(8388608));
    assert(stp_quick_preview_allowed(8388609));
    assert(stp_quick_preview_allowed(67108864));
    assert(!stp_quick_preview_allowed(67108865));
    /* More than 256 MiB of prior images no longer suppress later ones. */
    for(int i=0;i<100;i++)assert(stp_quick_preview_allowed(8388608));
    assert(stp_quick_score_valid(1,1,0.99));
    assert(stp_quick_score_valid(2,3,0.0));
    assert(!stp_quick_score_valid(0,0,0.99));
    assert(!stp_quick_score_valid(-1,3,0.99));
    assert(!stp_quick_score_valid(1,0,0.99));
    assert(!stp_quick_score_valid(1,1,NAN));
    assert(!stp_quick_score_valid(1,1,-1));
    assert(!stp_quick_score_valid(1,1,1.1));
    StpCoverage c={0};assert(stp_coverage_partial(&c));
    stp_coverage_add(&c,STP_REGION_WALKED,50);assert(!stp_coverage_partial(&c));
    stp_coverage_add(&c,STP_REGION_RAW_SKIPPED,0);assert(!stp_coverage_partial(&c));
    stp_coverage_add(&c,STP_REGION_UNSUPPORTED,0);assert(stp_coverage_partial(&c));
    assert(c.walked==1&&c.unsupported==1&&c.raw_regions==1&&c.entries==50);
    assert(stp_coverage_policy_note("fast_metadata_candidates_filtered_20"));
    assert(!stp_coverage_policy_note("filesystem_directory_walk_error"));
    return 0;
}
