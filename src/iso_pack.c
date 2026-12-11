/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "iso_pack.h"
#include <archive_entry.h>
#include <stdlib.h>
#include <string.h>
int stp_iso_entry(struct archive *a,const char *name,uint64_t size,StpIsoRead read_at,void *ctx){
    if(!a||!name||!read_at||size>INT64_MAX)return 0;
    struct archive_entry *e=archive_entry_new();unsigned char *buf=malloc(65536);int ok=e&&buf;
    if(ok){archive_entry_set_pathname_utf8(e,name);archive_entry_set_filetype(e,AE_IFREG);archive_entry_set_perm(e,0600);archive_entry_set_size(e,(int64_t)size);ok=archive_write_header(a,e)==ARCHIVE_OK;}
    uint64_t off=0;while(ok&&off<size){size_t n=(size_t)(size-off>65536?65536:size-off);ok=read_at(ctx,off,buf,n)&&archive_write_data(a,buf,n)==(la_ssize_t)n;off+=n;}
    if(ok)ok=archive_write_finish_entry(a)==ARCHIVE_OK;
    archive_entry_free(e);free(buf);return ok;
}
int stp_iso_compare(struct archive *a,uint64_t size,StpIsoRead read_at,void *ctx){
    unsigned char *x=malloc(65536),*y=malloc(65536);int ok=x&&y;uint64_t off=0;
    while(ok&&off<size){size_t n=(size_t)(size-off>65536?65536:size-off);la_ssize_t got=archive_read_data(a,x,n);if(got<=0||(size_t)got>n){ok=0;break;}ok=read_at(ctx,off,y,(size_t)got)&&!memcmp(x,y,(size_t)got);off+=(size_t)got;}
    if(ok)ok=archive_read_data(a,x,1)==0;free(x);free(y);return ok;
}
