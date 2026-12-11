/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "image_formats.h"
#include <stdint.h>
#include <string.h>
static unsigned le16(const unsigned char *p){return p[0]|(unsigned)p[1]<<8;}
static unsigned be16(const unsigned char *p){return p[1]|(unsigned)p[0]<<8;}
static uint32_t u32(const unsigned char *p,int le){return le?(uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24:(uint32_t)p[3]|(uint32_t)p[2]<<8|(uint32_t)p[1]<<16|(uint32_t)p[0]<<24;}
static const char *tiff(const unsigned char *p,size_t n,int le){
    if(n>=16&&le&&!memcmp(p+8,"CR\2\0",4))return "cr2";
    uint32_t off=u32(p+4,le);if(off<8||off>n||n-off<2)return "tif";
    unsigned count=le?le16(p+off):be16(p+off);int raw=0,nikon=0,sony=0;
    for(unsigned i=0;i<count&&i<4096;i++){
        size_t at=(size_t)off+2+(size_t)i*12;if(at>n||n-at<12)break;
        const unsigned char *e=p+at;unsigned tag=le?le16(e):be16(e),type=le?le16(e+2):be16(e+2);uint32_t k=u32(e+4,le);
        if(tag==50706&&type==1&&k==4)return "dng";
        if(tag==330||tag==33421||tag==33422)raw=1;
        if(tag==262&&type==3&&k==1){unsigned v=le?le16(e+8):be16(e+8);if(v==32803||v==34892)raw=1;}
        if(tag==259&&type==3&&k==1){unsigned v=le?le16(e+8):be16(e+8);if(v==34713||v==32767||v==32769)raw=1;}
        if(tag==271&&type==2&&k>=4&&k<=256){uint32_t a=u32(e+8,le);const unsigned char *s=k<=4?e+8:(a<=n&&k<=n-a?p+a:NULL);if(s){nikon=k>=5&&!memcmp(s,"NIKON",5);sony=!memcmp(s,"SONY",4);}}
    }
    if(raw&&nikon)return "nef";if(raw&&sony)return "arw";return "tif";
}
static const char *bmff(const unsigned char *p,size_t n){
    if(n<16||memcmp(p+4,"ftyp",4))return NULL;
    uint32_t z=u32(p,0);if(z<16||z>1048576||z%4)return NULL;
    int heic=0,heif=0,avif=0,cr3=0;
    for(size_t i=8;i+4<=n&&i+4<=z;i+=4){if(i==12)continue;const unsigned char *q=p+i;
        if(!memcmp(q,"avif",4)||!memcmp(q,"avis",4))avif=1;
        if(!memcmp(q,"heic",4)||!memcmp(q,"heix",4)||!memcmp(q,"hevc",4)||!memcmp(q,"hevx",4)||!memcmp(q,"heim",4)||!memcmp(q,"heis",4)||!memcmp(q,"hevm",4)||!memcmp(q,"hevs",4))heic=1;
        if(!memcmp(q,"mif1",4)||!memcmp(q,"msf1",4)||!memcmp(q,"miaf",4))heif=1;
        if(!memcmp(q,"crx ",4))cr3=1;
    }
    if(cr3)return "cr3";if(avif)return "avif";if(heic)return "heic";if(heif)return "heif";return NULL;
}
const char *stp_image_format(const unsigned char *p,size_t n){
    if(!p)return NULL;
    if(n>=3&&p[0]==255&&p[1]==216&&p[2]==255)return "jpg";
    if(n>=8&&!memcmp(p,"\x89PNG\r\n\x1a\n",8))return "png";
    if(n>=6&&(!memcmp(p,"GIF87a",6)||!memcmp(p,"GIF89a",6)))return "gif";
    if(n>=2&&!memcmp(p,"BM",2))return "bmp";
    if(n>=12&&!memcmp(p,"RIFF",4)&&!memcmp(p+8,"WEBP",4))return "webp";
    if(n>=8&&!memcmp(p,"II\x2a\0",4))return tiff(p,n,1);
    if(n>=8&&!memcmp(p,"MM\0\x2a",4))return tiff(p,n,0);
    if(n>=8&&(!memcmp(p,"II\x2b\0\x08\0\0\0",8)||!memcmp(p,"MM\0\x2b\0\x08\0\0",8)))return "tif";
    if(n>=4&&(!memcmp(p,"II\xbc\x01",4)||!memcmp(p,"MM\x01\xbc",4)))return "jxr";
    if(n>=12&&!memcmp(p,"\0\0\0\x0c" "jP  \r\n\x87\n",12))return "jp2";
    if(n>=4&&!memcmp(p,"\xff\x4f\xff\x51",4))return "j2k";
    if(n>=12&&!memcmp(p,"\0\0\0\x0c" "JXL \r\n\x87\n",12))return "jxl";
    if(n>=2&&p[0]==0xff&&p[1]==0x0a)return "jxl";
    if(n>=16&&!memcmp(p,"FUJIFILMCCD-RAW ",16))return "raf";
    if(n>=26&&!memcmp(p,"8BPS\0\1\0\0\0\0\0\0",12)&&be16(p+12)>=1&&be16(p+12)<=56&&u32(p+14,0)&&u32(p+18,0))return "psd";
    if(n>=22&&!memcmp(p,"\0\0\1\0",4)&&le16(p+4)&&le16(p+4)<=1024&&p[9]==0&&u32(p+14,1)&&u32(p+18,1)>=6u+16u*le16(p+4))return "ico";
    const char *f=bmff(p,n);if(f)return f;
    if(n>=128&&p[0]==10&&(p[1]==0||p[1]==2||p[1]==3||p[1]==4||p[1]==5)&&p[2]==1&&(p[3]==1||p[3]==2||p[3]==4||p[3]==8)&&le16(p+8)>=le16(p+4)&&le16(p+10)>=le16(p+6)&&p[64]==0&&p[65]>=1&&p[65]<=4&&le16(p+66)>0&&!(le16(p+66)&1)&&8u*le16(p+66)>=(unsigned)(le16(p+8)-le16(p+4)+1)*p[3])return "pcx";
    /* TGA has no fixed initial magic: conservative header candidate only. */
    if(n>=18&&p[1]<=1&&(p[2]==1||p[2]==2||p[2]==3||p[2]==9||p[2]==10||p[2]==11)&&le16(p+12)&&le16(p+14)&&!(p[17]&0xc0)){
        int base=p[2]&7;unsigned bits=p[16];
        if(base==1&&p[1]==1&&le16(p+5)&& (p[7]==15||p[7]==16||p[7]==24||p[7]==32)&&(bits==8||bits==16))return "tga";
        if(p[1]==0&&!le16(p+3)&&!le16(p+5)&&!p[7]&&((base==2&&(bits==15||bits==16||bits==24||bits==32))||(base==3&&(bits==8||bits==16))))return "tga";
    }
    return NULL;
}
