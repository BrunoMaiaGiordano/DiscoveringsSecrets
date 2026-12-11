/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "folder_scope.h"
#include <assert.h>
int main(void){
    assert(stp_folder_contains(L"\\\\?\\Volume{A}\\",L"\\\\?\\Volume{A}\\photo.jpg"));
    assert(stp_folder_contains(L"\\\\?\\Volume{A}\\",L"\\\\?\\Volume{A}\\"));
    assert(!stp_folder_contains(L"\\\\?\\Volume{A}\\",L"\\\\?\\Volume{B}\\photo.jpg"));
    assert(stp_folder_contains(L"E:\\Photos",L"E:\\Photos\\nested\\photo.jpg"));
    assert(!stp_folder_contains(L"E:\\Photos",L"E:\\PhotosBackup\\photo.jpg"));
    assert(!stp_folder_contains(L"E:\\Photos",L"F:\\Photos\\photo.jpg"));
    assert(!stp_folder_contains(L"",L"F:\\Photos\\photo.jpg"));
    assert(!stp_folder_contains(L"E:\\Photos",L"E:\\photos\\photo.jpg"));
    return 0;
}
