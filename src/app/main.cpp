#include "app/app.h"
#include "app/lifetime.h"
#include "services/audio_endpoint.h"
#include "update/shared.h"
#include "update/layout.h"
#include <oleacc.h>

namespace dx {
namespace {
struct StartupPlatform {
    // The taskbar is back and everything is saved. A call that Windows or a server has not answered by now is
    // not waited for: the process ends around it, without taking apart what its thread may still use.
    static void endThreads(int result){
        endAroundBackground(result,500,[]{
            const auto names=runningInBackground();
            log(L"Ended while a background call was still running: "+(names.empty()?L"see the lines above":names));
        });
    }
    static void stopGraphics(ULONG_PTR token){Gdiplus::GdiplusShutdown(token);}
    static void closeHandle(HANDLE handle){CloseHandle(handle);}
    static void leaveApartment(){winrt::uninit_apartment();}
};
}
} // namespace dx

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    using namespace dx;
    int argc{};
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    std::vector<std::wstring> args;
    for(int i=1;i<argc;++i)args.emplace_back(argv[i]);
    if(argv)LocalFree(argv);
    const auto profile=takeDataProfile(args);
    if(!profile)return 2;
    setDataProfile(*profile);
    const auto matchesProfile=[&](HWND window){
        return (GetPropW(window,developmentBarProperty)!=nullptr)==(*profile==DataProfile::development);
    };
    if(args.size()==4&&args[0]==L"--guard"){
        try{return runGuard(std::stoul(args[1]),std::stoull(args[2]),std::stoul(args[3]),instanceMutex);}catch(...){return 2;}
    }
    if(args.size()==1&&args[0]==L"--restore-windows"){
        auto existing=FindWindowW(barClass,nullptr);
        if(existing)PostMessageW(existing,restoreMessage,restoreRequest,0);
        const auto restored=restoreTaskbarResult(true,10000);
        if(existing&&restored.previousSpace)
            PostMessageW(existing,restoreMessage,restoreSpaceHandoff,static_cast<LPARAM>(*restored.previousSpace));
        return (restored.shown&&restored.space)?0:3;
    }
    if(args.size()==2&&args[0]==L"--open"){
        auto existing=FindWindowW(barClass,nullptr);
        const auto route=routeNumber(args[1]);
        if(!route)return 2;
        if(existing&&!matchesProfile(existing))return 4;
        if(existing)return PostMessageW(existing,openSurface,route,0)?0:3;
    }
    // For scripts: it never starts the app, and nothing but the exit code tells that none runs.
    if(!args.empty()&&args[0]==L"--activity"){
        const auto update=parseActivity({args.begin()+1,args.end()});
        if(!update)return 2;
        const auto existing=FindWindowW(barClass,nullptr);
        if(!existing)return 3;
        if(!matchesProfile(existing))return 4;
        const auto packed=packActivity(*update);
        COPYDATASTRUCT data{activityMessage,static_cast<DWORD>(packed.size()*sizeof(wchar_t)),const_cast<wchar_t*>(packed.data())};
        DWORD_PTR taken{};
        return SendMessageTimeoutW(existing,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&data),SMTO_ABORTIFHUNG,2000,&taken)&&taken?0:3;
    }
    if(args.size()==1&&args[0]==L"--exit"){
        const int result=requestExit(barClass,instanceMutex,matchesProfile,10000);
        if(result==3)log(L"Exit request was not confirmed");
        return result;
    }
    // Outside the try block: App is destroyed first, then GDI+, the single-instance mutex and the apartment,
    // and a caught WinRT error is released while its apartment still exists.
    StartupResources<StartupPlatform> startup;
    try{
        winrt::init_apartment(winrt::apartment_type::single_threaded);startup.apartment=true;
        if(args.size()==1&&args[0]==L"--diagnose-notifications"){
            winrt::uninit_apartment();startup.apartment=false;
            winrt::init_apartment();startup.apartment=true;
            return Services::probeNotifications();
        }
        if(args.size()==1&&args[0]==L"--diagnose"){
            DesktopHost::inspect();log(taskbarVisible()?L"Taskbar visible":L"Taskbar hidden");
            float volume{};bool mute{};
            log(L"Core Audio read "+errorHex(defaultVolume(volume,mute)));
            return 0;
        }
        startup.single=CreateMutexW(nullptr,TRUE,instanceMutex);
        if(!startup.single||GetLastError()==ERROR_ALREADY_EXISTS)return 4;
        StartPriority priority;
        if(!restoreTaskbar(false,10000,false)){log(L"Recovery journal unavailable; startup halted");return 3;}
        // An older root launcher can still try the fallback executable after recovery failed.
        std::wstring executable(32768,L'\0');
        executable.resize(GetModuleFileNameW(nullptr,executable.data(),static_cast<DWORD>(executable.size())));
        if(const auto root=update::installRootOf(executable)){
            const bool probe=args.size()==2&&args[0]==update::healthOption&&update::healthToken(args[1])&&updaterRunning();
            if(update::settingsRestorePending(update::Layout{*root},probe)){
                log(L"Startup deferred until settings recovery finishes");
                return 3;
            }
        }
        INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES|ICC_LISTVIEW_CLASSES};
        InitCommonControlsEx(&controls);
        Gdiplus::GdiplusStartupInput gdiplus{};
        Gdiplus::GdiplusStartup(&startup.graphics,&gdiplus,nullptr);
        App app;
        app.startPriority=&priority;
        for(size_t i=0;i<args.size();++i){
            if(args[i]==L"--safe-mode")app.safe=true;
            else if(args[i]==L"--keep-taskbar")app.noTaskbar=true;
            else if(args[i]==L"--settings")app.showSettings=true;
            else if(args[i]==L"--open"&&i+1<args.size())app.initialRoute=args[++i];
            else if(args[i]==L"--review-assets"&&i+1<args.size())app.reviewAssets=args[++i];
            else if(args[i]==L"--inspect-surfaces")app.inspection=true;
            else if(args[i]==L"--soft-material")app.softMaterial=true;
            else if(args[i]==L"--test-notification-connection")app.notificationProbe=true;
            else if(args[i]==L"--weather"&&i+1<args.size())app.testCity=args[++i];
            else if(args[i]==L"--exercise-capsule")app.exercise=true;
            else if(args[i]==L"--trace-capsule")app.traceCapsule=true;
            else if(args[i]==L"--video"&&i+1<args.size())app.testVideo=args[++i];
            else if(args[i]==update::healthOption&&i+1<args.size())app.healthToken=args[++i];
            else if(args[i]==L"--game-executable"&&i+1<args.size())app.gameRule=args[++i];
        }
        std::wstring_view settingsProblem;
        app.cfg=Config::load(app.safe,&settingsProblem,&app.settingsSave.unread);
        app.settingsDamaged=!settingsProblem.empty();
        if(!app.reviewAssets.empty()){
            app.cfg.gallery.clear();app.cfg.wallpaperHistory.clear();app.cfg.video.clear();app.cfg.image.clear();
            app.cfg.notificationAccess=false;app.cfg.persistNotices=false;app.noTaskbar=true;
            std::error_code error;
            for(const auto& file:fs::directory_iterator(app.reviewAssets,error)){
                if(file.is_regular_file(error)&&!error&&(isVideo(file.path().wstring())||equal(file.path().extension().wstring(),L".png")))
                    app.cfg.gallery.push_back(file.path().wstring());
                if(app.cfg.gallery.size()==12)break;
            }
            app.cfg.wallpaperHistory=app.cfg.gallery;
        }
        if(app.softMaterial)app.cfg.glass=false;
        if(!app.testCity.empty()){app.cfg.city=app.testCity;app.cfg.weatherBar=true;}
        if(!app.safe&&!app.exercise&&!app.inspection&&app.healthToken.empty()&&app.reviewAssets.empty()&&
            app.testVideo.empty()&&app.testCity.empty()&&app.gameRule.empty()&&!app.notificationProbe){
            const auto folder=dataPath();
            const auto missing=[](const fs::path& file){
                if(GetFileAttributesW(file.c_str())!=INVALID_FILE_ATTRIBUTES)return false;
                const auto error=GetLastError();
                return error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND;
            };
            if(!folder.empty()&&missing(folder/L"settings.json")&&missing(folder/L"settings.json.bak")&&!app.settingsDamaged){
                app.firstRunSetup=true;
                app.cfg.hideTaskbar=false;
                app.cfg.reserveTop=false;
            }
        }
        return startup.result=app.run();
    }catch(const winrt::hresult_error& error){log(L"Fatal startup error "+errorHex(error.code()));}
    catch(...){log(L"Fatal startup error");}
    restoreTaskbar();
    return 1;
}
