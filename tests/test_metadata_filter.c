/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "metadata_filter.h"
#include <assert.h>
int main(void){
 assert(stp_metadata_probe_name("hidden.exe",0,0,0));
 assert(!stp_metadata_probe_name("hidden.exe",0,1,0));
 assert(stp_metadata_probe_name("hidden.exe",1,1,0));
 assert(stp_metadata_probe_name("PHOTO.JPEG",0,1,0));
 assert(stp_metadata_probe_name("movie.MKV",0,1,0));
 assert(stp_metadata_probe_name("sample.HEIC",0,1,0));
 assert(stp_metadata_probe_name("file",0,1,0));
 assert(stp_metadata_probe_name("cache.dat",0,1,0));
 assert(stp_metadata_probe_name(".hidden",0,1,0));
 assert(stp_metadata_probe_name(NULL,0,1,0));
 assert(!stp_metadata_probe_name("container.zip",0,1,0));
 assert(stp_metadata_probe_name("container.ZIP",0,1,1));
 assert(stp_metadata_preview_first("JPEG",1024));
 assert(stp_metadata_preview_first("png",16777216));
 assert(!stp_metadata_preview_first("png",16777217));
 assert(!stp_metadata_preview_first("jpg",0));
 assert(!stp_metadata_preview_first("mp4",1024));
 assert(!stp_metadata_preview_first("pdf",1024));
 assert(!stp_metadata_preview_first("exe",1024));
 assert(!stp_metadata_preview_first(NULL,1024));
 const char *docs[]={"DOC","docx","XLS","xlsx","PPT","pptx","ODT","ods","odp","rtf","txt","csv","epub","msg","eml","sqlite","DB"};
 for(size_t i=0;i<sizeof(docs)/sizeof(*docs);i++){
    char name[32]="file.";strcat(name,docs[i]);
    assert(stp_document_extension(docs[i]));assert(stp_media_name(name));
    assert(stp_named_candidate(name));assert(stp_metadata_probe_name(name,0,1,0));
    assert(stp_metadata_probe_name(name,1,1,0));assert(!stp_metadata_preview_first(docs[i],4096));
 }
 assert(!stp_document_extension("pdf"));assert(!stp_document_extension("zip"));
 assert(!stp_document_extension("docx.exe"));assert(!stp_document_extension(NULL));
 assert(!stp_preview_request_allowed(3,1,1,0));
 assert(stp_metadata_probe_name("hidden.exe",0,0,0));
 const struct {const char *name;int category;} artifacts[]={
    {"movie.TORRENT",STP_ART_P2P},{"resume.dat",STP_ART_P2P},{"x.fastresume",STP_ART_P2P},
    {"x.!ut",STP_ART_P2P},{"History",STP_ART_BROWSER},{"places.sqlite",STP_ART_BROWSER},
    {"History-wal",STP_ART_DATABASE},{"example.db-shm",STP_ART_DATABASE},
    {"example.sqlite3",STP_ART_DATABASE},{"mail.PST",STP_ART_EMAIL},{"x.eml",STP_ART_EMAIL},
    {"NTUSER.DAT",STP_ART_SYSTEM},{"$MFT",STP_ART_SYSTEM},{"x.automaticDestinations-ms",STP_ART_SYSTEM},
    {"thumbcache_96.db",STP_ART_SYSTEM},{"app.evtx",STP_ART_SYSTEM},{"x.PF",STP_ART_SYSTEM},
    {"disk.VHDX",STP_ART_CONTAINER},{"x.kdbx",STP_ART_CONTAINER},{"x.img",STP_ART_CONTAINER},
    {"settings.dat",STP_ART_CONFIG},{"x.json",STP_ART_CONFIG},{"x.log",STP_ART_CONFIG},
    {"x.crdownload",STP_ART_DOWNLOAD},{"x.part",STP_ART_DOWNLOAD},{"file.docx",STP_ART_DOCUMENT}
 };
 for(size_t i=0;i<sizeof(artifacts)/sizeof(*artifacts);++i){
    const char *name=artifacts[i].name;
    assert(stp_artifact_category(name)==artifacts[i].category);
    assert(stp_media_name(name)&&stp_named_candidate(name)&&stp_metadata_probe_name(name,0,1,0));
    wchar_t wide[128];size_t j=0;while(name[j]){wide[j]=(unsigned char)name[j];++j;}wide[j]=0;
    assert(stp_artifact_category_w(wide)==artifacts[i].category);
 }
 assert(stp_artifact_category_w(L"disk.raw!/[FS@0/deleted_candidate/inode=7]/[MFT]/History")==STP_ART_BROWSER);
 assert(stp_artifact_category_w(L"C:\\folder.with.dot\\History")==STP_ART_BROWSER);
 assert(stp_artifact_category_w(L"C:\\History\\photo.jpg")==STP_ART_NONE);
 assert(stp_artifact_category_w(L"\u00e1.torrent")==STP_ART_P2P);
 assert(!stp_artifact_category("file.torrent.exe")&&!stp_artifact_category("history.jpg"));
 assert(!stp_artifact_category(NULL)&&!stp_artifact_category(""));
 return 0;
}
