/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "quick_scan.h"
#include "metadata_filter.h"
#include "image_formats.h"
#include "video_core.h"
static int e(const char *a,const char *b){return a&&b&&stp_ext_equal(a,b);}
const char *stp_quick_format(const unsigned char *b,size_t n){
    if(!b)return NULL;
    if(n>=5&&!memcmp(b,"%PDF-",5))return "pdf";
    if(n>=4&&(!memcmp(b,"PK\003\004",4)||!memcmp(b,"PK\005\006",4)))return "zip";
    if(n>=6&&!memcmp(b,"7z\xbc\xaf\x27\x1c",6))return "7z";
    if(n>=7&&!memcmp(b,"Rar!\x1a\x07",6))return "rar";
    if(n>=3&&b[0]==31&&b[1]==139&&b[2]==8)return "gz";
    if(n>=262&&!memcmp(b+257,"ustar",5))return "tar";
    const char *f=stp_image_format(b,n);if(f)return f;
    return stp_video_format(b,n);
}
int stp_quick_matches(const char *x,const char *f){
    if(!x||!f)return 0;if(e(x,f))return 1;
    if(e(f,"jpg"))return e(x,"jpeg")||e(x,"jfif")||e(x,"jpe");
    if(e(f,"bmp"))return e(x,"dib");
    if(e(f,"tif")||e(f,"dng")||e(f,"cr2")||e(f,"nef")||e(f,"arw"))return e(x,"tif")||e(x,"tiff")||e(x,"dng")||e(x,"cr2")||e(x,"nef")||e(x,"arw");
    if(e(f,"heic")||e(f,"heif"))return e(x,"heic")||e(x,"heif")||e(x,"hif");
    if(e(f,"jxr"))return e(x,"wdp")||e(x,"hdp");
    if(e(f,"jp2")||e(f,"j2k"))return e(x,"jp2")||e(x,"j2k")||e(x,"jpf")||e(x,"jpx");
    if(e(f,"mov"))return e(x,"mp4")||e(x,"m4v")||e(x,"mov")||e(x,"qt")||e(x,"3gp")||e(x,"3g2")||e(x,"m4p");
    if(e(f,"asf"))return e(x,"wmv");
    if(e(f,"mpegts"))return e(x,"ts")||e(x,"mts")||e(x,"m2ts");
    if(e(f,"matroska"))return e(x,"mkv")||e(x,"webm");
    if(e(f,"mpeg")||e(f,"mpegvideo"))return e(x,"mpg")||e(x,"mpeg")||e(x,"mpe")||e(x,"m2v")||e(x,"mpv")||e(x,"vob");
    if(e(f,"zip"))return e(x,"docx")||e(x,"xlsx")||e(x,"pptx")||e(x,"odt")||e(x,"ods")||e(x,"odp")||e(x,"jar")||e(x,"apk")||e(x,"epub")||e(x,"cbz");
    if(e(f,"rar"))return e(x,"cbr");if(e(f,"gz"))return e(x,"gzip")||e(x,"tgz");return 0;
}
