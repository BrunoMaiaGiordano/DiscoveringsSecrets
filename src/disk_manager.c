/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "disk_manager.h"
#include "disk_reader.h"
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void field(const BYTE *buf,DWORD n,DWORD off,wchar_t *out,int cap){
    out[0]=0;if(!off||off>=n||!memchr(buf+off,0,n-off))return;
    MultiByteToWideChar(CP_ACP,0,(const char*)buf+off,-1,out,cap);out[cap-1]=0;
    for(wchar_t *p=out;*p;p++)if(*p<32||*p==127)*p=L' ';
}
int stp_disk_serial(HANDLE h,wchar_t out[128]){
    BYTE *b=calloc(1,65536);DWORD got=0;STORAGE_PROPERTY_QUERY q={0};q.PropertyId=StorageDeviceProperty;q.QueryType=PropertyStandardQuery;out[0]=0;if(!b)return 0;
    if(DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof(q),b,65536,&got,NULL)&&got>=sizeof(STORAGE_DEVICE_DESCRIPTOR)){STORAGE_DEVICE_DESCRIPTOR *d=(void*)b;field(b,got,d->SerialNumberOffset,out,128);}
    free(b);return out[0]!=0;
}
int stp_disk_details(HANDLE h,wchar_t *out,size_t cap,int *raw){
    wchar_t model[128]=L"",serial[128]=L"";DWORD got=0;*raw=0;
    BYTE *buf=calloc(1,65536);if(!buf)return 0;
    STORAGE_PROPERTY_QUERY q={0};q.PropertyId=StorageDeviceProperty;q.QueryType=PropertyStandardQuery;
    if(DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof(q),buf,65536,&got,NULL)&&got>=sizeof(STORAGE_DEVICE_DESCRIPTOR)){
        STORAGE_DEVICE_DESCRIPTOR *d=(void*)buf;field(buf,got,d->ProductIdOffset,model,128);field(buf,got,d->SerialNumberOffset,serial,128);
    }
    const wchar_t *style=L"Layout unknown";
    if(DeviceIoControl(h,IOCTL_DISK_GET_DRIVE_LAYOUT_EX,NULL,0,buf,65536,&got,NULL)&&got>=FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX,PartitionEntry)){
        DRIVE_LAYOUT_INFORMATION_EX *d=(void*)buf;style=d->PartitionStyle==PARTITION_STYLE_GPT?L"GPT":d->PartitionStyle==PARTITION_STYLE_MBR?L"MBR":L"RAW / uninitialized";*raw=d->PartitionStyle==PARTITION_STYLE_RAW&&d->PartitionCount==0;
    }
    int ok=swprintf_s(out,cap,L"%ls | %ls | Serial: %ls",style,model[0]?model:L"Unknown model",serial[0]?serial:L"Unavailable")>=0;free(buf);return ok;
}
void stp_prepare_raw_disk(HWND owner,DWORD source,uint64_t source_size,const wchar_t *source_serial,DWORD target,uint64_t target_size){
    if(source==target||!source_size||!target_size||!source_serial||!source_serial[0])return;
    HANDLE h;uint64_t size;wchar_t details[400],serial[128],serial_hex[513],source_hex[513];int raw=0;
    if(!stp_open_physical(target,&h))return;int ok=stp_physical_info(h,&size,NULL,NULL)&&size==target_size&&stp_disk_details(h,details,400,&raw)&&stp_disk_serial(h,serial);CloseHandle(h);if(!ok){MessageBoxW(owner,L"Destination identity changed or is unavailable.",L"Disk Manager",MB_OK|MB_ICONWARNING);return;}
    if(!wcscmp(source_serial,serial)){MessageBoxW(owner,L"Source and target serials are identical; operation refused.",L"Disk Manager",MB_OK|MB_ICONWARNING);return;}
    if(!stp_open_physical(source,&h))return;wchar_t current[128];uint64_t ss=0;ok=stp_physical_info(h,&ss,NULL,NULL)&&ss==source_size&&stp_disk_serial(h,current)&&!wcscmp(current,source_serial);CloseHandle(h);if(!ok){MessageBoxW(owner,L"Source identity changed. Reselect the evidence source.",L"Disk Manager",MB_OK|MB_ICONWARNING);return;}
    wchar_t msg[750];swprintf_s(msg,750,L"Prepare destination PhysicalDrive%lu?\n%ls\n%.2f GiB\n\nInitialization, partitioning, formatting or zero overwrite can permanently destroy ALL target data. USB destinations only. The evidence source PhysicalDrive%lu must not be changed. Open the format options window?",(unsigned long)target,details,(double)size/1073741824.0,(unsigned long)source);
    if(MessageBoxW(owner,msg,L"Destructive destination preparation",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
    for(size_t i=0;i<wcslen(serial);i++)swprintf_s(serial_hex+4*i,5,L"%04X",(unsigned)serial[i]);
    for(size_t i=0;i<wcslen(source_serial);i++)swprintf_s(source_hex+4*i,5,L"%04X",(unsigned)source_serial[i]);
    wchar_t *script=calloc(STP_PATH,sizeof(*script)),*cmd=calloc(STP_PATH,sizeof(*cmd));wchar_t sys[MAX_PATH],exe[MAX_PATH];
    if(!script||!cmd||!stp_exe_path(script,L"PrepareDestination.ps1")||GetFileAttributesW(script)==INVALID_FILE_ATTRIBUTES||!GetSystemDirectoryW(sys,MAX_PATH)||swprintf_s(exe,MAX_PATH,L"%ls\\WindowsPowerShell\\v1.0\\powershell.exe",sys)<0||swprintf_s(cmd,STP_PATH,L"\"%ls\" -NoProfile -STA -ExecutionPolicy RemoteSigned -File \"%ls\" -Source %lu -SourceSize %llu -SourceSerialHex %ls -Target %lu -TargetSize %llu -TargetSerialHex %ls",exe,script,(unsigned long)source,(unsigned long long)source_size,source_hex,(unsigned long)target,(unsigned long long)target_size,serial_hex)<0)goto fail;
    STARTUPINFOW si={0};si.cb=sizeof(si);PROCESS_INFORMATION pi={0};if(!CreateProcessW(exe,cmd,NULL,NULL,FALSE,CREATE_NEW_CONSOLE,NULL,NULL,&si,&pi))goto fail;
    /* Keep scan controls inaccessible until the separate preparation console exits. */
    CloseHandle(pi.hThread);WaitForSingleObject(pi.hProcess,INFINITE);DWORD rc=1;GetExitCodeProcess(pi.hProcess,&rc);CloseHandle(pi.hProcess);
    if(rc==2){free(script);free(cmd);return;}
    MessageBoxW(owner,rc==0?L"Preparation completed. Select the new drive letter with Browse.":L"Preparation did not complete. Check the console error and disk state before retrying.",L"Disk Manager",MB_OK|(rc==0?MB_ICONINFORMATION:MB_ICONWARNING));free(script);free(cmd);return;
fail:free(script);free(cmd);MessageBoxW(owner,L"Could not start the Windows Storage preparation console. Check PrepareDestination.ps1 beside the EXE and Windows PowerShell availability.",L"Disk Manager",MB_OK|MB_ICONWARNING);
}
