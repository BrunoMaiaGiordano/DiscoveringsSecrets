/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "iso_pack.h"
#include "export_path.h"
#include <archive_entry.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static int rd(void *ctx,uint64_t off,unsigned char *b,size_t n){memcpy(b,(unsigned char*)ctx+(size_t)off,n);return 1;}
int main(void){
    unsigned char input[100003];for(size_t i=0;i<sizeof(input);i++)input[i]=(unsigned char)(i*19);
    const char manifest[]="synthetic neutral data\r\n";
    const wchar_t *labels[]={L"C:\\Users\\Ana\\foto.webp",L"disk.raw!/[raw_signature/offset=157007872/length=100003].jpg",L"disk.raw!/[unallocated_carve/offset=4294967296/length=100003].mp4",L"disk.raw!/[raw_signature/offset=2345/length=100003].pdf",L"disk.raw!/[raw_signature/offset=42/length=200000].zip!/sub/a.jpg"};
    const char *expected[]={"Media/C/Users/Ana/foto.webp","Media/Recovered_by_signature/Images/offset_157007872_length_100003.jpg","Media/Recovered_by_signature/Videos/offset_4294967296_length_100003.mp4","Media/Recovered_by_signature/Documents/offset_2345_length_100003.pdf","Media/Recovered_by_signature/Archives/offset_42_length_200000.zip.contents/sub/a.jpg"};
    enum {N=sizeof(labels)/sizeof(labels[0])};
    size_t cap=4*1024*1024,used=0;unsigned char *buf=malloc(cap);assert(buf);
    struct archive *a=archive_write_new();assert(a);assert(archive_write_set_format_iso9660(a)==ARCHIVE_OK);assert(archive_write_set_format_option(a,"iso9660","iso-level","3")==ARCHIVE_OK);assert(archive_write_open_memory(a,buf,cap,&used)==ARCHIVE_OK);
    for(size_t i=0;i<N;i++){wchar_t *w=stp_export_path(labels[i]);char path[512];assert(w);size_t n=wcstombs(path,w,sizeof(path));free(w);assert(n<sizeof(path)&&!strcmp(path,expected[i]));assert(stp_iso_entry(a,path,sizeof(input),rd,input));}
    assert(stp_iso_entry(a,"MANIFEST.CSV",sizeof(manifest)-1,rd,(void*)manifest));assert(archive_write_close(a)==ARCHIVE_OK);assert(archive_write_free(a)==ARCHIVE_OK);
    a=archive_read_new();assert(a);assert(archive_read_support_format_iso9660(a)==ARCHIVE_OK);assert(archive_read_open_memory(a,buf,used)==ARCHIVE_OK);
    struct archive_entry *e;int rc;unsigned seen=0;while((rc=archive_read_next_header(a,&e))==ARCHIVE_OK){if(archive_entry_filetype(e)==AE_IFDIR)continue;const char *name=archive_entry_pathname(e);if(!strcmp(name,"MANIFEST.CSV")){assert(!(seen&(1u<<N)));assert(stp_iso_compare(a,sizeof(manifest)-1,rd,(void*)manifest));seen|=1u<<N;continue;}size_t i=0;for(;i<N;i++)if(!strcmp(name,expected[i]))break;if(i==N){fprintf(stderr,"Unexpected ISO entry: %s\n",name);abort();}assert(!(seen&(1u<<i)));assert(archive_entry_size(e)==sizeof(input));assert(stp_iso_compare(a,sizeof(input),rd,input));seen|=1u<<i;}
    assert(rc==ARCHIVE_EOF&&seen==(1u<<(N+1))-1);archive_read_free(a);free(buf);puts("ISO grouped paths, hierarchy and byte round-trip OK");return 0;
}
