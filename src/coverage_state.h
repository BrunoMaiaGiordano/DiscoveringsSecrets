/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_COVERAGE_STATE_H
#define STP_COVERAGE_STATE_H
#include <stdint.h>
#include <string.h>
enum {STP_REGION_WALKED,STP_REGION_UNSUPPORTED,STP_REGION_INCOMPLETE,STP_REGION_RAW_SKIPPED,STP_REGION_RAW_SCANNED};
typedef struct {uint64_t walked,unsupported,incomplete,raw_regions,raw_scanned,entries,walked_bytes,raw_bytes,omitted_bytes;} StpCoverage;
static inline void stp_coverage_add(StpCoverage *c,int state,uint64_t entries){
    if(state==STP_REGION_WALKED)++c->walked;
    else if(state==STP_REGION_UNSUPPORTED)++c->unsupported;
    else if(state==STP_REGION_INCOMPLETE)++c->incomplete;
    else if(state==STP_REGION_RAW_SKIPPED)++c->raw_regions;
    else if(state==STP_REGION_RAW_SCANNED)++c->raw_scanned;
    c->entries+=entries;
}
static inline uint64_t stp_coverage_sum(uint64_t a,uint64_t b){return b>UINT64_MAX-a?UINT64_MAX:a+b;}
static inline void stp_coverage_record(StpCoverage *c,int state,uint64_t entries,uint64_t bytes){
    stp_coverage_add(c,state,entries);
    if(state==STP_REGION_WALKED)c->walked_bytes=stp_coverage_sum(c->walked_bytes,bytes);
    else if(state==STP_REGION_RAW_SCANNED)c->raw_bytes=stp_coverage_sum(c->raw_bytes,bytes);
    else if(state==STP_REGION_RAW_SKIPPED)c->omitted_bytes=stp_coverage_sum(c->omitted_bytes,bytes);
}
static inline int stp_coverage_disk_complete(const StpCoverage *c,uint64_t size){
    return size>0&&!c->unsupported&&!c->incomplete&&!c->omitted_bytes&&c->walked_bytes<=size&&c->raw_bytes==size-c->walked_bytes;
}
static inline int stp_coverage_policy_note(const char *msg){
    return !strncmp(msg,"fast_metadata_",14);
}
static inline int stp_coverage_partial(const StpCoverage *c){return c->unsupported||c->incomplete||!c->walked;}
#endif
