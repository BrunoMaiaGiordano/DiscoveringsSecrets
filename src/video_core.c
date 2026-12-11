/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video_core.h"
#include "image_formats.h"
#include <string.h>
#include <limits.h>
static uint32_t be32(const unsigned char *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
const char *stp_video_format(const unsigned char *b,size_t n){
    if(!b)return NULL;
    if(n>=12&&!memcmp(b,"RIFF",4)&&!memcmp(b+8,"AVI ",4))return "avi";
    if(n>=4&&!memcmp(b,"\x1a\x45\xdf\xa3",4))return "matroska";
    if(n>=9&&!memcmp(b,"FLV",3)&&b[3]==1)return "flv";
    static const unsigned char asf[16]={0x30,0x26,0xb2,0x75,0x8e,0x66,0xcf,0x11,0xa6,0xd9,0,0xaa,0,0x62,0xce,0x6c};
    if(n>=16&&!memcmp(b,asf,16))return "asf";
    if(n>=377&&b[0]==0x47&&b[188]==0x47&&b[376]==0x47)return "mpegts";
    if(n>=389&&b[4]==0x47&&b[196]==0x47&&b[388]==0x47)return "mpegts";
    if(n>=4&&!memcmp(b,"\0\0\1\xba",4))return "mpeg";
    if(n>=4&&!memcmp(b,"\0\0\1\xb3",4))return "mpegvideo";
    if(n>=12&&!memcmp(b+4,"ftyp",4)){
        uint32_t size=be32(b);if(size<16||size>1048576)return NULL;
        if(stp_image_format(b,n))return NULL;
        return "mov";
    }
    /* QuickTime files without ftyp. The demuxer validates atoms and stream type. */
    if(n>=8&&be32(b)>=8&&(!memcmp(b+4,"moov",4)||!memcmp(b+4,"mdat",4)||!memcmp(b+4,"wide",4)))return "mov";
    return NULL;
}
int stp_video_sample(StpVideoSampler *s,int64_t ms,unsigned interval){
    if(!s||!interval)return 0;
    if(!s->started){s->started=1;s->first_ms=ms;s->last_ms=ms;s->next_ms=ms>INT64_MAX-(int64_t)interval?INT64_MAX:ms+(int64_t)interval;s->count=1;return 1;}
    if(ms<s->next_ms||ms<=s->last_ms)return 0;
    s->last_ms=ms;s->next_ms=ms>INT64_MAX-(int64_t)interval?INT64_MAX:ms+(int64_t)interval;++s->count;return 1;
}
