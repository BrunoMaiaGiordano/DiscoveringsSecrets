/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_ANALYSIS_POLICY_H
#define STP_ANALYSIS_POLICY_H
/* Keep existing internal IDs; the UI orders images-only before recovery. */
enum { STP_AI_FULL=0, STP_AI_FAST=1, STP_AI_OFF=2, STP_AI_IMAGES=3 };
static inline int stp_ai_mode_from_menu(int index){
    switch(index){case 0:return STP_AI_FULL;case 1:return STP_AI_FAST;case 2:return STP_AI_IMAGES;case 3:return STP_AI_OFF;default:return STP_AI_OFF;}
}
static inline int stp_ai_should_score(int mode,int image,int pdf,int video){
    if(mode==STP_AI_IMAGES)return image&&!pdf&&!video;
    return (mode==STP_AI_FULL||mode==STP_AI_FAST)&&(image||pdf||video);
}
#endif
