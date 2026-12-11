/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DS_PREVIEW_IDENTITY_H
#define DS_PREVIEW_IDENTITY_H
#include <stdint.h>
#include <stddef.h>
typedef struct { uint64_t fs_offset,inode; uint32_t sequence; int deleted,kind,raw; } StpFileLocator;
static inline int stp_locator_equal(StpFileLocator a,StpFileLocator b){
    return a.fs_offset==b.fs_offset&&a.inode==b.inode&&a.sequence==b.sequence&&a.deleted==b.deleted&&a.kind==b.kind&&a.raw==b.raw;
}
typedef struct { uintptr_t source,store; StpFileLocator locator; uint64_t size,offset; size_t pixels; } StpPreviewKey;
static inline int stp_preview_item_equal(StpPreviewKey a,StpPreviewKey b){
    return a.source==b.source&&a.store==b.store&&a.size==b.size&&stp_locator_equal(a.locator,b.locator);
}
static inline int stp_preview_key_equal(StpPreviewKey a,StpPreviewKey b){
    return stp_preview_item_equal(a,b)&&a.offset==b.offset&&a.pixels==b.pixels;
}
#endif
