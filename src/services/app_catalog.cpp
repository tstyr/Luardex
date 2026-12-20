#include "services/app_catalog.h"
#include "core/storage.h"
#include <knownfolders.h>
#include <propkey.h>
#include <shobjidl.h>

namespace dx {
std::vector<AppItem> installedApps() {
    ComPtr<IShellItem> folder;
    std::vector<AppItem> result;
    if (FAILED(SHCreateItemFromParsingName(L"shell:AppsFolder", nullptr, IID_PPV_ARGS(&folder)))) return result;
    ComPtr<IEnumShellItems> entries;
    if (FAILED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&entries)))) return result;
    for (;;) {
        ComPtr<IShellItem> item;
        if (entries->Next(1, &item, nullptr) != S_OK) break;
        PWSTR title{}, id{};
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &title)) &&
            SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &id)) && *id) {
            std::wstring target = id;
            if (!target.starts_with(L"shell:") && !target.starts_with(L"::") && !fs::path(target).is_absolute())
                target = L"shell:AppsFolder\\" + target;
            result.push_back({title, std::move(target)});
        }
        CoTaskMemFree(title); CoTaskMemFree(id);
        if (result.size() == 2048) break;
    }
    std::sort(result.begin(), result.end(), [](const AppItem& left, const AppItem& right) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, left.name.c_str(), -1,
            right.name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    return result;
}
namespace {
struct StartMenuShortcut {
    AppItem item;
    std::wstring appId;
};
void collectStartMenu(const fs::path& directory,const fs::path& group,std::vector<StartMenuShortcut>& shortcuts,
    std::vector<AppItem>& folders) {
    std::error_code error;
    fs::directory_iterator entry(directory,fs::directory_options::skip_permission_denied,error),end;
    for(;!error&&entry!=end;entry.increment(error)){
        const auto path=entry->path();
        const auto attributes=GetFileAttributesW(path.c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES||(attributes&FILE_ATTRIBUTE_HIDDEN))continue;
        const bool folder=(attributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        if(folder&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        const auto extension=path.extension().wstring();
        if(!folder&&!equal(extension,L".lnk")&&!equal(extension,L".url")&&!equal(extension,L".appref-ms"))continue;

        const auto relative=group/path.filename();
        const auto target=folder?relative.wstring():path.wstring();
        const auto parent=group.wstring();
        std::wstring title=folder?path.filename().wstring():path.stem().wstring();
        std::wstring appId;
        ComPtr<IShellItem2> item;
        if(SUCCEEDED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&item)))){
            PWSTR value{};
            if(SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY,&value))&&value)title=value;
            CoTaskMemFree(value);
            value=nullptr;
            if(!folder&&SUCCEEDED(item->GetString(PKEY_AppUserModel_ID,&value))&&value&&*value)
                appId=L"shell:AppsFolder\\"+std::wstring(value);
            CoTaskMemFree(value);
        }
        if(folder){
            collectStartMenu(path,relative,shortcuts,folders);
            const auto duplicate=std::any_of(folders.begin(),folders.end(),[&](const AppItem& prior){
                return equal(prior.target,target);
            });
            if(!duplicate)folders.push_back({std::move(title),target,AppKind::folder,parent});
        }else{
            shortcuts.push_back({{std::move(title),target,AppKind::application,parent},std::move(appId)});
        }
    }
}
void appendStartMenuFolders(std::vector<AppItem>& items,std::vector<AppItem>& folders) {
    const auto containsGroup=[](std::wstring_view folder,std::wstring_view group){
        return group.size()>=folder.size()&&equal(group.substr(0,folder.size()),folder)&&
            (group.size()==folder.size()||group[folder.size()]==L'\\');
    };
    // Count surviving apps before moving any of them out of their original folders.
    std::erase_if(folders,[&](const AppItem& folder){
        return std::count_if(items.begin(),items.end(),[&](const AppItem& item){
            return containsGroup(folder.target,item.group);
        })<2;
    });
    for(auto& item:items){
        std::wstring_view parent;
        for(const auto& folder:folders){
            if(folder.target.size()>parent.size()&&containsGroup(folder.target,item.group))parent=folder.target;
        }
        item.group=parent;
    }
    for(auto& folder:folders)items.push_back(std::move(folder));
}
}
std::vector<AppItem> startMenuApps(std::vector<AppItem> apps) {
    std::vector<StartMenuShortcut> shortcuts;
    std::vector<AppItem> folders;
    for(const auto* location:{&FOLDERID_Programs,&FOLDERID_CommonPrograms}){
        PWSTR directory{};
        if(SUCCEEDED(SHGetKnownFolderPath(*location,KF_FLAG_DEFAULT,nullptr,&directory))&&directory)
            collectStartMenu(directory,{},shortcuts,folders);
        CoTaskMemFree(directory);
    }
    std::stable_partition(shortcuts.begin(),shortcuts.end(),[](const StartMenuShortcut& shortcut){
        return shortcut.item.group.empty();
    });
    std::vector<AppItem> items;
    std::vector<std::wstring_view> chosenIds;
    for(const auto& shortcut:shortcuts){
        const bool hasId=!shortcut.appId.empty()&&std::any_of(chosenIds.begin(),chosenIds.end(),
            [&](std::wstring_view id){return equal(id,shortcut.appId);});
        const bool hasName=std::any_of(items.begin(),items.end(),[&](const AppItem& item){
            return equal(item.name,shortcut.item.name);
        });
        if(!hasId&&!hasName){
            items.push_back(shortcut.item);
            if(!shortcut.appId.empty())chosenIds.push_back(shortcut.appId);
        }
    }
    appendStartMenuFolders(items,folders);
    const auto menuCount=items.size();
    for(auto& app:apps){
        // Check all shortcuts so that a discarded copy cannot return through AppsFolder.
        const bool hasShortcut=std::any_of(shortcuts.begin(),shortcuts.end(),[&](const StartMenuShortcut& shortcut){
            return equal(shortcut.appId,app.target)||equal(shortcut.item.name,app.name);
        });
        const bool hasApp=std::any_of(items.begin()+menuCount,items.end(),[&](const AppItem& item){
            return equal(item.target,app.target)||equal(item.name,app.name);
        });
        if(!hasShortcut&&!hasApp)items.push_back(std::move(app));
    }
    std::stable_sort(items.begin(),items.end(),[](const AppItem& left,const AppItem& right){
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT,NORM_IGNORECASE|SORT_DIGITSASNUMBERS,left.name.c_str(),-1,
            right.name.c_str(),-1,nullptr,nullptr,0)==CSTR_LESS_THAN;
    });
    return items;
}
bool launchTarget(const std::wstring& target) {
    const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32) log(L"Shell launch failed code=" + std::to_wstring(result));
    return result > 32;
}
HICON targetIcon(const std::wstring& target) {
    SHFILEINFOW info{};
    if (target.starts_with(L"shell:") || target.starts_with(L"::")) {
        PIDLIST_ABSOLUTE item{};
        if (SUCCEEDED(SHParseDisplayName(target.c_str(), nullptr, &item, 0, nullptr))) {
            SHGetFileInfoW(reinterpret_cast<LPCWSTR>(item), 0, &info, sizeof(info), SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON);
            CoTaskMemFree(item);
        }
    } else {
        SHGetFileInfoW(target.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON);
    }
    return info.hIcon;
}
}
