/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "discovery_policy.h"
#include "analysis_policy.h"
#include <assert.h>
int main(void){
    assert(stp_defer_discovery(1,0,0,0,2,0));
    assert(!stp_defer_discovery(1,0,0,0,2,1));
    assert(stp_defer_discovery(1,0,0,0,0,0));
    assert(stp_defer_discovery(1,0,0,0,1,0));
    assert(!stp_defer_discovery(1,1,0,0,2,0));
    assert(!stp_defer_discovery(1,0,1,0,2,0));
    assert(!stp_defer_discovery(1,0,0,1,2,0));
    assert(!stp_defer_discovery(0,0,0,0,2,0));
    assert(stp_deferred_media_kind("JPG")==1);
    assert(stp_deferred_media_kind("mp4")==2);
    assert(stp_deferred_media_kind("pdf")==0);
    assert(stp_deferred_media_kind("zip")==0);
    assert(stp_deferred_media_kind(0)==0);
    assert(stp_ai_mode_from_menu(0)==STP_AI_FULL);
    assert(stp_ai_mode_from_menu(1)==STP_AI_FAST);
    assert(stp_ai_mode_from_menu(2)==STP_AI_IMAGES);
    assert(stp_ai_mode_from_menu(3)==STP_AI_OFF);
    assert(stp_ai_mode_from_menu(-1)==STP_AI_OFF);
    for(int mode=0;mode<4;mode++){
        assert(stp_ai_should_score(mode,1,0,0)==(mode!=STP_AI_OFF));
        assert(stp_ai_should_score(mode,0,1,0)==(mode==0||mode==1));
        assert(stp_ai_should_score(mode,0,0,1)==(mode==0||mode==1));
        assert(!stp_ai_should_score(mode,0,0,0));
    }
    return 0;
}
