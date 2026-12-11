/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "progress_math.h"
#include "coverage_state.h"
#include "disk_map.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    unsigned a=0,b=0;
    assert(stp_map_span(1024,0,4,&a,&b)&&a==0&&b==0);
    assert(stp_map_span(1024,3,2,&a,&b)&&a==0&&b==1);
    assert(stp_map_span(1024,1023,1,&a,&b)&&a==255&&b==255);
    assert(stp_map_span(UINT64_MAX,UINT64_MAX-1,1,&a,&b)&&b==255);
    assert(!stp_map_span(1024,1023,2,&a,&b));
    assert(!stp_map_span(1024,0,0,&a,&b));
    assert(stp_progress_millipercent(0,0)==0);
    assert(stp_progress_millipercent(1,100000)==1);
    assert(stp_progress_millipercent(100,100)==99999);
    /* Quick modes count every directory callback, including filtered entries. */
    assert(stp_progress_millipercent(250000,1000000)==25000);
    assert(stp_progress_millipercent(750000,1000000)==75000);
    assert(stp_progress_millipercent(1000001,1000000)==99999);
    assert(stp_progress_millipercent(UINT64_MAX,UINT64_MAX)==99999);
    assert(stp_progress_percent(0,0)==0);
    assert(stp_progress_percent(1,4)==25);
    assert(stp_progress_percent(9,10)==90);
    assert(stp_progress_percent(100,100)==99);
    assert(stp_progress_percent(UINT64_MAX,UINT64_MAX)==99);
    assert(stp_progress_percent(UINT64_MAX/2,UINT64_MAX)>=49);
    assert(stp_progress_scale(10,5,100)==100);
    uint64_t last=0;
    for(uint64_t part=0;part<3;++part){
        for(uint64_t phase=0;phase<2;++phase){
            for(uint64_t i=0;i<=1000;++i){
                uint64_t done=part*STP_PROGRESS_UNIT+phase*STP_PROGRESS_UNIT/2+stp_progress_scale(i,1000,STP_PROGRESS_UNIT/2);
                assert(done>=last);assert(done<=3*STP_PROGRESS_UNIT);last=done;
            }
        }
    }
    assert(last==3*STP_PROGRESS_UNIT);
    /* Two tiny partitions must not account for two thirds of a disk. */
    assert(stp_progress_percent(stp_progress_weighted(10,10,STP_PROGRESS_UNIT),10000)==0);
    assert(stp_progress_weighted(20,9980,STP_PROGRESS_UNIT/2)==5010);
    assert(stp_progress_weighted(20,9980,STP_PROGRESS_UNIT)==10000);
    assert(stp_progress_weighted(UINT64_MAX-2,10,STP_PROGRESS_UNIT)==UINT64_MAX);
    StpCoverage c={0};assert(stp_coverage_partial(&c));
    stp_coverage_add(&c,STP_REGION_WALKED,100);assert(!stp_coverage_partial(&c));
    stp_coverage_add(&c,STP_REGION_RAW_SKIPPED,0);assert(!stp_coverage_partial(&c));
    assert(stp_coverage_policy_note("fast_metadata_candidates_filtered_10"));
    assert(!stp_coverage_policy_note("metadata_only_filesystem_not_supported"));
    stp_coverage_add(&c,STP_REGION_UNSUPPORTED,0);assert(stp_coverage_partial(&c));
    stp_coverage_add(&c,STP_REGION_INCOMPLETE,50);assert(c.entries==150&&c.incomplete==1);
    StpCoverage disk={0};
    stp_coverage_record(&disk,STP_REGION_WALKED,20,1000);
    assert(!stp_coverage_disk_complete(&disk,4000));
    stp_coverage_record(&disk,STP_REGION_RAW_SCANNED,0,3000);
    assert(stp_coverage_disk_complete(&disk,4000));
    stp_coverage_record(&disk,STP_REGION_INCOMPLETE,0,100);
    assert(!stp_coverage_disk_complete(&disk,4000));
    StpCoverage quick={0};stp_coverage_record(&quick,STP_REGION_WALKED,5,1000);
    stp_coverage_record(&quick,STP_REGION_RAW_SKIPPED,0,3000);
    assert(!stp_coverage_partial(&quick));assert(!stp_coverage_disk_complete(&quick,4000));
    StpCoverage raw={0};stp_coverage_record(&raw,STP_REGION_RAW_SCANNED,0,4000);
    assert(stp_coverage_disk_complete(&raw,4000));
    stp_coverage_record(&raw,STP_REGION_RAW_SCANNED,0,1);assert(!stp_coverage_disk_complete(&raw,4000));
    puts("Progress and metadata coverage arithmetic passed.");return 0;
}
