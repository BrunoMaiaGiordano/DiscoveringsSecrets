/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "corruption.h"
#include "metadata_filter.h"
#include <stdlib.h>
#include <string.h>
static uint32_t be32(const unsigned char *p){return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3];}
static uint32_t le32(const unsigned char *p){return (uint32_t)p[3]<<24|(uint32_t)p[2]<<16|(uint32_t)p[1]<<8|p[0];}
static unsigned le16(const unsigned char *p){return p[0]|(unsigned)p[1]<<8;}
static int eq(const char *a,const char *b){return stp_ext_equal(a,b);}
static StpCheck verdict(int ok){return ok?STP_CHECK_PLAUSIBLE:STP_CHECK_SUSPECT;}
static int contains(const unsigned char *b,size_t n,const char *s,size_t k){for(size_t i=0;i+k<=n;i++)if(!memcmp(b+i,s,k))return 1;return 0;}
StpCheck stp_check_structure(const char *ext,uint64_t size,StpReadAt read,void *ctx){
    if(!ext||!read)return STP_CHECK_UNSUPPORTED;
    int jpg=eq(ext,"jpg")||eq(ext,"jpeg")||eq(ext,"jfif")||eq(ext,"jpe"),png=eq(ext,"png"),gif=eq(ext,"gif"),bmp=eq(ext,"bmp"),webp=eq(ext,"webp"),avi=eq(ext,"avi"),pdf=eq(ext,"pdf"),mp4=eq(ext,"mp4")||eq(ext,"mov")||eq(ext,"m4v")||eq(ext,"3gp"),zip=eq(ext,"zip")||eq(ext,"docx")||eq(ext,"xlsx")||eq(ext,"pptx")||eq(ext,"jar")||eq(ext,"epub")||eq(ext,"odt")||eq(ext,"apk")||eq(ext,"cbz");
    if(!(jpg||png||gif||bmp||webp||avi||pdf||mp4||zip))return STP_CHECK_UNSUPPORTED;
    unsigned char h[64],t[12];size_t n=size<sizeof(h)?(size_t)size:sizeof(h);
    if(!n)return STP_CHECK_SUSPECT;
    if(!read(ctx,0,h,n))return STP_CHECK_READ_ERROR;
    if(jpg){if(n<4||memcmp(h,"\xff\xd8\xff",3))return STP_CHECK_SUSPECT;if(!read(ctx,size-2,t,2))return STP_CHECK_READ_ERROR;return verdict(t[0]==255&&t[1]==217);}
    if(png){if(n<33||memcmp(h,"\x89PNG\r\n\x1a\n",8)||be32(h+8)!=13||memcmp(h+12,"IHDR",4)||!be32(h+16)||!be32(h+20))return STP_CHECK_SUSPECT;if(!read(ctx,size-12,t,12))return STP_CHECK_READ_ERROR;return verdict(!memcmp(t,"\0\0\0\0IEND\xae\x42\x60\x82",12));}
    if(gif){if(n<14||(memcmp(h,"GIF87a",6)&&memcmp(h,"GIF89a",6))||!le16(h+6)||!le16(h+8))return STP_CHECK_SUSPECT;if(!read(ctx,size-1,t,1))return STP_CHECK_READ_ERROR;return verdict(t[0]==0x3b);}
    if(bmp)return verdict(n>=26&&!memcmp(h,"BM",2)&&le32(h+2)>=26&&le32(h+2)<=size&&le32(h+10)>=26&&le32(h+10)<le32(h+2)&&le32(h+14)>=12&&le32(h+14)<=le32(h+10)-14);
    if(webp||avi)return verdict(n>=12&&!memcmp(h,"RIFF",4)&&!memcmp(h+8,webp?"WEBP":"AVI ",4)&&le32(h+4)>=4&&(uint64_t)le32(h+4)+8<=size);
    if(pdf){if(n<8||memcmp(h,"%PDF-",5))return STP_CHECK_SUSPECT;unsigned char tail[4096];size_t len=size<sizeof(tail)?(size_t)size:sizeof(tail);if(!read(ctx,size-len,tail,len))return STP_CHECK_READ_ERROR;return verdict(contains(tail,len,"%%EOF",5));}
    if(mp4){uint64_t at=0;int moov=0,mdat=0;unsigned count=0;while(at<size&&count++<4096){if(size-at<8)return STP_CHECK_SUSPECT;if(!read(ctx,at,h,8))return STP_CHECK_READ_ERROR;uint64_t len=be32(h),min=8;if(len==1){if(size-at<16)return STP_CHECK_SUSPECT;if(!read(ctx,at+8,h+8,8))return STP_CHECK_READ_ERROR;len=(uint64_t)be32(h+8)<<32|be32(h+12);min=16;}else if(!len)len=size-at;if(len<min||len>size-at)return STP_CHECK_SUSPECT;moov|=!memcmp(h+4,"moov",4);mdat|=!memcmp(h+4,"mdat",4);at+=len;}return at==size?verdict(moov&&mdat):STP_CHECK_UNSUPPORTED;}
    if(zip){if(n<22||(memcmp(h,"PK\003\004",4)&&memcmp(h,"PK\005\006",4)))return STP_CHECK_SUSPECT;size_t len=size<65557?(size_t)size:65557;unsigned char *b=malloc(len);if(!b)return STP_CHECK_READ_ERROR;if(!read(ctx,size-len,b,len)){free(b);return STP_CHECK_READ_ERROR;}StpCheck result=STP_CHECK_SUSPECT;for(size_t i=len-22;;--i){if(!memcmp(b+i,"PK\005\006",4)&&i+22+le16(b+i+20)==len){uint32_t off=le32(b+i+16),sz=le32(b+i+12);if(le16(b+i+4)||le16(b+i+6)||off==UINT32_MAX||sz==UINT32_MAX||le16(b+i+10)==65535)result=STP_CHECK_UNSUPPORTED;else result=verdict((uint64_t)off+sz<=size-len+i);break;}if(!i)break;}free(b);return result;}
    return STP_CHECK_UNSUPPORTED;
}
