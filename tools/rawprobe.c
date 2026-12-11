/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Read-only signature diagnostic. No classifier, no media export. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "carve.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#ifdef _WIN32
#define seek64 _fseeki64
#define tell64 _ftelli64
#else
#define seek64 fseeko
#define tell64 ftello
#endif
typedef struct {FILE *f;uint64_t count;} Probe;
static int rd(void *p,uint64_t offset,unsigned char *buf,size_t n){Probe *s=p;return offset<=INT64_MAX&&!seek64(s->f,(int64_t)offset,SEEK_SET)&&fread(buf,1,n,s->f)==n;}
static int hit(void *p,uint64_t offset,const unsigned char *data,size_t n,const char *ext){Probe *s=p;(void)data;s->count++;return printf("%" PRIu64 ",%zu,%s\n",offset,n,ext)>=0;}
int main(int argc,char **argv){
    if(argc!=3||(strcmp(argv[1],"--images")&&strcmp(argv[1],"--archives"))){fprintf(stderr,"Usage: stp_rawprobe --images|--archives authorized-copy.raw\nNo classification; prints signature candidates to stdout.\n");return 2;}
    Probe p={0};p.f=fopen(argv[2],"rb");if(!p.f){perror("open");return 1;}
    if(seek64(p.f,0,SEEK_END)){perror("seek");fclose(p.f);return 1;}int64_t size=tell64(p.f);if(size<0){fclose(p.f);return 1;}
    puts("offset,length,format");int rc=stp_carve_range(0,(uint64_t)size,!strcmp(argv[1],"--archives"),rd,hit,NULL,&p);fclose(p.f);
    fprintf(stderr,"Candidates: %" PRIu64 "; status: %s (not AI results, deletion status unknown)\n",p.count,rc==1?"complete":"incomplete");return rc==1?0:1;
}
