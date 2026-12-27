#include "services/tray_registry.h"
#include "services/tray_apps.h"

#include <propkey.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace dx {
using Microsoft::WRL::ComPtr;
namespace {
constexpr size_t maxEntries=256, maxSnapshot=64*1024;
constexpr int maxImage=128;

std::wstring stringValue(HKEY key,const wchar_t* name) {
    DWORD bytes{};
    if(RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ,nullptr,nullptr,&bytes)!=ERROR_SUCCESS||bytes<sizeof(wchar_t)||
        bytes>32768)return {};
    std::wstring value(bytes/sizeof(wchar_t),L'\0');
    if(RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ,nullptr,value.data(),&bytes)!=ERROR_SUCCESS)return {};
    value.resize(wcsnlen(value.c_str(),value.size()));
    return value;
}

std::wstring knownFolder(const std::wstring& guid) {
    GUID id{};
    PWSTR path{};
    if(FAILED(CLSIDFromString(guid.c_str(),&id))||FAILED(SHGetKnownFolderPath(id,KF_FLAG_DEFAULT,nullptr,&path)))return {};
    std::wstring result(path);
    CoTaskMemFree(path);
    return result;
}

std::wstring resolvePath(const std::wstring& recorded) {
    std::wstring folder,rest;
    if(!splitKnownFolder(recorded,folder,rest))return recorded;
    const auto base=knownFolder(folder);
    return base.empty()?std::wstring{}:base+L"\\"+rest;
}

// The name Explorer would show without a tooltip: the file description, else the file name.
std::wstring fileName(const std::wstring& path) {
    ComPtr<IShellItem2> item;
    PWSTR description{};
    if(SUCCEEDED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&item)))&&
        SUCCEEDED(item->GetString(PKEY_FileDescription,&description))&&description){
        auto result=firstLine(description);
        CoTaskMemFree(description);
        if(!result.empty())return result;
    }
    const auto start=path.find_last_of(L"\\/");
    auto file=path.substr(start==std::wstring::npos?0:start+1);
    if(const auto dot=file.find_last_of(L'.');dot!=std::wstring::npos&&dot>0)file.resize(dot);
    return file;
}
}

std::vector<RegisteredTrayIcon> readRegisteredTrayIcons() {
    std::vector<RegisteredTrayIcon> result;
    HKEY root{};
    if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Control Panel\\NotifyIconSettings",0,KEY_READ,&root)!=ERROR_SUCCESS)return result;
    for(DWORD index=0;result.size()<maxEntries;++index){
        wchar_t name[256]{}; // A registry key name has at most 255 characters.
        DWORD length=static_cast<DWORD>(std::size(name));
        const auto status=RegEnumKeyExW(root,index,name,&length,nullptr,nullptr,nullptr,nullptr);
        if(status!=ERROR_SUCCESS)break; // Includes end of enumeration and errors that retries cannot resolve.
        HKEY key{};
        if(RegOpenKeyExW(root,name,0,KEY_READ,&key)!=ERROR_SUCCESS)continue;
        RegisteredTrayIcon entry;
        entry.path=resolvePath(stringValue(key,L"ExecutablePath"));
        DWORD promoted{},bytes=sizeof(promoted);
        entry.promoted=RegGetValueW(key,nullptr,L"IsPromoted",RRF_RT_REG_DWORD,nullptr,&promoted,&bytes)==ERROR_SUCCESS&&promoted;
        entry.name=firstLine(stringValue(key,L"InitialTooltip"));
        bytes=0;
        if(RegGetValueW(key,nullptr,L"IconSnapshot",RRF_RT_REG_BINARY,nullptr,nullptr,&bytes)==ERROR_SUCCESS&&
            bytes&&bytes<=maxSnapshot){
            entry.snapshot.resize(bytes);
            if(RegGetValueW(key,nullptr,L"IconSnapshot",RRF_RT_REG_BINARY,nullptr,entry.snapshot.data(),&bytes)!=ERROR_SUCCESS)
                entry.snapshot.clear();
            else entry.snapshot.resize(bytes);
        }
        RegCloseKey(key);
        if(!entry.path.empty())result.push_back(std::move(entry));
    }
    RegCloseKey(root);
    return result;
}

std::vector<std::wstring> runningExecutables() {
    std::vector<std::wstring> result;
    const auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return result;
    DWORD session{};
    ProcessIdToSessionId(GetCurrentProcessId(),&session);
    PROCESSENTRY32W entry{sizeof(entry)};
    for(bool more=Process32FirstW(snapshot,&entry);more;more=Process32NextW(snapshot,&entry)){
        DWORD owner{};
        // Notification icons belong to this desktop, so only processes of this session can own them.
        if(!ProcessIdToSessionId(entry.th32ProcessID,&owner)||owner!=session)continue;
        const auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);
        if(!process)continue;
        wchar_t path[MAX_PATH*2]{};
        DWORD length=static_cast<DWORD>(std::size(path));
        if(QueryFullProcessImageNameW(process,0,path,&length))result.emplace_back(path,length);
        CloseHandle(process);
    }
    CloseHandle(snapshot);
    return result;
}

std::wstring windowsFolder() {
    return knownFolder(L"{F38BF404-1D43-42F2-9305-67DE0B28FC23}"); // FOLDERID_Windows
}

std::wstring registeredTrayName(const RegisteredTrayIcon& entry) {
    return entry.name.empty()?fileName(entry.path):entry.name;
}

std::shared_ptr<const TrayIcon> decodeTraySnapshot(const std::vector<std::uint8_t>& png) {
    static constexpr std::uint8_t signature[]{0x89,'P','N','G',0x0d,0x0a,0x1a,0x0a};
    if(png.size()<=sizeof(signature)||!std::equal(std::begin(signature),std::end(signature),png.begin()))return {};
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    UINT width{},height{};
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))||
        FAILED(factory->CreateStream(&stream))||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(png.data()),static_cast<DWORD>(png.size())))||
        FAILED(factory->CreateDecoderFromStream(stream.Get(),&GUID_ContainerFormatPng,WICDecodeMetadataCacheOnDemand,&decoder))||
        FAILED(decoder->GetFrame(0,&frame))||FAILED(frame->GetSize(&width,&height))||
        width<8||height<8||width>maxImage||height>maxImage||
        FAILED(factory->CreateFormatConverter(&converter))||
        FAILED(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,
            WICBitmapPaletteTypeCustom)))return {};
    // Premultiplied BGRA, as TrayIcon draws with AlphaBlend.
    std::vector<std::uint32_t> pixels(size_t(width)*height);
    if(FAILED(converter->CopyPixels(nullptr,width*4,static_cast<UINT>(pixels.size()*4),reinterpret_cast<BYTE*>(pixels.data()))))
        return {};
    if(std::ranges::all_of(pixels,[](std::uint32_t pixel){return (pixel>>24)==0;}))return {};
    return std::make_shared<TrayIcon>(static_cast<int>(width),static_cast<int>(height),std::move(pixels));
}
}
