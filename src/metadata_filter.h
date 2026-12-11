/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_METADATA_FILTER_H
#define STP_METADATA_FILTER_H
#include <string.h>
#include <stdint.h>
#include "artifact_filter.h"
static inline int stp_ext_equal(const char *a,const char *b){
    while(*a&&*b){unsigned char c=(unsigned char)*a++;if(c>='A'&&c<='Z')c=(unsigned char)(c+('a'-'A'));if(c!=(unsigned char)*b++)return 0;}
    return !*a&&!*b;
}
/* Schedule small named still images early without excluding other candidates. */
static inline int stp_image_extension(const char *ext){
    static const char *const images[]={"jpg","jpeg","jfif","jpe","png","bmp","dib","gif","webp","tif","tiff","avif","heic","heif","hif","tga","psd","jp2","j2k","jpf","jpx","ico","dng","cr2","cr3","nef","arw","raf","jxl","jxr","wdp","hdp","pcx"};
    if(!ext)return 0;
    for(size_t i=0;i<sizeof(images)/sizeof(*images);i++)if(stp_ext_equal(ext,images[i]))return 1;
    return 0;
}
static inline int stp_metadata_preview_first(const char *ext,uint64_t size){return size>0&&size<=UINT64_C(16777216)&&stp_image_extension(ext);}
static inline int stp_video_extension(const char *ext){
    static const char *const v[]={"avi","mp4","m4v","mov","mkv","webm","mpg","mpeg","mpe","m2v","mpv","qt","3gp","3g2","m4p","mts","m2ts","ts","wmv","asf","flv","vob"};
    if(!ext)return 0;for(size_t i=0;i<sizeof(v)/sizeof(*v);i++)if(stp_ext_equal(ext,v[i]))return 1;return 0;
}
/* Named documents: extension identifies a candidate, not verified content. */
static inline int stp_document_extension(const char *ext){
    static const char *const docs[]={"doc","docx","xls","xlsx","ppt","pptx","odt","ods","odp","rtf","txt","csv","epub","msg","eml","sqlite","db"};
    if(!ext)return 0;
    for(size_t i=0;i<sizeof(docs)/sizeof(*docs);i++)if(stp_ext_equal(ext,docs[i]))return 1;
    return 0;
}
/* Named media filter for Quick and Deep directory discovery. PDF support is retained. */
static inline int stp_media_name(const char *name){
    if(stp_artifact_category(name))return 1;
    const char *ext=name?strrchr(name,'.'):NULL;
    return ext&&ext[1]&&(stp_image_extension(ext+1)||stp_video_extension(ext+1)||stp_document_extension(ext+1)||stp_ext_equal(ext+1,"pdf"));
}
/* Optional speed/coverage tradeoff, never the default. Deleted files always
   get header inspection, as do extensionless and common opaque cache names. */
static inline int stp_metadata_probe_name(const char *name,int deleted,int fast,int ultra){
    if(!fast||deleted||!name||stp_artifact_category(name))return 1;
    const char *ext=strrchr(name,'.');if(!ext||ext==name||!ext[1])return 1;
    if(stp_document_extension(ext+1))return 1;
    static const char *const media[]={"jpg","jpeg","jfif","jpe","png","bmp","dib","gif","webp","tif","tiff","avif","heic","heif","hif","tga","psd","jp2","j2k","jpf","jpx","ico","dng","cr2","cr3","nef","arw","raf","jxl","jxr","wdp","hdp","pcx","pdf","avi","mp4","m4v","mov","mkv","webm","mpg","mpeg","mpe","m2v","mpv","qt","3gp","3g2","m4p","mts","m2ts","ts","wmv","asf","flv","vob","dat","bin","tmp","cache","blob","download","part","raw"};
    static const char *const archives[]={"zip","7z","rar","tar","gz","tgz","jar","docx","xlsx","pptx","odt","ods","odp","apk","epub","cbz","cbr","gzip"};
    for(size_t i=0;i<sizeof(media)/sizeof(*media);i++)if(stp_ext_equal(ext+1,media[i]))return 1;
    if(ultra)for(size_t i=0;i<sizeof(archives)/sizeof(*archives);i++)if(stp_ext_equal(ext+1,archives[i]))return 1;
    return 0;
}
/* Three independent quick modes. No raw carving or archive expansion. */
static inline int stp_named_candidate(const char *name){
    if(stp_artifact_category(name))return 1;
    if(!name)return 0;const char *e=strrchr(name,'.');if(!e||e==name||!e[1])return 0;
    if(stp_document_extension(e+1))return 1;
    static const char *const exts[]={"jpg","jpeg","jfif","jpe","png","bmp","dib","gif","webp","tif","tiff","avif","heic","heif","hif","tga","psd","jp2","j2k","jpf","jpx","ico","dng","cr2","cr3","nef","arw","raf","jxl","jxr","wdp","hdp","pcx","pdf","avi","mp4","m4v","mov","mkv","webm","mpg","mpeg","mpe","m2v","mpv","qt","3gp","3g2","m4p","mts","m2ts","ts","wmv","asf","flv","vob","zip","7z","rar","tar","gz","tgz","jar","docx","xlsx","pptx","odt","ods","odp","apk","epub","cbz","cbr","gzip"};
    for(size_t i=0;i<sizeof(exts)/sizeof(*exts);i++)if(stp_ext_equal(e+1,exts[i]))return 1;return 0;
}
static inline int stp_quick_candidate(const char *name,int catalog,int alterations){
    return alterations|| (catalog?stp_named_candidate(name):stp_metadata_probe_name(name,0,1,1));
}
/* The caller only requests unselected items from the visible grid. State 4
   is a failed background video attempt; allow one selected retry. */
static inline int stp_preview_request_allowed(int kind,int visible,int selected,int state){
    return visible&&((state==0&&(kind==1||kind==2))||(kind==2&&selected&&state==4));
}
/* Bound each allocation/read, not the whole scan. A session-wide quota
   silently deprived later results of previews. */
static inline int stp_quick_preview_allowed(uint64_t size){
    return size>0&&size<=UINT64_C(67108864);
}
#endif
