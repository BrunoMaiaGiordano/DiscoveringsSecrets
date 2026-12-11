/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_MOBILE_H
#define STP_MOBILE_H
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#define STP_MOBILE_ID 4096
#define STP_MOBILE_NAME 1024
typedef struct {
    wchar_t device[STP_MOBILE_ID], object[STP_MOBILE_ID];
    wchar_t persistent[STP_MOBILE_ID], label[STP_MOBILE_NAME];
} StpMobileSource;
typedef struct {
    void *ctx;
    int (*stop)(void *);
    int (*accept)(void *, const BYTE *, size_t);
    void (*file)(void *, const wchar_t *, const BYTE *, size_t);
    void (*error)(void *, const wchar_t *, const char *);
    void (*skip)(void *);
    void (*progress)(void *,uint64_t,uint64_t);
    void (*phase)(void *,unsigned);
} StpMobileCallbacks;
#ifdef __cplusplus
extern "C" {
#endif
/* Select one device and one exposed storage/folder, with no write access. */
int stp_mobile_choose(HWND owner, HWND anchor, StpMobileSource *source);
/* COM must already be initialized in the calling worker apartment. */
int stp_mobile_scan(const StpMobileSource *source,const StpMobileCallbacks *callbacks);
#ifdef __cplusplus
}
#endif
#endif
