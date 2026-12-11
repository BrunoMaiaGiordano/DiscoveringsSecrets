/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "image_formats.h"
#include "video_core.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static void expect(const unsigned char *p,size_t n,const char *name){const char *s=stp_image_format(p,n);if(!s||strcmp(s,name)){fprintf(stderr,"expected %s got %s\n",name,s?s:"NULL");assert(0);}}
int main(void){
    unsigned char ftyp[24]={0,0,0,24,'f','t','y','p','h','e','i','c',0,0,0,0,'m','i','f','1','h','e','i','c'};
    expect(ftyp,sizeof(ftyp),"heic");assert(!stp_video_format(ftyp,sizeof(ftyp)));
    memcpy(ftyp+8,"avif",4);expect(ftyp,sizeof(ftyp),"avif");
    memcpy(ftyp+8,"crx ",4);expect(ftyp,sizeof(ftyp),"cr3");
    memcpy(ftyp+8,"mif1",4);memcpy(ftyp+20,"mif1",4);expect(ftyp,sizeof(ftyp),"heif");
    memcpy(ftyp+8,"isom",4);memcpy(ftyp+16,"mp42isom",8);assert(!stp_image_format(ftyp,sizeof(ftyp)));assert(stp_video_format(ftyp,sizeof(ftyp)));
    const unsigned char jp2[]={0,0,0,12,'j','P',' ',' ',13,10,135,10},j2k[]={255,79,255,81},jxl[]={255,10},jxr[]={'I','I',188,1},raf[]="FUJIFILMCCD-RAW ",cr2[]={'I','I',42,0,16,0,0,0,'C','R',2,0,0,0,0,0};
    expect(jp2,sizeof(jp2),"jp2");expect(j2k,sizeof(j2k),"j2k");expect(jxl,sizeof(jxl),"jxl");expect(jxr,sizeof(jxr),"jxr");expect(raf,sizeof(raf),"raf");expect(cr2,sizeof(cr2),"cr2");
    unsigned char psd[26]={ '8','B','P','S',0,1,0,0,0,0,0,0,0,3,0,0,0,1,0,0,0,1,0,8,0,3 };expect(psd,sizeof(psd),"psd");
    unsigned char tga[18]={0,0,2,0,0,0,0,0,0,0,0,0,1,0,1,0,24,0};expect(tga,sizeof(tga),"tga");
    unsigned char pcx[128]={10,5,1,8};pcx[65]=1;pcx[66]=2;expect(pcx,sizeof(pcx),"pcx");
    unsigned char ico[22]={0,0,1,0,1,0,16,16,0,0,1,0,32,0,40,0,0,0,22,0,0,0};expect(ico,sizeof(ico),"ico");
    unsigned char dng[26]={'I','I',42,0,8,0,0,0,1,0,0x12,0xc6,1,0,4,0,0,0,1,4,0,0,0,0,0,0};expect(dng,sizeof(dng),"dng");
    unsigned char raw[80]={'I','I',42,0,8,0,0,0,2,0,15,1,2,0,6,0,0,0,50,0,0,0,0x06,1,3,0,1,0,0,0,0x23,0x80,0,0};memcpy(raw+50,"NIKON",6);expect(raw,sizeof(raw),"nef");memcpy(raw+50,"SONY",5);expect(raw,sizeof(raw),"arw");
    assert(!stp_image_format(NULL,0));assert(!stp_image_format((const unsigned char*)"not an image",12));
    puts("PASS: image signatures, TIFF RAW subtypes and ISO-BMFF image/video separation");return 0;
}
