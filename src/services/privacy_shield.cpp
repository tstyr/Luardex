#include "services/privacy_shield.h"
#include <algorithm>
#include <array>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace dx {
namespace {
constexpr wchar_t folded(wchar_t c) {return c>=L'A'&&c<=L'Z'?static_cast<wchar_t>(c-L'A'+L'a'):c;}
}

const std::vector<CaptureApp>& defaultCaptureApps() {
    // Discord starts with Windows for many people, and nothing tells from outside whether it shares the screen.
    static const std::vector<CaptureApp> apps{{L"obs64.exe"},{L"obs32.exe"},{L"ShareX.exe"},{L"Discord.exe",true},
        {L"Teams.exe"},{L"ms-teams.exe"},{L"Zoom.exe"},{L"Webex.exe"},{L"CiscoCollabHost.exe"}};
    return apps;
}

std::wstring_view exeName(std::wstring_view path) {
    const auto slash=path.find_last_of(L"\\/");
    return slash==std::wstring_view::npos?path:path.substr(slash+1);
}

bool sameExe(std::wstring_view a,std::wstring_view b) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](wchar_t x,wchar_t y){return folded(x)==folded(y);});
}

const CaptureApp* findCaptureApp(std::wstring_view path,const std::vector<CaptureApp>& apps) {
    const auto name=exeName(path);
    if(name.empty())return nullptr;
    const auto at=std::find_if(apps.begin(),apps.end(),[&](const CaptureApp& app){return sameExe(app.exe,name);});
    return at==apps.end()?nullptr:&*at;
}

bool captureDetected(const std::vector<std::wstring>& running,const std::vector<std::wstring>& onMic,
    const std::vector<CaptureApp>& apps) {
    return std::any_of(running.begin(),running.end(),[&](const std::wstring& path){
        const auto* app=findCaptureApp(path,apps);
        return app&&(!app->onlyWithMic||std::any_of(onMic.begin(),onMic.end(),
            [&](const std::wstring& other){return sameExe(exeName(other),app->exe);}));
    });
}

void PrivacyShield::set(bool hide) {
    mode=hide==detected?ShieldMode::automatic:hide?ShieldMode::forceOn:ShieldMode::forceOff;
}

void PrivacyShield::found(bool capture) {
    detected=capture;
    if(!capture&&mode==ShieldMode::forceOff)mode=ShieldMode::automatic;
}

bool isPrivateWidgetId(std::wstring_view id,bool markedPrivate) {
    if(markedPrivate)return true;
    constexpr std::array<std::wstring_view,4> kinds{L"notes",L"todo",L"calendar",L"github"};
    // Whole words only: "io.github.name.clock" is written by someone on GitHub, but shows nothing from there.
    const auto dot=id.find_last_of(L'.');
    const auto last=dot==std::wstring_view::npos?id:id.substr(dot+1);
    for(size_t start=0;start<=last.size();){
        const auto end=std::min(last.find_first_of(L"-_/",start),last.size());
        const auto word=last.substr(start,end-start);
        if(std::any_of(kinds.begin(),kinds.end(),[&](auto kind){return sameExe(kind,word);}))return true;
        start=end+1;
    }
    return false;
}

bool pluginWidgetShielded(bool shieldActive,std::wstring_view pluginId,std::wstring_view widgetId,bool markedPrivate) {
    return shieldActive&&(isPrivateWidgetId(widgetId,markedPrivate)||isPrivateWidgetId(pluginId));
}

#ifdef _WIN32
std::optional<std::vector<std::wstring>> runningCaptureApps(const std::vector<CaptureApp>& apps) {
    constexpr int processLimit=8192;
    const HANDLE list=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(list==INVALID_HANDLE_VALUE)return std::nullopt;
    std::vector<std::wstring> found;
    DWORD own{};
    const bool sessionKnown=ProcessIdToSessionId(GetCurrentProcessId(),&own)!=FALSE;
    PROCESSENTRY32W entry{};
    entry.dwSize=sizeof(entry);
    BOOL more=Process32FirstW(list,&entry);
    const bool read=more!=FALSE;
    for(int i=0;more&&i<processLimit;++i,more=Process32NextW(list,&entry)){
        const auto* app=findCaptureApp(entry.szExeFile,apps);
        if(!app)continue;
        // What another person records in a session of their own does not show this screen.
        DWORD session{};
        if(sessionKnown&&ProcessIdToSessionId(entry.th32ProcessID,&session)&&session!=own)continue;
        if(std::none_of(found.begin(),found.end(),[&](const auto& name){return sameExe(name,app->exe);}))
            found.push_back(app->exe);
    }
    CloseHandle(list);
    if(!read)return std::nullopt;
    return found;
}
#endif
} // namespace dx
