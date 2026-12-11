/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "preview_identity.h"
#include <assert.h>
int main(void){
    StpPreviewKey a={1,2,{16777216,56,3,1,1,0},2087546,42,4096},b=a;
    assert(stp_preview_key_equal(a,b)); b.source=3;assert(!stp_preview_item_equal(a,b));
    b=a;b.store=4;assert(!stp_preview_key_equal(a,b));b=a;b.locator.inode++;assert(!stp_preview_item_equal(a,b));
    b=a;b.locator.sequence++;assert(!stp_preview_item_equal(a,b));b=a;b.locator.deleted=0;assert(!stp_preview_item_equal(a,b));
    b=a;b.locator.fs_offset++;assert(!stp_preview_item_equal(a,b));b=a;b.locator.raw=1;assert(!stp_preview_item_equal(a,b));
    b=a;b.locator.kind=2;assert(!stp_preview_item_equal(a,b));b=a;b.size++;assert(!stp_preview_item_equal(a,b));
    b=a;b.offset++;assert(stp_preview_item_equal(a,b)&&!stp_preview_key_equal(a,b));b=a;b.pixels++;assert(!stp_preview_key_equal(a,b));return 0;
}
