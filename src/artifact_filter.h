/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STP_ARTIFACT_FILTER_H
#define STP_ARTIFACT_FILTER_H
#include <stddef.h>
#include <string.h>
#include <wchar.h>
/* A name is a candidate, not a verified file format. Values 1..9 map to
   existing document/non-media route, filter index category+3, export kind category+2. */
enum { STP_ART_NONE, STP_ART_DOCUMENT, STP_ART_P2P, STP_ART_BROWSER,
       STP_ART_EMAIL, STP_ART_DATABASE, STP_ART_SYSTEM, STP_ART_CONTAINER,
       STP_ART_CONFIG, STP_ART_DOWNLOAD, STP_ART_COUNT };
static inline unsigned char stp_art_lower(unsigned char c){return c>='A'&&c<='Z'?(unsigned char)(c+32):c;}
static inline int stp_art_equal(const char *a,const char *b){
    while(*a&&*b&&stp_art_lower((unsigned char)*a)==stp_art_lower((unsigned char)*b)){++a;++b;}
    return !*a&&!*b;
}
static inline int stp_art_prefix(const char *a,const char *b){while(*b){if(!*a||stp_art_lower((unsigned char)*a++)!=stp_art_lower((unsigned char)*b++))return 0;}return 1;}
static inline int stp_art_suffix(const char *a,const char *b){size_t n=strlen(a),m=strlen(b);return n>=m&&stp_art_equal(a+n-m,b);}
static inline int stp_art_in(const char *s,const char *const *list){for(;*list;++list)if(stp_art_equal(s,*list))return 1;return 0;}
static inline int stp_artifact_category(const char *name){
    if(!name||!*name)return STP_ART_NONE;
    const char *base=name;for(const char *p=name;*p;++p)if(*p=='/'||*p=='\\')base=p+1;
    if(!*base)return STP_ART_NONE;
    const char *e=strrchr(base,'.');e=e&&e[1]?e+1:"";
    static const char *const docs[]={"doc","docx","xls","xlsx","ppt","pptx","odt","ods","odp","rtf","txt","csv","epub",NULL};
    static const char *const p2p[]={"torrent","fastresume","!ut","!qb",NULL};
    static const char *const p2p_names[]={"resume.dat","dht.dat",NULL};
    static const char *const browser[]={"History","Bookmarks","Bookmarks.bak","Cookies","Web Data","Login Data","Favicons","Top Sites","Visited Links","places.sqlite","cookies.sqlite","formhistory.sqlite","downloads.sqlite","sessionstore.jsonlz4","permissions.sqlite",NULL};
    static const char *const email[]={"eml","msg","mbox","pst","ost",NULL};
    static const char *const db[]={"sqlite","sqlite3","db","db3","wal","shm",NULL};
    static const char *const system[]={"lnk","pf","evtx","evt","reg","hve","automaticDestinations-ms","customDestinations-ms",NULL};
    static const char *const system_names[]={"NTUSER.DAT","UsrClass.dat","SAM","SYSTEM","SOFTWARE","SECURITY","DEFAULT","$MFT","$LogFile","$UsnJrnl",NULL};
    static const char *const containers[]={"kdbx","vhd","vhdx","vmdk","iso","img","e01","ex01","aff","vdi",NULL};
    static const char *const config[]={"log","json","xml","ini","cfg","conf","ps1","bat","cmd","vbs","py",NULL};
    static const char *const downloads[]={"part","crdownload","download",NULL};
    if(stp_art_in(e,p2p)||stp_art_in(base,p2p_names))return STP_ART_P2P;
    if(stp_art_in(base,browser))return STP_ART_BROWSER;
    /* Preserve journal sidecars as separate files, including extensionless browser DBs. */
    if(stp_art_suffix(base,"-wal")||stp_art_suffix(base,"-shm"))return STP_ART_DATABASE;
    if(stp_art_in(e,email))return STP_ART_EMAIL;
    if(stp_art_in(e,system)||stp_art_in(base,system_names)||((stp_art_prefix(base,"thumbcache_")||stp_art_prefix(base,"iconcache_"))&&stp_art_equal(e,"db")))return STP_ART_SYSTEM;
    if(stp_art_in(e,db))return STP_ART_DATABASE;
    if(stp_art_in(e,containers))return STP_ART_CONTAINER;
    if(stp_art_in(e,config)||stp_art_equal(base,"settings.dat"))return STP_ART_CONFIG;
    if(stp_art_in(e,downloads))return STP_ART_DOWNLOAD;
    if(stp_art_in(e,docs))return STP_ART_DOCUMENT;
    return STP_ART_NONE;
}
/* Only ASCII names/suffixes are matched; other code points in a basename
   cannot become a false ASCII match. Do not inspect parent directory names. */
static inline int stp_artifact_category_w(const wchar_t *name){
    if(!name)return 0;const wchar_t *base=name;
    for(const wchar_t *p=name;*p;++p)if(*p==L'/'||*p==L'\\')base=p+1;
    char buf[1024];size_t n=wcslen(base);if(n>=sizeof(buf))return 0;
    for(size_t i=0;i<n;++i)buf[i]=base[i]>0&&base[i]<128?(char)base[i]:'?';buf[n]=0;
    return stp_artifact_category(buf);
}
static inline const wchar_t *stp_artifact_label(int category){
    static const wchar_t *const labels[]={L"Other",L"Documents",L"Torrents / P2P",L"Browser Artifacts",L"Email / Messaging",L"Databases",L"System Artifacts",L"Disk / Encrypted Containers",L"Logs / Config / Scripts",L"Partial Downloads"};
    return category>0&&category<STP_ART_COUNT?labels[category]:labels[0];
}
static inline const wchar_t *stp_artifact_export_dir(int category){
    static const wchar_t *const dirs[]={L"Other",L"Documents",L"Torrents_P2P",L"Browser_Artifacts",L"Email_Messaging",L"Databases",L"System_Artifacts",L"Disk_Encrypted_Containers",L"Logs_Config_Scripts",L"Partial_Downloads"};
    return category>0&&category<STP_ART_COUNT?dirs[category]:dirs[0];
}
static inline const char *stp_artifact_csv_type(int category){
    static const char *const types[]={"other","document","torrent_p2p","browser_artifact","email","database","system_artifact","container","log_config_script","partial_download"};
    return category>0&&category<STP_ART_COUNT?types[category]:types[0];
}
#endif
