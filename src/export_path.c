/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "export_path.h"
#include "artifact_filter.h"
#include <stdlib.h>
#include <stdint.h>
#include <wctype.h>
#include <string.h>
#include <stdio.h>
static int sep(wchar_t c){return c==L'/'||c==L'\\';}
static int reserved(const wchar_t *s,size_t n){
    wchar_t b[8]={0};size_t k=0;while(k<n&&s[k]!=L'.'&&k<7){b[k]=towupper(s[k]);k++;}
    if(k==3&&(!wcscmp(b,L"CON")||!wcscmp(b,L"PRN")||!wcscmp(b,L"AUX")||!wcscmp(b,L"NUL")))return 1;
    return k==4&&(!wcsncmp(b,L"COM",3)||!wcsncmp(b,L"LPT",3))&&((b[3]>=L'1'&&b[3]<=L'9')||b[3]==0xb9||b[3]==0xb2||b[3]==0xb3);
}
static void encode(wchar_t **o,wchar_t c){static const wchar_t h[]=L"0123456789ABCDEF";unsigned v=(unsigned)c;*(*o)++=L'%';for(int i=12;i>=0;i-=4)*(*o)++=h[(v>>i)&15];}
static void component(wchar_t **o,const wchar_t *s,size_t n){int res=reserved(s,n);for(size_t i=0;i<n;i++){wchar_t c=s[i];if(c==L'%'||c<32||wcschr(L"<>:\"|?*",c)||(i==0&&res)||((c==L'.'||c==L' ')&&(i==n-1||(n==2&&s[0]==L'.'&&s[1]==L'.'))))encode(o,c);else *(*o)++=c;}}
/* Strictly parse the synthetic labels emitted by raw_scan.c and deep.c.
   The byte length distinguishes alternative candidates at the same offset.
   Keep the full source label (including the carving method) in the manifest. */
static int decimal(const wchar_t **p,uint64_t *value){
    const wchar_t *q=*p;uint64_t v=0;if(*q<L'0'||*q>L'9')return 0;
    do{unsigned d=(unsigned)(*q-L'0');if(v>(UINT64_MAX-d)/10)return 0;v=v*10+d;++q;}while(*q>=L'0'&&*q<=L'9');
    *p=q;*value=v;return 1;
}
static int ext_in(const wchar_t *ext,const wchar_t *const *list){
    for(;*list;++list)if(!wcscmp(ext,*list))return 1;return 0;
}
static int carve_path(wchar_t *out,size_t cap,const wchar_t *mark,const wchar_t **tail){
    static const wchar_t *const images[]={L"jpg",L"jpeg",L"jfif",L"png",L"bmp",L"webp",L"gif",L"ico",L"tif",L"tiff",L"heic",L"heif",L"avif",L"jp2",L"j2k",L"jxl",L"jxr",L"tga",L"psd",L"dng",L"cr2",L"cr3",L"nef",L"arw",L"raf",L"pcx",NULL};
    static const wchar_t *const videos[]={L"avi",L"mp4",L"mov",L"mkv",L"webm",L"mpg",L"mpeg",L"m4v",L"3gp",L"wmv",L"flv",L"ts",NULL};
    static const wchar_t *const archives[]={L"zip",L"7z",L"rar",L"tar",L"gz",NULL};
    const wchar_t *p=wcschr(mark+3,L'/');uint64_t off,len;wchar_t ext[16];size_t n=0;
    if(!p||wcsncmp(++p,L"offset=",7))return 0;p+=7;
    if(!decimal(&p,&off)||wcsncmp(p,L"/length=",8))return 0;p+=8;
    if(!decimal(&p,&len)||!len||len>UINT64_MAX-off||wcsncmp(p,L"].",2))return 0;p+=2;
    while(*p&&!(p[0]==L'!'&&p[1]==L'/')){wchar_t c=*p++;if(c>=L'A'&&c<=L'Z')c+=L'a'-L'A';if(n>=15||!((c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')))return 0;ext[n++]=c;}
    if(!n)return 0;ext[n]=0;
    const wchar_t *category=ext_in(ext,images)?L"Images":ext_in(ext,videos)?L"Videos":!wcscmp(ext,L"pdf")?L"Documents":ext_in(ext,archives)?L"Archives":L"Other";
    int wrote=swprintf(out,cap,L"Media/Recovered_by_signature/%ls/offset_%llu_length_%llu.%ls",category,(unsigned long long)off,(unsigned long long)len,ext);
    if(wrote<=0||(size_t)wrote>=cap)return 0;
    if(*p){if(!ext_in(ext,archives)||!p[2])return 0;*tail=p+2;}else *tail=NULL;
    return 1;
}
wchar_t *stp_export_path(const wchar_t *source){
    if(!source||!*source)return NULL;size_t n=wcslen(source);if(n>32767||n>(SIZE_MAX/sizeof(wchar_t)-80)/6)return NULL;
    wchar_t *out=calloc(n*6+80,sizeof(wchar_t)),*o=out;if(!out)return NULL;
    const wchar_t *p=source;const wchar_t *mark=wcsstr(p,L"!/[FS@");const wchar_t *carve=wcsstr(p,L"!/[unallocated_carve/");const wchar_t *raw=wcsstr(p,L"!/[raw_signature/");if(raw&&(!carve||raw<carve))carve=raw;
    if(mark&&(!carve||mark<carve)){const wchar_t *end=wcsstr(mark,L"]/");const wchar_t *inode=wcsstr(mark,L"/inode=");if(end&&inode&&inode<end){wcscpy(o,L"Media/Partitions/");o+=wcslen(o);const wchar_t *part=mark+3,*slash=wcschr(part,L'/');if(!slash||slash>=inode)goto fail;component(&o,part,(size_t)(slash-part));*o++=L'/';component(&o,slash+1,(size_t)(inode-slash-1));*o++=L'/';p=end+2;}else goto fail;}
    else if(carve){const wchar_t *tail=NULL;if(!carve_path(out,n*6+80,carve,&tail))goto fail;if(!tail)return out;o=out+wcslen(out);wcscpy(o,L".contents/");o+=10;p=tail;}
    else{wcscpy(o,L"Media/");o+=wcslen(o);if(!wcsncmp(p,L"\\\\?\\UNC\\",8)){wcscpy(o,L"UNC/");o+=4;p+=8;}else if(!wcsncmp(p,L"\\\\?\\",4))p+=4;else if(sep(p[0])&&sep(p[1])){wcscpy(o,L"UNC/");o+=4;p+=2;}if(p[0]&&p[1]==L':'&&iswalpha(p[0])){*o++=towupper(p[0]);*o++=L'/';p+=2;}}
    while(*p){while(sep(*p))p++;if(!*p)break;const wchar_t *q=p;while(*q&&!sep(*q)&&!(q[0]==L'!'&&q[1]==L'/'))q++;if(q==p)goto fail;component(&o,p,(size_t)(q-p));if(q[0]==L'!'&&q[1]==L'/'){wcscpy(o,L".contents");o+=9;q+=2;}p=q;while(sep(*p))p++;if(*p)*o++=L'/';}
    if(o==out||o[-1]==L'/')goto fail;*o=0;return out;
fail:free(out);return NULL;
}

wchar_t *stp_export_flat_path(const wchar_t *source,int kind,size_t index){
    wchar_t *full=stp_export_path(source);if(!full)return NULL;
    const wchar_t *base=wcsrchr(full,L'/');base=base?base+1:full;
    const wchar_t *category=kind==2?L"Videos":kind>=3?stp_artifact_export_dir(kind-2):kind==1?L"Images":L"Other";
    wchar_t leaf[161]={0};size_t n=wcslen(base);
    if(n<=150)wcscpy(leaf,base);else{const wchar_t *ext=wcsrchr(base,L'.');if(ext&&wcslen(ext)<=24){size_t keep=150-wcslen(ext);if(base[keep-1]>=0xd800&&base[keep-1]<=0xdbff)--keep;wmemcpy(leaf,base,keep);leaf[keep]=0;wcscat(leaf,ext);}else{wmemcpy(leaf,base,150);leaf[150]=0;}}
    /* Avoid splitting a UTF-16 surrogate pair and trailing dot/space on Windows. */
    n=wcslen(leaf);while(n&&((leaf[n-1]>=0xd800&&leaf[n-1]<=0xdbff)||leaf[n-1]==L'.'||leaf[n-1]==L' '))leaf[--n]=0;
    wchar_t *out=calloc(220,sizeof(*out));if(out&&swprintf(out,220,L"%ls/%07llu_%ls",category,(unsigned long long)index,leaf)<=0){free(out);out=NULL;}free(full);return out;
}
