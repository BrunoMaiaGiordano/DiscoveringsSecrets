/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fs_probe.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
typedef struct {unsigned char *b;size_t n;unsigned calls;} Memory;
static int read_mem(void *p,uint64_t at,unsigned char *b,size_t n){Memory *m=p;assert(at<=m->n&&n<=m->n-at);m->calls++;memcpy(b,m->b+(size_t)at,n);return 1;}
int main(void){
    Memory m={calloc(1,524288),524288,0};assert(m.b);
    assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_UNKNOWN);
    memcpy(m.b,"XFSB",4);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_XFS);memset(m.b,0,m.n);
    memcpy(m.b+3,"ReFS",4);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_UNKNOWN);memcpy(m.b+16,"FSRS",4);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_REFS);memset(m.b,0,m.n);
    memcpy(m.b+5120,"\x10\x20\xf5\xf2",4);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_F2FS);memset(m.b,0,m.n);
    memcpy(m.b+65600,"_BHRfS_M",8);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_BTRFS);memset(m.b,0,m.n);
    memcpy(m.b+16*2048+1,"BEA01",5);memcpy(m.b+17*2048+1,"NSR03",5);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_UNKNOWN);memcpy(m.b+18*2048+1,"TEA01",5);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_UDF);memset(m.b,0,m.n);
    memcpy(m.b+131072+4096,"\x0c\xb1\xba\0\0\0\0\0",8);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_ZFS);memset(m.b,0,m.n);
    memcpy(m.b+262144+131072,"\0\0\0\0\0\xba\xb1\x0c",8);assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_ZFS);
    m.n=10;m.calls=0;assert(stp_fs_probe(read_mem,&m,m.n)==STP_FS_UNKNOWN);assert(m.calls==0);free(m.b);return 0;
}
