/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "carve.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
typedef struct {unsigned char *p;size_t size;uint64_t expected[8];size_t lengths[8];const char *ext[8];unsigned count,expected_count;int bad,stop,fail_read;uint64_t gap_start,gap_end;int gap_hit;uint64_t cursor,progress_total;int progress_seen,progress_required;} Fixture;
static int rd(void *p,uint64_t off,unsigned char *b,size_t n){Fixture *f=p;f->gap_hit=0;if(f->fail_read||off>f->size||n>f->size-off)return 0;if(f->gap_end>f->gap_start&&off<f->gap_end&&off+n>f->gap_start){f->gap_hit=1;return 0;}memcpy(b,f->p+(size_t)off,n);return 1;}
static int hit(void *p,uint64_t off,const unsigned char *b,size_t n,const char *ext){Fixture *f=p;if(f->progress_required&&(!f->progress_seen||f->cursor!=off))f->bad=1;unsigned i=f->count++;if(i>=f->expected_count||off!=f->expected[i]||n!=f->lengths[i]||strcmp(ext,f->ext[i])||memcmp(b,f->p+(size_t)off,n))f->bad=1;return 1;}
static int bad_gap(void *p,uint64_t *a,uint64_t *b){Fixture *f=p;if(!f->gap_hit)return 0;*a=f->gap_start;*b=f->gap_end;return 1;}
static void report_progress(void *p,uint64_t done,uint64_t total){Fixture *f=p;if(done<f->cursor||done>total)f->bad=1;f->cursor=done;f->progress_total=total;f->progress_seen=1;}
static int cancel(void *p){return ((Fixture*)p)->stop;}
static void le(unsigned char *p,unsigned v){for(int i=0;i<4;i++)p[i]=(unsigned char)(v>>(8*i));}
int main(void){
    Fixture f={0};f.size=2*1024*1024+200;f.p=calloc(1,f.size);CHECK(f.p);
    /* Synthetic structural fixtures, not full valid images. */
    const unsigned char jpg[]={255,216,255,224,0,6,255,217,0,0,255,218,0,2,0,255,0,3,255,208,4,255,217};
    unsigned char png[57]={137,'P','N','G',13,10,26,10,0,0,0,13,'I','H','D','R'};memcpy(png+37,"IDAT",4);memcpy(png+49,"IEND",4);
    unsigned char webp[20]={0};memcpy(webp,"RIFF",4);le(webp+4,12);memcpy(webp+8,"WEBPVP8 ",8);
    unsigned char bmp[54]={0};memcpy(bmp,"BM",2);le(bmp+2,54);le(bmp+10,54-1);le(bmp+14,40);
    unsigned char seven[40]={0};memcpy(seven,"7z\xbc\xaf\x27\x1c",6);le(seven+20,8);
    uint64_t pos[]={1024*1024-2,1024*1024+150,1024*1024+300,1024*1024+400,1024*1024+500};
    const unsigned char *data[]={jpg,png,webp,bmp,seven};size_t sizes[]={sizeof(jpg),sizeof(png),sizeof(webp),sizeof(bmp),sizeof(seven)};const char *ext[]={"jpg","png","webp","bmp","7z"};
    for(unsigned i=0;i<5;i++){memcpy(f.p+pos[i],data[i],sizes[i]);f.expected[i]=pos[i];f.lengths[i]=sizes[i];f.ext[i]=ext[i];}
    f.expected_count=4;CHECK(stp_carve_range(0,f.size,0,rd,hit,cancel,&f)==1);CHECK(f.count==4&&!f.bad);
    f.count=0;f.expected_count=5;CHECK(stp_carve_range(0,f.size,1,rd,hit,cancel,&f)==1);CHECK(f.count==5&&!f.bad);
    /* A file cut by the end of the unallocated extent must not cross into the next range. */
    f.count=0;f.expected_count=0;CHECK(stp_carve_range(pos[0],sizeof(jpg)-1,0,rd,hit,cancel,&f)==1);CHECK(!f.count&&!f.bad);
    f.stop=1;CHECK(stp_carve_range(0,f.size,0,rd,hit,cancel,&f)==2);f.stop=0;f.fail_read=1;CHECK(stp_carve_range(0,f.size,0,rd,hit,cancel,&f)==0);f.fail_read=0;
    CHECK(stp_carve_range(UINT64_MAX,2,0,rd,hit,cancel,&f)==0);
    /* ZIP local header + central dir + EOCD; validates boundaries, not compressed data. */
    memset(f.p,0,f.size);unsigned char *z=f.p+7;memcpy(z,"PK\003\004",4);memcpy(z+30,"PK\001\002",4);memcpy(z+76,"PK\005\006",4);z[84]=1;z[86]=1;le(z+88,46);le(z+92,30);
    f.count=0;f.expected_count=1;f.expected[0]=7;f.lengths[0]=98;f.ext[0]="zip";CHECK(stp_carve_range(0,105,1,rd,hit,cancel,&f)==1);CHECK(f.count==1&&!f.bad);
    memset(f.p,0,f.size);
    const unsigned char gif[]={ 'G','I','F','8','9','a',1,0,1,0,0,0,0,0x2c,0,0,0,0,1,0,1,0,0,2,2,0x3b,0,0,0x3b};
    unsigned char ico[62]={0,0,1,0,1,0,16,16,0,0,1,0,32,0,40,0,0,0,22,0,0,0,40,0,0,0};
    memcpy(f.p+13,gif,sizeof(gif));memcpy(f.p+123,ico,sizeof(ico));
    f.count=0;f.expected_count=2;f.expected[0]=13;f.lengths[0]=sizeof(gif);f.ext[0]="gif";f.expected[1]=123;f.lengths[1]=sizeof(ico);f.ext[1]="ico";
    CHECK(stp_carve_range(0,250,0,rd,hit,cancel,&f)==1);CHECK(f.count==2&&!f.bad);
    /* Unformatted image: nonzero raw range, PDF xref + EOF and AVI signatures. */
    memset(f.p,0,f.size);
    const char pdf[]="%PDF-1.4\nxref\n0 1\n0000000000 65535 f \ntrailer\n<< /Size 1 >>\nstartxref\n9\n%%EOF\r\n";
    unsigned char avi[24]={0};memcpy(avi,"RIFF",4);le(avi+4,16);memcpy(avi+8,"AVI ",4);
    size_t base=1024*1024-3;
    memcpy(f.p+base,pdf,sizeof(pdf)-1);memcpy(f.p+base+200,avi,sizeof(avi));
    f.count=0;f.expected_count=2;f.expected[0]=base;f.lengths[0]=sizeof(pdf)-1;f.ext[0]="pdf";f.expected[1]=base+200;f.lengths[1]=sizeof(avi);f.ext[1]="avi";
    CHECK(stp_carve_range(0,f.size,0,rd,hit,cancel,&f)==1);CHECK(f.count==2&&!f.bad);
    f.count=0;f.expected_count=0;CHECK(stp_carve_range(base,sizeof(pdf)-5,0,rd,hit,cancel,&f)==1);CHECK(!f.count&&!f.bad);
    /* Bogus startxref does not yield a PDF. */
    unsigned char *sx=(unsigned char*)strstr((char*)f.p+base,"startxref\n9");CHECK(sx);sx[10]='8';
    f.count=0;CHECK(stp_carve_range(base,sizeof(pdf)-1,0,rd,hit,cancel,&f)==1);CHECK(!f.count&&!f.bad);
    /* Simulated unreadable physical sector; intact objects on either side survive. */
    memset(f.p,0,f.size);f.gap_start=512;f.gap_end=1024;memcpy(f.p+100,jpg,sizeof(jpg));memcpy(f.p+1200,gif,sizeof(gif));
    f.count=0;f.expected_count=2;f.expected[0]=100;f.lengths[0]=sizeof(jpg);f.ext[0]="jpg";f.expected[1]=1200;f.lengths[1]=sizeof(gif);f.ext[1]="gif";
    CHECK(stp_carve_range_resilient(0,2048,0,rd,hit,NULL,cancel,&f,NULL,bad_gap)==1);CHECK(f.count==2&&!f.bad);
    f.count=0;CHECK(stp_carve_range(0,2048,0,rd,hit,cancel,&f)==0);
    /* False JPEG begins before a gap, its ending after the gap must not be combined. */
    memset(f.p,0,f.size);memcpy(f.p+505,jpg,7);memcpy(f.p+1024,jpg+7,sizeof(jpg)-7);f.expected_count=0;f.count=0;
    CHECK(stp_carve_range_resilient(0,2048,0,rd,hit,NULL,cancel,&f,NULL,bad_gap)==1);CHECK(!f.count&&!f.bad);
    f.gap_start=f.gap_end=0;
    /* Progress must be delivered before the expensive candidate callback,
       including a signature at a non-aligned offset after zero padding. */
    memset(f.p,0,f.size);memcpy(f.p+101,jpg,sizeof(jpg));memcpy(f.p+4095,gif,sizeof(gif));
    f.expected_count=2;f.count=0;f.expected[0]=101;f.lengths[0]=sizeof(jpg);f.ext[0]="jpg";f.expected[1]=4095;f.lengths[1]=sizeof(gif);f.ext[1]="gif";f.progress_required=1;
    CHECK(stp_carve_range_progress(0,8192,0,rd,hit,cancel,&f,report_progress)==1);CHECK(f.count==2&&!f.bad&&f.cursor==8192&&f.progress_total==8192);
    free(f.p);memset(&f,0,sizeof(f));f.size=16u*1024u*1024u+1024;f.p=calloc(1,f.size);CHECK(f.p);
    uint64_t edge=16u*1024u*1024u-2;memcpy(f.p+edge,jpg,sizeof(jpg));memcpy(f.p+edge+99,gif,sizeof(gif));
    f.expected_count=2;f.expected[0]=edge;f.lengths[0]=sizeof(jpg);f.ext[0]="jpg";f.expected[1]=edge+99;f.lengths[1]=sizeof(gif);f.ext[1]="gif";
    CHECK(stp_carve_range(0,f.size,0,rd,hit,cancel,&f)==1);CHECK(f.count==2&&!f.bad);
    for(unsigned alignment=0;alignment<16;alignment++){memset(f.p,0,1024);size_t off=32+alignment;memcpy(f.p+off,jpg,sizeof(jpg));f.count=0;f.expected_count=1;f.expected[0]=off;CHECK(stp_carve_range(0,1024,0,rd,hit,cancel,&f)==1);CHECK(f.count==1&&!f.bad);}
    free(f.p);puts("PASS: signature boundaries, embedded JPEG marker, range limits, archive mode, cancellation and read failure");return 0;
}
