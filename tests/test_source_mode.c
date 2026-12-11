/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "source_mode.h"
#include <assert.h>
int main(void){
    assert(STP_SCAN_MODE_COUNT==3&&STP_MTP_MODE_COUNT==2);
    for(int k=STP_SOURCE_FOLDER;k<=STP_SOURCE_PHYSICAL;k++){
        StpScanPolicy q=stp_scan_policy((StpSourceKind)k,STP_SCAN_QUICK,-1);
        assert(q.valid&&q.allocated_only&&!q.ultra&&!q.extension_only&&q.metadata_only==(k!=STP_SOURCE_FOLDER));
        StpScanPolicy d=stp_scan_policy((StpSourceKind)k,STP_SCAN_DEEP,-1);
        assert(d.image_source&&d.volume_source==(k==STP_SOURCE_FOLDER));
        assert(d.valid&&!d.allocated_only&&!d.metadata_only&&d.extension_only&&!d.ultra);
        StpScanPolicy a=stp_scan_policy((StpSourceKind)k,STP_SCAN_DEEP_ARCHIVES,-1);
        assert(a.image_source&&a.volume_source==(k==STP_SOURCE_FOLDER));
        assert(a.valid&&!a.allocated_only&&!a.metadata_only&&!a.extension_only&&a.ultra);
        assert(!stp_scan_policy((StpSourceKind)k,3,0).valid);
    }
    assert(!stp_scan_policy(STP_SOURCE_NONE,0,0).valid);
    assert(stp_drive_root(L"F:\\")&&stp_drive_root(L"d:\\"));
    assert(!stp_drive_root(L"F:")&&!stp_drive_root(L"F:\\folder")&&!stp_drive_root(L"\\\\server\\share")&&!stp_drive_root(L""));
    StpScanPolicy m=stp_scan_policy(STP_SOURCE_MOBILE,-1,STP_MTP_FILES);assert(m.valid&&m.mobile&&!m.ultra&&!m.image_source);
    m=stp_scan_policy(STP_SOURCE_MOBILE,-1,STP_MTP_ARCHIVES);assert(m.valid&&m.mobile&&m.ultra&&!m.image_source);
    assert(!stp_scan_policy(STP_SOURCE_MOBILE,0,2).valid);return 0;
}
