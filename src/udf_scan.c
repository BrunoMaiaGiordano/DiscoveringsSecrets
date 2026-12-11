/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "udf_scan.h"
#include <udfread/udfread.h>
#include <udfread/blockinput.h>
#include <string.h>
#include <stdlib.h>
#include <limits.h>
typedef struct {udfread_block_input api; const StpUdfCallbacks *cb; uint64_t size; int failed;} Input;
static int stopped(Input *i){return i->cb->stop&&i->cb->stop(i->cb->ctx);}
static void fail(Input *i,const char *why){i->failed=1;if(i->cb->error&&!stopped(i))i->cb->error(i->cb->ctx,why);}
static int block_read(udfread_block_input *api,uint32_t lba,void *buf,uint32_t n,int flags){
    Input *i=(Input*)api;(void)flags;
    uint64_t at=(uint64_t)lba*2048,bytes=(uint64_t)n*2048;
    if(stopped(i))return -1;
    if(n>INT_MAX||bytes>SIZE_MAX||at>i->size||bytes>i->size-at||!i->cb->read(i->cb->ctx,at,buf,(size_t)bytes)){i->failed=1;return -1;}
    return (int)n;
}
static uint32_t block_size(udfread_block_input *api){return (uint32_t)(((Input*)api)->size/2048);}
static int file_read(void *ctx,uint64_t at,unsigned char *b,size_t n){
    UDFFILE *f=ctx;if(at>INT64_MAX||udfread_file_seek(f,(int64_t)at,UDF_SEEK_SET)!=(int64_t)at)return 0;
    while(n){size_t want=n>1048576?1048576:n;int64_t got=(int64_t)udfread_file_read(f,b,want);if(got<=0||(uint64_t)got>want)return 0;b+=(size_t)got;n-=(size_t)got;}return 1;
}
static void walk(Input *i,udfread *u,const char *path,unsigned depth,uint64_t *entries){
    if(stopped(i))return;
    if(depth>128){fail(i,"udf_directory_depth_limit");return;}
    UDFDIR *d=udfread_opendir(u,path);if(!d){fail(i,"udf_directory_open_error");return;}
    struct udfread_dirent ent;
    while(!stopped(i)&&udfread_readdir(d,&ent)){
        const char *name=ent.d_name;if(!name||!strcmp(name,".")||!strcmp(name,".."))continue;
        if(++*entries>UINT64_C(10000000)){fail(i,"udf_entry_limit");break;}
        if(i->cb->entry)i->cb->entry(i->cb->ctx);
        size_t a=strlen(path),b=strlen(name);if(!b||strchr(name,'/')||strchr(name,'\\')||a>=32760||b>32760-a){fail(i,"udf_invalid_path");continue;}
        char *p=malloc(a+b+2);if(!p){fail(i,"udf_allocation_error");break;}
        memcpy(p,path,a);if(a>1)p[a++]='/';memcpy(p+a,name,b+1);
        if(ent.d_type==UDF_DT_DIR)walk(i,u,p,depth+1,entries);
        else if(ent.d_type==UDF_DT_REG){
            UDFFILE *f=udfread_file_open(u,p);if(!f)fail(i,"udf_file_open_error");
            else {int64_t n=udfread_file_size(f);if(n<0)fail(i,"udf_file_size_error");else if(n&&!i->cb->file(i->cb->ctx,p,(uint64_t)n,file_read,f)&&!stopped(i))fail(i,"udf_file_read_error");udfread_file_close(f);}
        }else fail(i,"udf_unknown_entry_type");
        free(p);if(*entries>UINT64_C(10000000))break;
    }
    udfread_closedir(d);
}
int stp_udf_walk(uint64_t size,const StpUdfCallbacks *cb){
    if(!cb||!cb->read||!cb->file||size/2048>UINT32_MAX||size<2048)return 0;
    Input i={0};i.cb=cb;i.size=size;i.api.read=block_read;i.api.size=block_size;
    udfread *u=udfread_init();if(!u)return 0;
    int opened=udfread_open_input(u,&i.api)==0;
    if(opened){uint64_t entries=0;walk(&i,u,"/",0,&entries);}
    udfread_close(u);return stopped(&i)?2:opened&&!i.failed?1:0;
}
