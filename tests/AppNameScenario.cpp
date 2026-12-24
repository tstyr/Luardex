// The names shown for the apps behind media sessions, against the Start menu of the PC that runs the test.
#include "services/app_catalog.h"
#include "services/catalog_worker.h"

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <stdexcept>
#include <unordered_map>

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

// The catalog worker's own order of listing and loading, with a synthetic listing and synthetic images.
// The waits are long for a loaded machine; a passing run does not sit through any of them.
constexpr DWORD patience=15000;
constexpr UINT listReady=WM_APP+18,imagesArrived=WM_APP+19;
struct FakeCatalog {
    struct Events {
        HANDLE listing=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        HANDLE finishListing=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        HANDLE loading=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        HANDLE finishLoading=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        std::atomic<int> listFailures{},imageFailures{},otherFailures{},prepares{},early{};
        ~Events(){for(const auto event:{listing,finishListing,loading,finishLoading,done})CloseHandle(event);}
    };
    std::shared_ptr<Events> events=std::make_shared<Events>();
    bool listFails{};
    int loaders{3};
    std::atomic<bool> prepared{};
    std::mutex mutex;
    std::condition_variable_any work;
    std::deque<std::wstring> pending,cachedOrder;
    std::unordered_map<std::wstring,std::shared_ptr<const int>> images;
    std::vector<std::wstring> arrived,loading;
    bool ready{},imagesPosted{};
    ~FakeCatalog(){SetEvent(events->done);}
};
void serveFake(FakeCatalog& data,dx::CatalogTarget& owner,std::stop_token stop) {
    dx::serveCatalog(data,owner,stop,{listReady,imagesArrived},data.loaders,
        [&data]{
            Sleep(50); // Long enough for a thread started too early to load something.
            data.prepared=true;
            ++data.events->prepares;
        },
        [&data](std::stop_token){
            if(!data.prepared)++data.events->early;
            SetEvent(data.events->listing);
            if(data.listFails)throw std::runtime_error("synthetic listing failure");
            WaitForSingleObject(data.events->finishListing,4*patience);
            std::lock_guard lock(data.mutex);
            data.pending.push_back(L"listed");
        },
        [&data]{
            return [&data](const std::wstring& target,std::stop_token){
                if(!data.prepared)++data.events->early;
                if(target.starts_with(L"bad"))throw std::runtime_error("synthetic image failure");
                if(target.starts_with(L"slow")){
                    SetEvent(data.events->loading);
                    WaitForSingleObject(data.events->finishLoading,4*patience);
                }
                return std::make_shared<const int>(1);
            };
        },
        [&data](const wchar_t* message){
            const std::wstring_view said=message;
            if(said==L"App catalog loading failed")++data.events->listFailures;
            else if(said==L"Icon loading failed")++data.events->imageFailures;
            else ++data.events->otherFailures;
        });
}
bool awaitMessage(HWND window,UINT message,ULONGLONG deadline) {
    MSG received{};
    for(;;){
        if(PeekMessageW(&received,window,message,message,PM_REMOVE))return true;
        const auto now=GetTickCount64();
        if(now>=deadline)return false;
        MsgWaitForMultipleObjectsEx(0,nullptr,static_cast<DWORD>(deadline-now),QS_POSTMESSAGE,MWMO_INPUTAVAILABLE);
    }
}
// Takes the arrival messages as the application does, until every target has its image.
bool awaitImages(HWND window,FakeCatalog& data,std::initializer_list<const wchar_t*> targets) {
    const auto deadline=GetTickCount64()+patience;
    for(;;){
        {
            std::lock_guard lock(data.mutex);
            data.imagesPosted=false;
            bool all=true;
            for(const auto* target:targets)all=all&&data.images.contains(target);
            if(all)return true;
        }
        if(!awaitMessage(window,imagesArrived,deadline))return false;
    }
}
void request(FakeCatalog& data,const wchar_t* target) {
    {std::lock_guard lock(data.mutex);data.pending.push_back(target);}
    data.work.notify_all();
}
bool isReady(FakeCatalog& data) {
    std::lock_guard lock(data.mutex);
    return data.ready;
}

void checkImagesBesideListing(bool listFails) {
    const HWND window=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    check(window!=nullptr,"message target");
    {
        dx::CatalogWorker<FakeCatalog> worker;
        auto& data=worker.data();
        const auto events=data.events;
        data.listFails=listFails;
        data.pending={L"dock one",L"dock two"}; // The Dock asks before the worker starts.
        worker.start(window,serveFake);
        check(WaitForSingleObject(events->listing,patience)==WAIT_OBJECT_0,"listing started");
        if(listFails){
            check(awaitMessage(window,listReady,GetTickCount64()+patience),"a failed listing still ends");
            check(isReady(data)&&events->listFailures==1,"and is reported");
            check(awaitImages(window,data,{L"dock one",L"dock two"}),"Dock icons arrive when the listing fails");
            request(data,L"dock later");
            check(awaitImages(window,data,{L"dock later"}),"loading goes on after a failed listing");
        }else{
            check(awaitImages(window,data,{L"dock one",L"dock two"}),"Dock icons arrive during a slow listing");
            check(!isReady(data),"the listing had not ended");
            SetEvent(events->finishListing);
            check(awaitMessage(window,listReady,GetTickCount64()+patience),"the list is announced");
            check(awaitImages(window,data,{L"listed"}),"what the listing queued is loaded");
            check(events->listFailures==0,"no failure reported");
        }
        check(worker.finish(patience),"idle loaders end with the stop request");
        check(events->prepares==1&&events->early==0,"nothing is loaded or listed before the one preparation");
        check(events->otherFailures==0&&events->imageFailures==0,"no loader failed");
    }
    DestroyWindow(window);
}

void checkFailedImage() {
    const HWND window=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    check(window!=nullptr,"message target");
    {
        dx::CatalogWorker<FakeCatalog> worker;
        auto& data=worker.data();
        const auto events=data.events;
        data.loaders=1; // One thread has to get past both failures itself.
        data.pending={L"bad one",L"dock one",L"bad two",L"dock two"};
        SetEvent(events->finishListing);
        worker.start(window,serveFake);
        check(awaitImages(window,data,{L"dock one",L"dock two",L"listed"}),"loading goes on after a failed image");
        {
            std::lock_guard lock(data.mutex);
            check(!data.images.contains(L"bad one")&&!data.images.contains(L"bad two"),"a failed image is not kept");
        }
        check(events->imageFailures==2&&events->otherFailures==0,"each failed image is reported");
        request(data,L"bad one");
        request(data,L"dock three");
        check(awaitImages(window,data,{L"dock three"})&&events->imageFailures==3,"a failed image can be asked for again");
        check(worker.finish(patience),"the loader ends with the stop request");
    }
    DestroyWindow(window);
}

// An image that does not answer keeps one loader, however often it is asked for.
void checkSameImageTwice() {
    const HWND window=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    check(window!=nullptr,"message target");
    {
        dx::CatalogWorker<FakeCatalog> worker;
        auto& data=worker.data();
        const auto events=data.events;
        data.pending={L"slow one",L"slow one",L"slow one",L"slow one"};
        SetEvent(events->finishListing);
        worker.start(window,serveFake);
        check(awaitImages(window,data,{L"listed"}),"the other loaders go on");
        {
            std::lock_guard lock(data.mutex);
            check(std::ranges::count(data.loading,L"slow one")==1&&data.pending.empty(),"it is read once");
        }
        SetEvent(events->finishLoading);
        check(awaitImages(window,data,{L"slow one"}),"and arrives");
        check(worker.finish(patience),"the loaders end with the stop request");
        check(data.loading.empty(),"nothing is left as being read");
    }
    DestroyWindow(window);
}

void checkStopDuringImage() {
    const HWND window=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    check(window!=nullptr,"message target");
    std::shared_ptr<FakeCatalog::Events> events;
    {
        dx::CatalogWorker<FakeCatalog> worker;
        events=worker.data().events;
        worker.data().pending={L"slow one",L"slow two",L"slow three"};
        SetEvent(events->finishListing);
        worker.start(window,serveFake);
        check(WaitForSingleObject(events->loading,patience)==WAIT_OBJECT_0,"an image is being loaded");
        check(awaitMessage(window,listReady,GetTickCount64()+patience),"the listing does not wait for it");
        const auto before=GetTickCount64();
        check(!worker.finish(50),"a slow image must not block shutdown");
        check(GetTickCount64()-before<patience,"the wait is bounded");
    }
    check(WaitForSingleObject(events->done,0)==WAIT_TIMEOUT,"the loaders own the outstanding data");
    SetEvent(events->finishLoading);
    check(WaitForSingleObject(events->done,patience)==WAIT_OBJECT_0,"released after the image returns");
    MSG message{};
    check(!PeekMessageW(&message,window,imagesArrived,imagesArrived,PM_REMOVE),"no image posted after disconnect");
    check(events->listFailures==0&&events->imageFailures==0&&events->otherFailures==0,"nothing reported");
    DestroyWindow(window);
}
}

int main() {
    checkCatalogStop();
    checkImagesBesideListing(false);
    checkImagesBesideListing(true);
    checkFailedImage();
    checkSameImageTwice();
    checkStopDuringImage();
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
