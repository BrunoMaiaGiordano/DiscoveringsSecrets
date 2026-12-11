/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "fs_probe.h"
#include <string.h>
static int get(StpReadAt r,void *c,uint64_t size,uint64_t off,unsigned char *b,size_t n){return off<=size&&n<=size-off&&r(c,off,b,n);}
StpFsKind stp_fs_probe(StpReadAt r,void *c,uint64_t size){
    unsigned char b[2048];
    if(!r)return STP_FS_UNKNOWN;
    if(get(r,c,size,0,b,32)){
        if(!memcmp(b,"XFSB",4))return STP_FS_XFS;
        if(!memcmp(b+3,"ReFS\0\0\0\0",8)&&!memcmp(b+16,"FSRS",4))return STP_FS_REFS;
    }
    if(get(r,c,size,1024,b,4)&&!memcmp(b,"\x10\x20\xf5\xf2",4))return STP_FS_F2FS;
    if(get(r,c,size,5120,b,4)&&!memcmp(b,"\x10\x20\xf5\xf2",4))return STP_FS_F2FS;
    if(get(r,c,size,65600,b,8)&&!memcmp(b,"_BHRfS_M",8))return STP_FS_BTRFS;
    /* Volume recognition sequence; restrict to common 2048-byte UDF blocks. */
    int begin=0,nsr=0;
    for(unsigned i=16;i<32;i++){
        if(!get(r,c,size,(uint64_t)i*2048,b,7))break;
        if(!memcmp(b+1,"BEA01",5))begin=1;
        else if(begin&&(!memcmp(b+1,"NSR02",5)||!memcmp(b+1,"NSR03",5)))nsr=1;
        else if(begin&&!memcmp(b+1,"TEA01",5)){if(nsr)return STP_FS_UDF;break;}
    }
    /* Front ZFS vdev labels only; best-effort magic, not pool validation. */
    for(unsigned label=0;label<2;label++){
        uint64_t base=(uint64_t)label*262144+131072;
        for(unsigned i=0;i<64;i++){
            if(!get(r,c,size,base+(uint64_t)i*2048,b,sizeof(b)))break;
            for(unsigned j=0;j<2048;j+=1024){
                if(!memcmp(b+j,"\x0c\xb1\xba\x00\x00\x00\x00\x00",8)||!memcmp(b+j,"\x00\x00\x00\x00\x00\xba\xb1\x0c",8))return STP_FS_ZFS;
            }
        }
    }
    return STP_FS_UNKNOWN;
}
const char *stp_fs_kind_name(StpFsKind k){switch(k){case STP_FS_UDF:return "UDF";case STP_FS_REFS:return "ReFS";case STP_FS_XFS:return "XFS";case STP_FS_F2FS:return "F2FS";case STP_FS_BTRFS:return "Btrfs";case STP_FS_ZFS:return "ZFS";default:return "unknown";}}
