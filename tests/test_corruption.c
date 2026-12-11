/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "corruption.h"
#include <assert.h>
#include <string.h>
typedef struct {const unsigned char *b;size_t n;unsigned reads;int fail;} Mem;
static int rd(void *p,uint64_t at,unsigned char *b,size_t n){Mem *m=p;m->reads++;if(m->fail||at>m->n||n>m->n-at)return 0;memcpy(b,m->b+(size_t)at,n);return 1;}
static StpCheck test(const char *ext,const unsigned char *b,size_t n){Mem m={b,n,0,0};return stp_check_structure(ext,n,rd,&m);}
int main(void){
    const unsigned char jpg[]={255,216,255,0,255,217};assert(test("JPG",jpg,sizeof(jpg))==STP_CHECK_PLAUSIBLE);assert(test("jpeg",jpg,sizeof(jpg)-1)==STP_CHECK_SUSPECT);
    assert(test("png",jpg,sizeof(jpg))==STP_CHECK_SUSPECT);assert(test("jpg",jpg,0)==STP_CHECK_SUSPECT);
    unsigned char png[45]={0x89,'P','N','G',13,10,26,10,0,0,0,13,'I','H','D','R',0,0,0,1,0,0,0,1};memcpy(png+33,"\0\0\0\0IEND\xae\x42\x60\x82",12);assert(test("png",png,sizeof(png))==STP_CHECK_PLAUSIBLE);png[44]=0;assert(test("png",png,sizeof(png))==STP_CHECK_SUSPECT);
    unsigned char gif[14]={'G','I','F','8','9','a',1,0,1,0,0,0,0,0x3b};assert(test("gif",gif,sizeof(gif))==STP_CHECK_PLAUSIBLE);gif[13]=0;assert(test("gif",gif,sizeof(gif))==STP_CHECK_SUSPECT);
    unsigned char webp[12]={'R','I','F','F',4,0,0,0,'W','E','B','P'};assert(test("webp",webp,12)==STP_CHECK_PLAUSIBLE);webp[4]=100;assert(test("webp",webp,12)==STP_CHECK_SUSPECT);
    const unsigned char pdf[]="%PDF-1.7\n%%EOF\n";assert(test("pdf",pdf,sizeof(pdf)-1)==STP_CHECK_PLAUSIBLE);assert(test("pdf",pdf,9)==STP_CHECK_SUSPECT);
    unsigned char mp4[]={0,0,0,8,'m','o','o','v',0,0,0,8,'m','d','a','t'};assert(test("mp4",mp4,sizeof(mp4))==STP_CHECK_PLAUSIBLE);mp4[11]=9;assert(test("mp4",mp4,sizeof(mp4))==STP_CHECK_SUSPECT);
    unsigned char zip[22]={'P','K',5,6};assert(test("zip",zip,sizeof(zip))==STP_CHECK_PLAUSIBLE);zip[20]=1;assert(test("zip",zip,sizeof(zip))==STP_CHECK_SUSPECT);
    Mem m={jpg,sizeof(jpg),0,1};assert(stp_check_structure("mkv",m.n,rd,&m)==STP_CHECK_UNSUPPORTED&&m.reads==0);assert(stp_check_structure("jpg",m.n,rd,&m)==STP_CHECK_READ_ERROR);
    return 0;
}
