/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_FOLDER_SCOPE_H
#define STP_FOLDER_SCOPE_H
#include <wchar.h>
/* Exact canonical components: fail closed for ambiguous case-sensitive directories.
   Both inputs must be resolved handle paths, not relative paths or lexical aliases. */
static inline int stp_folder_contains(const wchar_t *root,const wchar_t *path){
    if(!root||!path||!*root||!*path)return 0;
    size_t n=wcslen(root);
    while(n&&root[n-1]==L'\\')--n;
    if(!n||wcsncmp(root,path,n))return 0;
    return path[n]==0||path[n]==L'\\';
}
#endif
