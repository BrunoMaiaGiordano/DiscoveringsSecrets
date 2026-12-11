/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core.h"
#include "video_core.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void){
 for(int t=0;t<13;t++){assert(stp_review_match(.01,.8,t,0,0));assert(stp_review_match(-1,.8,t,0,0));assert(stp_review_match(.8,.8,t,1,0));assert(!stp_review_match(.79,.8,t,1,0));assert(stp_review_match(.79,.8,t,2,0));assert(stp_review_match(-1,.8,t,3,0));assert(!stp_review_match(-1,.8,t,1,0));assert(stp_review_match(NAN,.8,t,3,0));for(int f=1;f<13;f++)assert(stp_review_match(.9,.8,t,0,f)==(t==f));}
 unsigned char avi[12]={'R','I','F','F',0,0,0,0,'A','V','I',' '};assert(!strcmp(stp_video_format(avi,12),"avi"));
 unsigned char mp4[16]={0,0,0,16,'f','t','y','p','i','s','o','m',0,0,0,0};assert(!strcmp(stp_video_format(mp4,16),"mov"));memcpy(mp4+8,"avif",4);assert(!stp_video_format(mp4,16));
 unsigned char flv[9]={'F','L','V',1,1,0,0,0,9};assert(!strcmp(stp_video_format(flv,sizeof flv),"flv"));
 unsigned char asf[16]={0x30,0x26,0xb2,0x75,0x8e,0x66,0xcf,0x11,0xa6,0xd9,0,0xaa,0,0x62,0xce,0x6c};assert(!strcmp(stp_video_format(asf,sizeof asf),"asf"));
 unsigned char ts[389]={0};ts[0]=ts[188]=ts[376]=0x47;assert(!strcmp(stp_video_format(ts,sizeof ts),"mpegts"));assert(!stp_video_format(ts,376));
 memset(ts,0,sizeof ts);ts[4]=ts[196]=ts[388]=0x47;assert(!strcmp(stp_video_format(ts,sizeof ts),"mpegts"));
 StpVideoSampler s={0};assert(stp_video_sample(&s,0,3000));assert(!stp_video_sample(&s,2999,3000));assert(stp_video_sample(&s,3000,3000));return 0;
}
