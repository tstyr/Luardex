#include "services/app_catalog.h"
#include "core/storage.h"
#include <knownfolders.h>
#include <propkey.h>
#include <shobjidl.h>
#include <atomic>
#include <thread>

namespace dx {
std::vector<AppItem> installedApps(std::stop_token stop) {
    if(stop.stop_requested())return {};
    ComPtr<IShellItem> folder;
    std::vector<AppItem> result;
    if (FAILED(SHCreateItemFromParsingName(L"shell:AppsFolder", nullptr, IID_PPV_ARGS(&folder)))) return result;
    ComPtr<IEnumShellItems> entries;
    if (stop.stop_requested() || FAILED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&entries)))) return result;
    while (!stop.stop_requested()) {
        ComPtr<IShellItem> item;
        if (entries->Next(1, &item, nullptr) != S_OK || stop.stop_requested()) break;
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
    if(stop.stop_requested())return {};
    std::sort(result.begin(), result.end(), [](const AppItem& left, const AppItem& right) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, left.name.c_str(), -1,
            right.name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    return result;
}
namespace {
// One Start menu entry in the order the old single-pass walk produced it: a folder follows its contents.
struct StartMenuEntry {
    fs::path path;
    std::wstring title,target,group,appId;
    bool folder{};
};
void gatherStartMenu(const fs::path& directory,const fs::path& group,std::vector<StartMenuEntry>& entries,std::stop_token stop) {
    if(stop.stop_requested())return;
    std::error_code error;
    fs::directory_iterator entry(directory,fs::directory_options::skip_permission_denied,error),end;
    for(;!error&&entry!=end&&!stop.stop_requested();entry.increment(error)){
        const auto path=entry->path();
        const auto attributes=GetFileAttributesW(path.c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES||(attributes&FILE_ATTRIBUTE_HIDDEN))continue;
        const bool folder=(attributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        if(folder&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        const auto extension=path.extension().wstring();
        if(!folder&&!equal(extension,L".lnk")&&!equal(extension,L".url")&&!equal(extension,L".appref-ms"))continue;

        const auto relative=group/path.filename();
        StartMenuEntry found{path,folder?path.filename().wstring():path.stem().wstring(),
            folder?relative.wstring():path.wstring(),group.wstring(),{},folder};
        if(folder)gatherStartMenu(path,relative,entries,stop);
        if(stop.stop_requested())return;
        entries.push_back(std::move(found));
    }
}
// Asking the shell for a shortcut's display name and AppUserModelID costs several milliseconds each,
// so the entries are resolved on a few short-lived threads instead of one after another.
void resolveStartMenu(StartMenuEntry& found) {
    ComPtr<IShellItem2> item;
    if(FAILED(SHCreateItemFromParsingName(found.path.c_str(),nullptr,IID_PPV_ARGS(&item))))return;
    PWSTR value{};
    if(SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY,&value))&&value)found.title=value;
    CoTaskMemFree(value);
    value=nullptr;
    if(!found.folder&&SUCCEEDED(item->GetString(PKEY_AppUserModel_ID,&value))&&value&&*value)
        found.appId=L"shell:AppsFolder\\"+std::wstring(value);
    CoTaskMemFree(value);
}
void resolveStartMenu(std::vector<StartMenuEntry>& entries,std::stop_token stop) {
    const auto workers=std::min<size_t>(std::clamp(std::thread::hardware_concurrency(),2u,8u),entries.size());
    std::atomic<size_t> next{0};
    const auto run=[&]{
        for(;;){
            if(stop.stop_requested())break;
            const size_t at=next.fetch_add(1);
            if(at>=entries.size())break;
            resolveStartMenu(entries[at]);
        }
    };
    std::vector<std::jthread> threads;
    for(size_t i=1;i<workers&&!stop.stop_requested();++i){
        try{
            threads.emplace_back([&]{
                const auto apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                try{run();}catch(...){}
                if(SUCCEEDED(apartment))CoUninitialize();
            });
        }catch(...){break;}
    }
    run(); // This thread works too, so a failed thread start only slows the scan.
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
StartMenuScan scanStartMenu(std::stop_token stop) {
    std::vector<StartMenuEntry> entries;
    for(const auto* location:{&FOLDERID_Programs,&FOLDERID_CommonPrograms}){
        if(stop.stop_requested())return {};
        PWSTR directory{};
        if(SUCCEEDED(SHGetKnownFolderPath(*location,KF_FLAG_DEFAULT,nullptr,&directory))&&directory)
            gatherStartMenu(directory,{},entries,stop);
        CoTaskMemFree(directory);
    }
    resolveStartMenu(entries,stop);
    StartMenuScan scan;
    for(auto& entry:entries){
        if(stop.stop_requested())return {};
        if(entry.folder){
            const auto duplicate=std::any_of(scan.folders.begin(),scan.folders.end(),[&](const AppItem& prior){
                return equal(prior.target,entry.target);
            });
            if(!duplicate)scan.folders.push_back({std::move(entry.title),entry.target,AppKind::folder,entry.group});
        }else{
            scan.shortcuts.push_back({{std::move(entry.title),std::move(entry.target),AppKind::application,
                std::move(entry.group)},std::move(entry.appId)});
        }
    }
    return scan;
}
std::vector<AppItem> startMenuApps(StartMenuScan scan,std::vector<AppItem> apps) {
    auto& shortcuts=scan.shortcuts;
    auto& folders=scan.folders;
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
std::unordered_map<std::wstring,std::vector<std::wstring>> folderIconTargets(const std::vector<AppItem>& menu,size_t most) {
    std::unordered_map<std::wstring,std::vector<std::wstring>> icons;
    for(const auto& item:menu){
        if(item.kind!=AppKind::application)continue;
        auto group=std::wstring_view(item.group);
        while(!group.empty()){
            auto& children=icons[std::wstring(group)];
            if(children.size()<most)children.push_back(item.target);
            const auto delimiter=group.rfind(L'\\');
            group=delimiter==std::wstring_view::npos?std::wstring_view{}:group.substr(0,delimiter);
        }
    }
    return icons;
}
std::wstring appName(const std::wstring& appId) {
    if(appId.empty())return {}; // The folder itself would answer with its own name.
    std::wstring name;
    ComPtr<IShellItem> item;
    PWSTR title{};
    if(SUCCEEDED(SHCreateItemFromParsingName((L"shell:AppsFolder\\"+appId).c_str(),nullptr,IID_PPV_ARGS(&item)))&&
        SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY,&title))&&title)name=title;
    CoTaskMemFree(title);
    if(!name.empty())return name;
    const fs::path file(appId);
    return equal(file.extension().wstring(),L".exe")?file.stem().wstring():appId;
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
