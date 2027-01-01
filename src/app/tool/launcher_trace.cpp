#include "app/tool/launcher_trace.h"
#include "core/data_profile.h"
#include "core/storage.h"
#include <chrono>

namespace dx {
namespace {
// Numeric-only milestone trace for a single full-screen launcher opening in the development profile.
// Never records app names, search queries, file paths, or user-specific strings.
struct LauncherTrace {
    std::uint64_t trial{};
    HWND window{};
    std::chrono::steady_clock::time_point started{};
    bool active{},cold{};
    bool layoutLogged{},readyLayoutLogged{},backdropLogged{},backdropTimedOut{};
    bool searchReadyLogged{},catalogReadyLogged{},firstPaintLogged{},stageLogged{};
    bool selectableLogged{},settledLogged{},iconsReadyLogged{};
    size_t lastMissingIcons{};

    long long elapsedMs() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
    }
    bool matches(HWND hwnd) const { return active&&hwnd&&window==hwnd; }
    std::wstring prefix(const wchar_t* event) const {
        return L"Launcher trace trial="+std::to_wstring(trial)+L" event="+event+L" ms="+std::to_wstring(elapsedMs());
    }
} launcherTrace;
}

void traceOpen(HWND hwnd) {
    if(dataProfile()!=DataProfile::development||!hwnd||launcherTrace.matches(hwnd))return;
    const auto next=launcherTrace.trial+1;
    launcherTrace={};
    launcherTrace.trial=next;
    launcherTrace.window=hwnd;
    launcherTrace.started=std::chrono::steady_clock::now();
    launcherTrace.active=true;
    launcherTrace.cold=next==1;
    log(L"Launcher trace trial="+std::to_wstring(launcherTrace.trial)+L" event=open cold="+
        std::to_wstring(launcherTrace.cold?1:0));
}

void traceLayout(HWND hwnd,size_t items,size_t visible,size_t buttons,int dots,int sheets,bool indexReady,
    bool toolVisible,bool veiled,long long layoutMs) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd))return;
    const bool first=!launcherTrace.layoutLogged;
    const bool becameReady=launcherTrace.layoutLogged&&!launcherTrace.readyLayoutLogged&&items>0;
    if(!first&&!becameReady)return;
    if(first)launcherTrace.layoutLogged=true;
    if(items>0)launcherTrace.readyLayoutLogged=true;
    log(launcherTrace.prefix(first?L"layout":L"layout_ready")+L" layout_ms="+std::to_wstring(layoutMs)+
        L" items="+std::to_wstring(items)+L" visible="+std::to_wstring(visible)+L" buttons="+std::to_wstring(buttons)+
        L" dots="+std::to_wstring(dots)+L" pages="+std::to_wstring(sheets)+
        L" index_ready="+std::to_wstring(indexReady?1:0));
    if(toolVisible&&indexReady&&!launcherTrace.catalogReadyLogged){
        launcherTrace.searchReadyLogged=launcherTrace.catalogReadyLogged=true;
        log(launcherTrace.prefix(L"search_ready")+L" index_ready=1");
    }
    if(toolVisible&&!veiled&&visible>0&&!launcherTrace.selectableLogged){
        launcherTrace.selectableLogged=true;
        log(launcherTrace.prefix(L"selectable")+L" visible="+std::to_wstring(visible)+L" veiled=0");
    }
}

void traceBackdropTimeout(HWND hwnd) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.backdropTimedOut)return;
    launcherTrace.backdropTimedOut=true;
    log(launcherTrace.prefix(L"backdrop_wait")+L" state=timeout");
}

void traceBackdropResult(HWND hwnd,const wchar_t* state,long long workerMs,bool read,bool late,int code) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.backdropLogged)return;
    launcherTrace.backdropLogged=true;
    log(launcherTrace.prefix(L"backdrop")+L" state="+state+L" worker_ms="+std::to_wstring(workerMs)+
        L" read="+std::to_wstring(read?1:0)+L" late="+std::to_wstring(late?1:0)+L" code="+std::to_wstring(code));
}

void traceFirstPaint(HWND hwnd,bool hasFind,bool indexReady,size_t visible,bool hasBackdrop,bool motionEnabled,bool veiled) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd))return;
    if(!launcherTrace.firstPaintLogged){
        launcherTrace.firstPaintLogged=true;
        log(launcherTrace.prefix(L"first_paint")+L" visible="+std::to_wstring(visible)+
            L" backdrop="+std::to_wstring(hasBackdrop?1:0));
    }
    if(hasFind&&(!launcherTrace.searchReadyLogged||(indexReady&&!launcherTrace.catalogReadyLogged))){
        launcherTrace.searchReadyLogged=true;
        if(indexReady)launcherTrace.catalogReadyLogged=true;
        log(launcherTrace.prefix(L"search_ready")+L" index_ready="+std::to_wstring(indexReady?1:0));
    }
    if(!motionEnabled&&!veiled&&visible>0&&!launcherTrace.selectableLogged){
        launcherTrace.selectableLogged=true;
        log(launcherTrace.prefix(L"selectable")+L" visible="+std::to_wstring(visible)+L" veiled=0");
    }
}

void traceStage(HWND hwnd,size_t rows,size_t visible,bool veiled,long long stageMs) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.stageLogged)return;
    launcherTrace.stageLogged=true;
    log(launcherTrace.prefix(L"stage")+L" stage_ms="+std::to_wstring(stageMs)+L" rows="+std::to_wstring(rows)+
        L" veiled="+std::to_wstring(veiled?1:0));
    if(visible>0&&!launcherTrace.selectableLogged){
        launcherTrace.selectableLogged=true;
        log(launcherTrace.prefix(L"selectable")+L" visible="+std::to_wstring(visible)+
            L" veiled="+std::to_wstring(veiled?1:0));
    }
}

void traceSettled(HWND hwnd,size_t visible) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.settledLogged)return;
    launcherTrace.settledLogged=true;
    log(launcherTrace.prefix(L"settled")+L" visible="+std::to_wstring(visible));
}

void traceClose(HWND hwnd) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd))return;
    log(launcherTrace.prefix(L"close")+L" selectable="+std::to_wstring(launcherTrace.selectableLogged?1:0)+
        L" icons_ready="+std::to_wstring(launcherTrace.iconsReadyLogged?1:0)+
        L" missing="+std::to_wstring(launcherTrace.lastMissingIcons));
    launcherTrace.active=false;
    launcherTrace.window=nullptr;
}

void noteLauncherIcons(HWND hwnd,size_t total,size_t missing) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.iconsReadyLogged)return;
    launcherTrace.lastMissingIcons=missing;
    if(missing!=0)return;
    launcherTrace.iconsReadyLogged=true;
    log(launcherTrace.prefix(L"icons_ready")+L" total="+std::to_wstring(total)+L" missing=0");
}
}
