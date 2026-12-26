#pragma once
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
struct TrayIcon;

// One icon Windows recorded under HKCU\Control Panel\NotifyIconSettings. The key is read, never written.
// It records every icon registered at some point, so a running app may not be showing its icon now.
struct RegisteredTrayIcon {
    std::wstring path;                  // the executable, with its known folder resolved
    std::wstring name;                  // the first tooltip line, the file description or the file name
    bool promoted{};                    // set to show on the taskbar
    std::vector<std::uint8_t> snapshot; // the PNG image Windows keeps of the icon
};

inline bool sameText(std::wstring_view a,std::wstring_view b) {
    return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),
        [](wchar_t x,wchar_t y){return std::towlower(x)==std::towlower(y);});
}
inline bool startsWithText(std::wstring_view text,std::wstring_view prefix) {
    return text.size()>=prefix.size()&&sameText(text.substr(0,prefix.size()),prefix);
}
// Explorer can append a status after the name, such as "App: Connected".
inline bool trayNameMatches(std::wstring_view listed,std::wstring_view name) {
    if(name.empty()||!startsWithText(listed,name))return false;
    auto suffix=listed.substr(name.size());
    if(suffix.empty())return true;
    while(!suffix.empty()&&suffix.front()==L' ')suffix.remove_prefix(1);
    return suffix.starts_with(L':')||suffix.starts_with(L'\uFF1A');
}
// Whether path lies inside folder, compared without case, on a whole folder name.
inline bool insideFolder(std::wstring_view path,std::wstring_view folder) {
    while(!folder.empty()&&(folder.back()==L'\\'||folder.back()==L'/'))folder.remove_suffix(1);
    return !folder.empty()&&path.size()>folder.size()&&startsWithText(path,folder)&&
        (path[folder.size()]==L'\\'||path[folder.size()]==L'/');
}
// Splits a path recorded as "{known folder GUID}\rest". Returns false for a plain path.
inline bool splitKnownFolder(std::wstring_view path,std::wstring& folder,std::wstring& rest) {
    if(path.size()<40||path.front()!=L'{'||path[37]!=L'}')return false;
    folder.assign(path.substr(0,38));
    rest.assign(path.substr(path.size()>38&&path[38]==L'\\'?39:38));
    return true;
}
// The first line of a tooltip, trimmed and limited.
inline std::wstring firstLine(std::wstring_view text,size_t limit=128) {
    text=text.substr(0,text.find_first_of(L"\r\n"));
    while(!text.empty()&&std::iswspace(text.front()))text.remove_prefix(1);
    while(!text.empty()&&std::iswspace(text.back()))text.remove_suffix(1);
    return std::wstring(text.substr(0,limit));
}

// The recorded icons to offer as hidden ones, as indexes into entries: the app is running, the icon is not
// set to show on the taskbar, it is not part of Windows (whether those show cannot be told), and no icon of
// that name is already listed. An app recorded twice is offered once.
inline std::vector<size_t> hiddenTrayEntries(const std::vector<RegisteredTrayIcon>& entries,
    const std::vector<std::wstring>& running,std::wstring_view windowsFolder,const std::vector<std::wstring>& listed) {
    std::vector<size_t> result;
    const auto taken=[&](const std::wstring& name){
        return std::ranges::any_of(listed,[&](const std::wstring& item){return trayNameMatches(item,name);})||
            std::ranges::any_of(result,[&](size_t kept){return sameText(entries[kept].name,name);});
    };
    for(size_t i=0;i<entries.size();++i){
        const auto& entry=entries[i];
        if(entry.promoted||entry.path.empty()||entry.name.empty()||insideFolder(entry.path,windowsFolder))continue;
        if(std::ranges::none_of(running,[&](const std::wstring& path){return sameText(path,entry.path);}))continue;
        if(std::ranges::any_of(result,[&](size_t kept){return sameText(entries[kept].path,entry.path);}))continue;
        if(taken(entry.name))continue;
        result.push_back(i);
    }
    return result;
}

// Windows side. Call on a thread with COM initialized.
std::vector<RegisteredTrayIcon> readRegisteredTrayIcons();
// The recorded tooltip, else the file description, else the file name.
std::wstring registeredTrayName(const RegisteredTrayIcon& entry);
std::vector<std::wstring> runningExecutables();
std::wstring windowsFolder();
std::shared_ptr<const TrayIcon> decodeTraySnapshot(const std::vector<std::uint8_t>& png);
}
