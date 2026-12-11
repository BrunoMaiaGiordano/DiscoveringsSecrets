/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Windows SDK WPD adapter. The rest of the application remains C17. */
#define NOMINMAX
#include "mobile.h"
#include <PortableDeviceApi.h>
#include <PortableDevice.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <unordered_set>
#include <memory>
#include <algorithm>
#include <cwchar>
using Microsoft::WRL::ComPtr;
namespace {
constexpr size_t max_bytes=64u*1024u*1024u;
constexpr size_t max_depth=128;
constexpr size_t max_objects=10000000;
struct FreeCom { void operator()(wchar_t *p) const { CoTaskMemFree(p); } };
using CoString=std::unique_ptr<wchar_t,FreeCom>;
struct DevIds { std::vector<LPWSTR> v; ~DevIds(){for(auto p:v)CoTaskMemFree(p);} };
std::wstring prop_string(IPortableDeviceValues *v,const PROPERTYKEY &key){
    LPWSTR p=nullptr; HRESULT hr=v->GetStringValue(key,&p); CoString owned(p);
    return SUCCEEDED(hr)&&p?std::wstring(p):std::wstring();
}
struct Device {
    ComPtr<IPortableDevice> dev; ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> props; ComPtr<IPortableDeviceResources> resources;
    ComPtr<IPortableDeviceKeyCollection> keys;
    bool opened=false;
    ~Device(){resources.Reset();props.Reset();content.Reset();keys.Reset();if(opened)dev->Close();}
    bool open(const wchar_t *id){
        ComPtr<IPortableDeviceValues> client;
        if(FAILED(CoCreateInstance(CLSID_PortableDeviceValues,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(client.GetAddressOf()))))return false;
        if(FAILED(client->SetStringValue(WPD_CLIENT_NAME,L"SlamThatPorn"))||
           FAILED(client->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS,GENERIC_READ)))return false;
        if(FAILED(CoCreateInstance(CLSID_PortableDeviceFTM,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(dev.GetAddressOf())))||FAILED(dev->Open(id,client.Get())))return false;
        opened=true;
        if(FAILED(dev->Content(content.GetAddressOf()))||FAILED(content->Properties(props.GetAddressOf()))||FAILED(content->Transfer(resources.GetAddressOf())))return false;
        if(FAILED(CoCreateInstance(CLSID_PortableDeviceKeyCollection,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(keys.GetAddressOf()))))return false;
        for(auto key:{WPD_OBJECT_NAME,WPD_OBJECT_ORIGINAL_FILE_NAME,WPD_OBJECT_CONTENT_TYPE,WPD_OBJECT_SIZE,WPD_FUNCTIONAL_OBJECT_CATEGORY,WPD_OBJECT_PERSISTENT_UNIQUE_ID})if(FAILED(keys->Add(key)))return false;
        return true;
    }
    bool values(const wchar_t *id,ComPtr<IPortableDeviceValues> &v){return SUCCEEDED(props->GetValues(id,keys.Get(),v.GetAddressOf()))&&v;}
};
struct Obj { std::wstring id,name,persistent; bool container=false; bool storage=false; bool functional=false; bool size_known=false; ULONGLONG size=0; };
bool describe(Device &d,const wchar_t *id,Obj &o){
    ComPtr<IPortableDeviceValues> v;if(!d.values(id,v))return false;
    GUID type{},category{};if(FAILED(v->GetGuidValue(WPD_OBJECT_CONTENT_TYPE,&type)))return false;
    o.id=id;o.name=prop_string(v.Get(),WPD_OBJECT_ORIGINAL_FILE_NAME);if(o.name.empty())o.name=prop_string(v.Get(),WPD_OBJECT_NAME);if(o.name.empty())o.name=L"[unnamed]";
    o.persistent=prop_string(v.Get(),WPD_OBJECT_PERSISTENT_UNIQUE_ID);
    o.functional=IsEqualGUID(type,WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT);
    o.storage=o.functional&&SUCCEEDED(v->GetGuidValue(WPD_FUNCTIONAL_OBJECT_CATEGORY,&category))&&IsEqualGUID(category,WPD_FUNCTIONAL_CATEGORY_STORAGE);
    o.container=o.storage||IsEqualGUID(type,WPD_CONTENT_TYPE_FOLDER);
    o.size_known=SUCCEEDED(v->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE,&o.size));return true;
}
std::wstring safe_name(std::wstring s){for(auto &c:s)if(c<L' '||c==L'/'||c==L'\\'||c==L'&')c=L'_';return s;}
bool children(Device &d,const wchar_t *parent,std::vector<Obj> &out,size_t limit,bool containers_only){
    ComPtr<IEnumPortableDeviceObjectIDs> e;if(FAILED(d.content->EnumObjects(0,parent,nullptr,e.GetAddressOf())))return false;
    for(;;){LPWSTR id=nullptr;ULONG got=0;HRESULT hr=e->Next(1,&id,&got);CoString owned(id);if(FAILED(hr))return false;if(!got)return true;if(!id)return false;
        Obj o;if(!describe(d,id,o))return false;if(!containers_only||o.container){if(out.size()>=limit)return false;out.push_back(std::move(o));}
    }
}
UINT menu_select(HWND owner,HWND anchor,const std::vector<std::wstring> &labels){
    HMENU m=CreatePopupMenu();if(!m)return 0;
    for(size_t i=0;i<labels.size();++i)if(!AppendMenuW(m,MF_STRING,static_cast<UINT_PTR>(i+1),labels[i].c_str())){DestroyMenu(m);return 0;}
    RECT r{};GetWindowRect(anchor,&r);UINT n=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_LEFTALIGN,r.left,r.bottom,0,owner,nullptr);DestroyMenu(m);return n;
}
struct Walker {
    Device &d; const StpMobileCallbacks &cb; std::unordered_set<std::wstring> seen;
    bool good=true; size_t objects=0; bool counting=false; uint64_t planned=0,completed=0;
    bool stop()const{return cb.stop(cb.ctx)!=0;}
    void error(const std::wstring &p,const char *why){good=false;cb.error(cb.ctx,p.c_str(),why);}
    void read(const Obj &o,const std::wstring &p){
        if(stop())return;
        if(o.size_known&&o.size==0){cb.skip(cb.ctx);return;}
        ComPtr<IStream> stream;DWORD optimal=0;
        if(FAILED(d.resources->GetStream(o.id.c_str(),WPD_RESOURCE_DEFAULT,STGM_READ,&optimal,stream.GetAddressOf()))||!stream){error(p,"mobile_stream_open_error");return;}
        BYTE head[512];size_t n=0;
        while(n<sizeof(head)&&!stop()){ULONG got=0;HRESULT hr=stream->Read(head+n,static_cast<ULONG>(sizeof(head)-n),&got);if(FAILED(hr)||got>sizeof(head)-n){error(p,"mobile_read_error");return;}n+=got;if(!got)break;}
        if(stop())return;if(!cb.accept(cb.ctx,head,n)){cb.skip(cb.ctx);return;}
        if(o.size_known&&(o.size>max_bytes||o.size<n)){error(p,"mobile_size_limit_or_mismatch");return;}
        std::vector<BYTE> data(head,head+n);std::vector<BYTE> block(std::clamp<DWORD>(optimal,4096,1048576));
        while(!stop()){
            ULONG want=static_cast<ULONG>(std::min(block.size(),max_bytes-data.size()+1));ULONG got=0;
            HRESULT hr=stream->Read(block.data(),want,&got);
            if(FAILED(hr)||got>want){error(p,"mobile_read_error");return;}
            if(!got)break;
            if(got>max_bytes-data.size()){error(p,"mobile_size_limit");return;}
            data.insert(data.end(),block.data(),block.data()+got);
        }
        if(stop())return;
        if(o.size_known&&o.size!=data.size()){error(p,"mobile_size_changed");return;}
        cb.file(cb.ctx,p.c_str(),data.data(),data.size());
    }
    void walk(const std::wstring &parent,const std::wstring &p,size_t depth){
        if(stop())return;
        if(depth>max_depth){error(p,"mobile_depth_limit");return;}
        ComPtr<IEnumPortableDeviceObjectIDs> e;if(FAILED(d.content->EnumObjects(0,parent.c_str(),nullptr,e.GetAddressOf()))){error(p,"mobile_enum_error");return;}
        while(!stop()){
            LPWSTR id=nullptr;ULONG got=0;HRESULT hr=e->Next(1,&id,&got);CoString owned(id);
            if(FAILED(hr)|| (got&&!id)){error(p,"mobile_enum_error");return;}if(!got)return;
            if(++objects>max_objects){error(p,"mobile_object_limit");return;}
            if(!seen.insert(id).second){error(p,"mobile_duplicate_object");continue;}
            Obj o;if(!describe(d,id,o)){error(p,"mobile_properties_error");continue;}
            auto child=p+L"/"+safe_name(o.name)+L" [id="+safe_name(o.id)+L"]";
            if(child.size()>=32768){error(p,"mobile_path_limit");continue;}
            if(o.container)walk(o.id,child,depth+1);else if(!o.functional){
                if(counting)++planned;
                else {read(o,child);if(!stop()){++completed;if(cb.progress)cb.progress(cb.ctx,completed,planned);}}
            }
        }
    }
};
}
extern "C" int stp_mobile_choose(HWND owner,HWND anchor,StpMobileSource *source){
    try {
        ComPtr<IPortableDeviceManager> mgr;if(FAILED(CoCreateInstance(CLSID_PortableDeviceManager,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(mgr.GetAddressOf()))))throw 1;
        DWORD n=0;if(FAILED(mgr->GetDevices(nullptr,&n))||!n||n>256)throw 1;
        DevIds ids;ids.v.resize(n,nullptr);DWORD filled=n;if(FAILED(mgr->GetDevices(ids.v.data(),&filled))||!filled||filled>n)throw 1;
        std::vector<std::wstring> names;
        for(DWORD i=0;i<filled;++i){DWORD len=0;std::wstring label=L"Portable device "+std::to_wstring(i+1);if(ids.v[i]&&SUCCEEDED(mgr->GetDeviceFriendlyName(ids.v[i],nullptr,&len))&&len>0&&len<4096){std::vector<wchar_t> tmp(len+1,0);if(SUCCEEDED(mgr->GetDeviceFriendlyName(ids.v[i],tmp.data(),&len)))label=tmp.data();}names.push_back(safe_name(label));}
        UINT choice=menu_select(owner,anchor,names);if(!choice||choice>filled)return 0;
        const wchar_t *dev_id=ids.v[choice-1];if(!dev_id)return 0;
        if(MessageBoxW(owner,L"Open this unlocked device in read-only mode? The device owner must authorize USB data access. Select only storage or folders you have lawful authority to examine.",L"Mobile access",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return 0;
        Device d;if(!d.open(dev_id))throw 1;
        std::vector<Obj> items;if(!children(d,WPD_DEVICE_OBJECT_ID,items,2048,true)||items.empty())throw 1;
        std::vector<std::wstring> labels;for(auto &o:items)labels.push_back(safe_name(o.name));UINT k=menu_select(owner,anchor,labels);if(!k||k>items.size())return 0;
        Obj current=items[k-1];std::wstring path=names[choice-1]+L" / "+safe_name(current.name);
        for(size_t depth=0;depth<max_depth;++depth){
            std::vector<Obj> sub;if(!children(d,current.id.c_str(),sub,2048,true))throw 1;
            labels.clear();labels.push_back(L"Scan this folder/storage");for(auto &o:sub)labels.push_back(L"Open: "+safe_name(o.name));
            k=menu_select(owner,anchor,labels);if(!k||k>labels.size())return 0;if(k==1)break;
            current=sub[k-2];path+=L" / "+safe_name(current.name);if(depth+1==max_depth)throw 1;
        }
        // Object IDs may change when a device reconnects. Require a persistent ID
        // so the worker can reject a different object rather than scan it.
        if(current.persistent.empty()||wcslen(dev_id)>=STP_MOBILE_ID||current.id.size()>=STP_MOBILE_ID||current.persistent.size()>=STP_MOBILE_ID||path.size()>=STP_MOBILE_NAME){MessageBoxW(owner,L"Device did not expose a stable folder identifier, or identifier too long. No scan started.",L"Mobile selection",MB_OK|MB_ICONWARNING);return 0;}
        StpMobileSource s{};wcscpy_s(s.device,dev_id);wcscpy_s(s.object,current.id.c_str());wcscpy_s(s.persistent,current.persistent.c_str());wcscpy_s(s.label,path.c_str());*source=s;return 1;
    } catch(...) {MessageBoxW(owner,L"Cannot enumerate accessible MTP/PTP storage. Unlock the device, authorize USB file/photo transfer, and verify it appears in Explorer. A compatible Windows driver is required.",L"Mobile devices",MB_OK|MB_ICONWARNING);return 0;}
}
extern "C" int stp_mobile_scan(const StpMobileSource *source,const StpMobileCallbacks *cb){
    if(!source||!source->device[0]||!source->object[0]||!source->persistent[0]||!cb||!cb->stop||!cb->accept||!cb->file||!cb->error||!cb->skip)return 0;
    std::wstring root=L"WPD/";root+=source->label;
    try {
        Device d;if(!d.open(source->device)){cb->error(cb->ctx,root.c_str(),"mobile_open_error");return 0;}
        Obj o;if(!describe(d,source->object,o)||!o.container||o.persistent!=source->persistent){cb->error(cb->ctx,root.c_str(),"mobile_selection_changed");return 0;}
        Walker w{d,*cb};w.counting=true;
        if(cb->phase)cb->phase(cb->ctx,1);
        w.seen.insert(o.id);w.walk(o.id,root,0);
        if(w.stop())return 0;
        w.counting=false;w.objects=0;w.seen.clear();w.seen.insert(o.id);
        if(cb->phase)cb->phase(cb->ctx,2);
        if(cb->progress)cb->progress(cb->ctx,0,w.planned);
        w.walk(o.id,root,0);
        if(!w.stop()&&w.completed!=w.planned)w.error(root,"mobile_inventory_changed");
        return w.good&&!w.stop();
    } catch(...) {cb->error(cb->ctx,source->label,"mobile_memory_or_adapter_error");return 0;}
}
