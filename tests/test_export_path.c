#include "export_path.h"
#include <assert.h>
#include <stdlib.h>
#include <wchar.h>
static void eq(const wchar_t *in,const wchar_t *want){wchar_t *p=stp_export_path(in);assert(p&&wcscmp(p,want)==0);free(p);}
static void invalid(const wchar_t *in){wchar_t *p=stp_export_path(in);assert(!p);free(p);}
int main(void){
    eq(L"C:\\Users\\Ana\\foto.jpg",L"Media/C/Users/Ana/foto.jpg");
    eq(L"disk.raw!/[FS@512/deleted_candidate/inode=7]/a/b.mp4",L"Media/Partitions/FS@512/deleted_candidate/a/b.mp4");
    eq(L"D:\\a.zip!/dir/../CON.jpg",L"Media/D/a.zip.contents/dir/%002E%002E/%0043ON.jpg");
    eq(L"C:\\a\\name%2e.png",L"Media/C/a/name%00252e.png");
    eq(L"disk.raw!/[raw_signature/offset=157007872/length=1234].jpg",L"Media/Recovered_by_signature/Images/offset_157007872_length_1234.jpg");
    eq(L"disk.raw!/[unallocated_carve/offset=158859264/length=1234].PNG",L"Media/Recovered_by_signature/Images/offset_158859264_length_1234.png");
    eq(L"disk.raw!/[raw_signature/offset=4294967296/length=8589934592].mp4",L"Media/Recovered_by_signature/Videos/offset_4294967296_length_8589934592.mp4");
    eq(L"disk.raw!/[raw_signature/offset=0/length=4096].pdf",L"Media/Recovered_by_signature/Documents/offset_0_length_4096.pdf");
    eq(L"disk.raw!/[raw_signature/offset=0/length=4097].pdf",L"Media/Recovered_by_signature/Documents/offset_0_length_4097.pdf");
    eq(L"disk.raw!/[unallocated_carve/offset=42/length=17].zip",L"Media/Recovered_by_signature/Archives/offset_42_length_17.zip");
    eq(L"disk.raw!/[raw_signature/offset=1/length=2].xyz",L"Media/Recovered_by_signature/Other/offset_1_length_2.xyz");
    eq(L"disk.raw!/[raw_signature/offset=42/length=17].zip!/sub/a.jpg",L"Media/Recovered_by_signature/Archives/offset_42_length_17.zip.contents/sub/a.jpg");
    eq(L"disk.raw!/[raw_signature/offset=42/length=17].zip!/../CON.jpg",L"Media/Recovered_by_signature/Archives/offset_42_length_17.zip.contents/%002E%002E/%0043ON.jpg");
    invalid(L"disk.raw!/[raw_signature/offset=1/length=2].jpg!/bad");
    invalid(L"disk.raw!/[raw_signature/offset=1/length=0].jpg");
    invalid(L"disk.raw!/[raw_signature/offset=18446744073709551616/length=1].jpg");
    invalid(L"disk.raw!/[raw_signature/offset=18446744073709551615/length=1].jpg");
    invalid(L"disk.raw!/[raw_signature/offset=1/length=2].jpg/../bad");
    invalid(L"disk.raw!/[raw_signature/offset=-1/length=2].jpg");
    wchar_t *a=stp_export_flat_path(L"C:\\a\\foto.jpg",1,1),*b=stp_export_flat_path(L"C:\\b\\foto.jpg",1,2);
    assert(a&&b&&!wcscmp(a,L"Images/0000001_foto.jpg")&&!wcscmp(b,L"Images/0000002_foto.jpg"));free(a);free(b);
    a=stp_export_flat_path(L"disk.raw!/[raw_signature/offset=42/length=17].mp4",2,3);assert(a&&!wcscmp(a,L"Videos/0000003_offset_42_length_17.mp4"));free(a);
    a=stp_export_flat_path(L"disk.raw!/[FS@0/deleted_candidate/inode=42]/report.DOCX",3,4);assert(a&&!wcscmp(a,L"Documents/0000004_report.DOCX"));free(a);
    a=stp_export_flat_path(L"C:\\data\\mail.eml",3,5);assert(a&&!wcscmp(a,L"Documents/0000005_mail.eml"));free(a);
    a=stp_export_flat_path(L"D:/sample.torrent",4,6);assert(a&&!wcscmp(a,L"Torrents_P2P/0000006_sample.torrent"));free(a);
    a=stp_export_flat_path(L"disk.raw!/[FS@0/deleted_candidate/inode=43]/History",5,7);assert(a&&!wcscmp(a,L"Browser_Artifacts/0000007_History"));free(a);
    a=stp_export_flat_path(L"D:/mail.eml",6,8);assert(a&&!wcscmp(a,L"Email_Messaging/0000008_mail.eml"));free(a);
    a=stp_export_flat_path(L"D:/History-wal",7,9);assert(a&&!wcscmp(a,L"Databases/0000009_History-wal"));free(a);
    a=stp_export_flat_path(L"D:/thumbcache_96.db",8,10);assert(a&&!wcscmp(a,L"System_Artifacts/0000010_thumbcache_96.db"));free(a);
    a=stp_export_flat_path(L"D:/disk.vhdx",9,11);assert(a&&!wcscmp(a,L"Disk_Encrypted_Containers/0000011_disk.vhdx"));free(a);
    a=stp_export_flat_path(L"D:/settings.dat",10,12);assert(a&&!wcscmp(a,L"Logs_Config_Scripts/0000012_settings.dat"));free(a);
    a=stp_export_flat_path(L"D:/sample.part",11,13);assert(a&&!wcscmp(a,L"Partial_Downloads/0000013_sample.part"));free(a);
    return 0;
}
