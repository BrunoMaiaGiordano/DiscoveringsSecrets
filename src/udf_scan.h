/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_UDF_SCAN_H
#define STP_UDF_SCAN_H
#include "carve.h"
/* Pure reader adapter, no filesystem mounting or writes. File readers are valid
   only during the file callback. Return 1 walked, 0 partial/error, 2 cancelled. */
typedef struct {void *ctx; StpReadAt read; StpStop stop;
    int (*file)(void *,const char *,uint64_t,StpReadAt,void *);
    void (*entry)(void *); void (*error)(void *,const char *);
} StpUdfCallbacks;
int stp_udf_walk(uint64_t size,const StpUdfCallbacks *cb);
#endif
