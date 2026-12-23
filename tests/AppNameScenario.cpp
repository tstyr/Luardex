// The names shown for the apps behind media sessions, against the Start menu of the PC that runs the test.
#include "services/app_catalog.h"
#include "services/catalog_worker.h"

#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAILED: %s\n", what); ++failures; }
}
struct SlowCall {
    struct Events {
        HANDLE started=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        HANDLE resume=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        bool posted{},stopped{},reported{};
        ~Events(){CloseHandle(started);CloseHandle(resume);CloseHandle(done);}
    };
    std::shared_ptr<Events> events=std::make_shared<Events>();
    ~SlowCall(){SetEvent(events->done);}
};

void checkCatalogStop() {
    std::stop_source cancelled;
    cancelled.request_stop();
    check(dx::installedApps(cancelled.get_token()).empty(),"cancelled AppsFolder enumeration");
    const auto menu=dx::scanStartMenu(cancelled.get_token());
    check(menu.shortcuts.empty()&&menu.folders.empty(),"cancelled Start menu scan");
    const HWND window=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    check(window!=nullptr,"message target");
    std::shared_ptr<SlowCall::Events> events;
    {
        dx::CatalogWorker<SlowCall> worker;
        events=worker.data().events;
        worker.start(window,[](SlowCall& data,dx::CatalogTarget& target,std::stop_token stop){
            SetEvent(data.events->started);
            WaitForSingleObject(data.events->resume,5000);
            data.events->stopped=stop.stop_requested();
            data.events->posted=target.post(WM_APP+17);
            target.whileConnected([&]{data.events->reported=true;});
        });
        check(WaitForSingleObject(events->started,3000)==WAIT_OBJECT_0,"slow call started");
        check(!worker.finish(20),"a slow shell call must not block shutdown");
    }
    check(WaitForSingleObject(events->done,0)==WAIT_TIMEOUT,"worker owns the outstanding data");
    SetEvent(events->resume);
    check(WaitForSingleObject(events->done,3000)==WAIT_OBJECT_0,"private state released after return");
    MSG message{};
    check(events->stopped&&!events->posted&&!PeekMessageW(&message,window,WM_APP+17,WM_APP+17,PM_REMOVE),
        "nothing posted after disconnect");
    check(!events->reported,"nothing logged after disconnect");
    dx::CatalogTarget connected(window);
    int ran=0;
    connected.whileConnected([&]{++ran;});
    check(ran==1,"a connected worker may log");
    connected.disconnect();
    connected.whileConnected([&]{++ran;});
    check(ran==1,"a disconnected worker may not");
    DestroyWindow(window);
}
}

int main() {
    checkCatalogStop();
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    check(dx::appName(L"").empty(), "no ID gives no name");
    check(dx::appName(L"LuardexNoSuchPlayer.exe") == L"LuardexNoSuchPlayer", "an unlisted player loses .exe");
    check(dx::appName(L"C:\\No such folder\\LuardexNoSuchPlayer.EXE") == L"LuardexNoSuchPlayer", "and its path");
    check(dx::appName(L"LuardexNoSuchPlayer!App") == L"LuardexNoSuchPlayer!App", "any other unlisted ID is kept");

    constexpr std::wstring_view folder = L"shell:AppsFolder\\";
    int compared = 0;
    for (const auto& app : dx::installedApps()) {
        if (!app.target.starts_with(folder)) continue;
        check(dx::appName(app.target.substr(folder.size())) == app.name, "a listed app has its Start menu name");
        if (++compared == 20) break;
    }
    std::printf("compared %d installed apps\n", compared);
    CoUninitialize();
    return failures ? 1 : 0;
}
