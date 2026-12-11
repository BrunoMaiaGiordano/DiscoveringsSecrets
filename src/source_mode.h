/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_SOURCE_MODE_H
#define STP_SOURCE_MODE_H
typedef enum { STP_SOURCE_NONE, STP_SOURCE_FOLDER, STP_SOURCE_RAW, STP_SOURCE_PHYSICAL, STP_SOURCE_MOBILE } StpSourceKind;
enum { STP_SCAN_QUICK, STP_SCAN_DEEP, STP_SCAN_DEEP_ARCHIVES, STP_SCAN_MODE_COUNT };
enum { STP_MTP_FILES, STP_MTP_ARCHIVES, STP_MTP_MODE_COUNT };
typedef struct { int valid, image_source, mobile, metadata_only, allocated_only, extension_only, ultra, volume_source; } StpScanPolicy;
/* One UI selection maps to one policy; MTP uses its own independent row. */
static inline StpScanPolicy stp_scan_policy(StpSourceKind kind,int row,int mtp_row){
    StpScanPolicy p={0};
    if(kind==STP_SOURCE_MOBILE){
        if(mtp_row<0||mtp_row>=STP_MTP_MODE_COUNT)return p;
        p.valid=1;p.mobile=1;p.ultra=mtp_row==STP_MTP_ARCHIVES;return p;
    }
    if((kind!=STP_SOURCE_FOLDER&&kind!=STP_SOURCE_RAW&&kind!=STP_SOURCE_PHYSICAL)||row<0||row>=STP_SCAN_MODE_COUNT)return p;
    p.valid=1;p.volume_source=kind==STP_SOURCE_FOLDER&&row!=STP_SCAN_QUICK;p.image_source=kind!=STP_SOURCE_FOLDER||p.volume_source;
    p.metadata_only=p.image_source&&row==STP_SCAN_QUICK;
    p.allocated_only=row==STP_SCAN_QUICK;
    p.extension_only=row==STP_SCAN_DEEP;
    p.ultra=row==STP_SCAN_DEEP_ARCHIVES;
    return p;
}
/* Accept a drive root only: deep recovery of a subfolder cannot be scoped
   reliably after deletion. Never silently expand a subfolder to a volume. */
#include <wchar.h>
static inline int stp_drive_root(const wchar_t *s){
    return s&&((s[0]>=L'A'&&s[0]<=L'Z')||(s[0]>=L'a'&&s[0]<=L'z'))&&s[1]==L':'&&s[2]==L'\\'&&s[3]==0;
}
#endif
