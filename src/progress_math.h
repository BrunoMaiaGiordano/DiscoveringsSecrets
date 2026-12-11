/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_PROGRESS_MATH_H
#define STP_PROGRESS_MATH_H
#include <stdint.h>
#define STP_PROGRESS_UNIT UINT64_C(1000000)
/* Maps completed units onto a bounded interval without multiplying integers. */
static inline uint64_t stp_progress_scale(uint64_t done,uint64_t total,uint64_t span){
    if(!total)return 0;
    if(done>=total)return span;
    return (uint64_t)((long double)done/(long double)total*(long double)span);
}
/* Partition weights are lengths in common volume-system blocks. */
static inline uint64_t stp_progress_weighted(uint64_t completed,uint64_t weight,uint64_t local){
    uint64_t step=stp_progress_scale(local,STP_PROGRESS_UNIT,weight);
    return step>UINT64_MAX-completed?UINT64_MAX:completed+step;
}
/* Thousandths of one percent; completion is set only by the caller. */
static inline int stp_progress_millipercent(uint64_t done,uint64_t total){
    uint64_t p=stp_progress_scale(done,total,100000);
    return p>=100000?99999:(int)p;
}
static inline int stp_progress_percent(uint64_t done,uint64_t total){
    uint64_t p=stp_progress_scale(done,total,100);
    return p>=100?99:(int)p;
}
#endif
