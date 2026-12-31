// The files of the apps in the Dock: their names, their stamps, and where a pinned app went with an update.
#include "app/dock/dock_pins.h"
#include "app/dock/dock_shared.h"
#include <appmodel.h>
#include <propkey.h>

namespace dx {
std::wstring dockAppName(const std::wstring& path) {
    ComPtr<IPropertyStore> properties;
    if(SUCCEEDED(SHGetPropertyStoreFromParsingName(path.c_str(),nullptr,GPS_DEFAULT,IID_PPV_ARGS(&properties)))){
        PROPVARIANT value{};
        std::wstring name;
        if(SUCCEEDED(properties->GetValue(PKEY_FileDescription,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)
            name=value.pwszVal;
        PropVariantClear(&value);
        if(!name.empty())return name;
    }
    return fs::path(path).stem().wstring();
}

bool isLocalFixedPath(std::wstring_view path) {
    if(path.size()<3||path[1]!=L':'||(path[2]!=L'\\'&&path[2]!=L'/'))return false;
    const wchar_t root[4]{path[0],L':',L'\\',L'\0'};
    return GetDriveTypeW(root)==DRIVE_FIXED;
}

FileStamp readLocalFileStamp(const std::wstring& path) {
    if(!isLocalFixedPath(path))return {};
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data)){
        const auto error=GetLastError();
        if(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND)return {true,false,0,0};
        return {};
    }
    const ULONGLONG write=(static_cast<ULONGLONG>(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime;
    const ULONGLONG size=(static_cast<ULONGLONG>(data.nFileSizeHigh)<<32)|data.nFileSizeLow;
    return {true,true,write,size};
}

std::wstring resolveMissingVersionedPin(const std::wstring& pin) {
    if(!isLocalFixedPath(pin)||GetFileAttributesW(pin.c_str())!=INVALID_FILE_ATTRIBUTES)return {};
    const auto oldError=GetLastError();
    const bool definitelyGone=oldError==ERROR_FILE_NOT_FOUND||oldError==ERROR_PATH_NOT_FOUND;
    if(const auto msix=parseMsixPath(pin)){
        const auto family=msix->familyName();
        UINT32 count{},bufferLength{};
        const auto probe=GetPackagesByPackageFamily(family.c_str(),&count,nullptr,&bufferLength,nullptr);
        if((probe!=ERROR_INSUFFICIENT_BUFFER&&probe!=ERROR_SUCCESS)||!count||!bufferLength)return {};
        std::vector<PWSTR> names(count);
        std::vector<wchar_t> buffer(bufferLength);
        if(GetPackagesByPackageFamily(family.c_str(),&count,names.data(),&bufferLength,buffer.data())!=ERROR_SUCCESS)
            return {};
        std::wstring best,bestVersion;
        for(UINT32 i=0;i<count;++i){
            UINT32 pathLength{};
            const auto lenStatus=GetPackagePathByFullName(names[i],&pathLength,nullptr);
            if(lenStatus!=ERROR_INSUFFICIENT_BUFFER||!pathLength)continue;
            std::wstring pkgPath(pathLength,L'\0');
            if(GetPackagePathByFullName(names[i],&pathLength,pkgPath.data())!=ERROR_SUCCESS)continue;
            if(!pkgPath.empty()&&pkgPath.back()==L'\0')pkgPath.pop_back();
            const auto candidate=(fs::path(pkgPath)/msix->subpath).wstring();
            const auto match=matchUpdatedPin(pin,candidate);
            if(match==PinMatch::none||(match!=PinMatch::newerVersion&&!definitelyGone))continue;
            if(GetFileAttributesW(candidate.c_str())==INVALID_FILE_ATTRIBUTES)continue;
            const auto candMsix=parseMsixPath(candidate);
            if(!candMsix)continue;
            if(best.empty()||compareDotVersion(candMsix->version,bestVersion)>0){
                best=candidate;
                bestVersion=candMsix->version;
            }
        }
        return best;
    }
    if(const auto vp=parseVersionedPath(pin)){
        if(!isLocalFixedPath(vp->parent))return {};
        std::error_code error;
        fs::directory_iterator it(vp->parent,fs::directory_options::skip_permission_denied,error),end;
        std::wstring best,bestVersion;
        bool bestNumeric{};
        ULONGLONG bestTime{};
        int scanned=0;
        for(;!error&&it!=end&&scanned<256;it.increment(error),++scanned){
            std::error_code dirError;
            if(!it->is_directory(dirError)||dirError)continue;
            const auto candidate=(it->path()/vp->subpath).wstring();
            const auto match=matchUpdatedPin(pin,candidate);
            if(match==PinMatch::none||(match!=PinMatch::newerVersion&&!definitelyGone))continue;
            if(!fs::is_regular_file(candidate,dirError)||dirError)continue;
            const auto candVp=parseVersionedPath(candidate);
            if(!candVp)continue;
            const auto stamp=readLocalFileStamp(candidate);
            const auto writeTime=stamp.valid&&stamp.exists?stamp.writeTime:0ULL;
            bool better=best.empty();
            if(!better){
                if(candVp->numeric&&bestNumeric){
                    const int cmp=compareDotVersion(candVp->version,bestVersion);
                    better=cmp>0||(cmp==0&&writeTime>bestTime);
                }else{
                    better=writeTime>bestTime;
                }
            }
            if(better){
                best=candidate;
                bestVersion=candVp->version;
                bestNumeric=candVp->numeric;
                bestTime=writeTime;
            }
        }
        return best;
    }
    return {};
}
} // namespace dx
