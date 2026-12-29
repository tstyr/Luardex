#include "app/app.h"

namespace dx {
void App::refreshWallpaperTint() {
    if(!cfg.wallAccent||!thumbs)return;
    auto sample=cfg.video.empty()?cfg.image:cfg.video;
    if(sample.empty()){
        ComPtr<IDesktopWallpaper> desktop;
        if(SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop)))){
            PWSTR path{};
            if(SUCCEEDED(desktop->GetWallpaper(nullptr,&path))&&path)sample=path;
            CoTaskMemFree(path);
        }
    }
    if(wallpaperSample==sample&&wallpaperTint!=CLR_INVALID)return;
    wallpaperSample=std::move(sample);
    const auto tinted=thumbs->tint(wallpaperSample);
    if(tinted!=wallpaperTint){wallpaperTint=tinted;material();}
}

void App::videoClosed() {
    KillTimer(bar,frameTimer);
    if(!wallpaper->deviceLost())return;
    // The periodic check opens it again on the device that comes back.
    if(videoLosses.reopen(ticks()))videoRetries=3;
    else log(L"Wallpaper stays closed; the GPU device was lost too often");
}

void App::startVideo(const std::wstring& path) {
    if (!wallpaper) return;
    video=path; // From here on not path: it may be firstVideo.
    const bool first=!firstVideo.empty();
    firstVideo.clear();
    KillTimer(bar,frameTimer);
    if (video.empty()) {wallpaper->close();status=L"静止画を表示中";}
    else if (wallpaper->open(video,screen.rcMonitor)) status=L"動画を準備中";
    else status=wallpaper->status();
    if(panel==Panel::wallpaper)InvalidateRect(dropdown,nullptr,FALSE);
    if(first&&initialized)reportHealth(); // Withheld until the video of the start was tried.
}

void App::openFirstVideo() {
    const auto begun=ticks();
    startVideo(firstVideo);
    log(L"Video of the start opened in "+std::to_wstring(ticks()-begun)+L" ms");
    videoRetries=wallpaper->active()?0:3; // The desktop may not be ready yet, right after a sign-in.
}

void App::addWallpaper(HWND owner) {
    auto path=selectFile(owner,L"壁紙\0*.jpg;*.jpeg;*.png;*.bmp;*.mp4;*.webm;*.mkv;*.mov;*.wmv;*.m4v;*.avi\0すべて\0*.*\0");
    if (!path.empty()) applyWallpaper(path,owner,true);
}

void App::applyWallpaper(const std::wstring& chosen,HWND owner,bool adding) {
    if (chosen.empty()) return;
    const auto path=chosen; // chosen may be an element of a list that changes below.
    std::wstring error;
    if (isVideo(path)) {
        startVideo(path);
        if (wallpaper&&wallpaper->active()) {cfg.video=path;refreshWallpaperTint();}
        else {
            error=wallpaper?status:L"動画壁紙を開始できませんでした。";
            // The one that was playing goes on: a file that has gone must not cost it.
            if (wallpaper&&!cfg.video.empty()&&cfg.video!=path) startVideo(cfg.video);
            const bool back=wallpaper&&wallpaper->active();
            if (!back) video.clear();
            if (!back&&!cfg.video.empty()) {
                cfg.video.clear();refreshWallpaperTint();
                settingsChanged();
            }
        }
    } else {
        const auto hr=wallpaper?wallpaper->staticImage(path,monitor,animationsEnabled()&&!safe&&!full):E_UNEXPECTED;
        if (FAILED(hr)) {
            error=L"静止画を適用できませんでした。 "+errorHex(hr);
            status=error;
            if(panel==Panel::wallpaper)InvalidateRect(dropdown,nullptr,FALSE);
        } else {
            cfg.image=wallpaperNow=path;cfg.video.clear();startVideo({});refreshWallpaperTint();
            if(wallpaper&&wallpaper->fading()){
                scheduleFrame();
                if(!frameArmed)wallpaper->cancelFade();
            }
        }
    }
    if (adding||error.empty()) {
        keepInGallery(cfg.gallery,cfg.favorites,path,adding);
        if (error.empty()) rememberWallpaper(cfg.wallpaperHistory,path);
        settingsChanged();
        refreshWallpapers(true);
        if (tool&&toolType==Tool::settings&&page==4) {
            if (adding) {
                const auto favorite=[&](const auto& item) {
                    return std::find(cfg.favorites.begin(),cfg.favorites.end(),item)!=cfg.favorites.end();
                };
                const auto position=favorite(path)?0:std::count_if(cfg.gallery.begin(),cfg.gallery.end(),favorite);
                galleryPage=static_cast<int>(position/galleryPageSize);
                galleryChoice=static_cast<int>(position%galleryPageSize);
                galleryDisplayed.clear(); // So that galleryGrid keeps this place rather than the old selection.
            }
            buildTool();
        }
    }
    wallpaperNote=error;
    if (error.empty()) stoppedVideo.clear();
    showWallpaper();
    if (!error.empty()) {
        log(L"Wallpaper "+error);
        if (adding) error=L"ギャラリーに追加しました。\n"+error;
        if (owner!=dropdown) MessageBoxW(owner,error.c_str(),L"壁紙",MB_OK|MB_ICONWARNING);
    }
}

void App::policy() {
    auto active=GetForegroundWindow();
    const bool foregroundFull=tracker.fullscreen(active);
    const auto activeMonitor=MonitorFromWindow(active,MONITOR_DEFAULTTONULL);
    // Focus on another monitor leaves a full-screen window on the primary one as it was.
    if(foregroundFull&&activeMonitor==monitor)fullscreenWindow=active;
    else if(activeMonitor==monitor||!tracker.fullscreen(fullscreenWindow)||
        MonitorFromWindow(fullscreenWindow,MONITOR_DEFAULTTONULL)!=monitor)fullscreenWindow=nullptr;
    // A window on another virtual desktop is still "visible", but no longer on screen.
    else if(int cloaked{};SUCCEEDED(DwmGetWindowAttribute(fullscreenWindow,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)
        fullscreenWindow=nullptr;
    const bool monitorFull=fullscreenWindow!=nullptr;
    const bool suppress=monitorFull||locked||screenOff||sleeping;
    if (full!=suppress) {
        full=suppress;
        ShowWindow(bar,full?SW_HIDE:SW_SHOWNOACTIVATE);
        if(full){hoverTray(nullptr);barSurface.hide();dockSurface.hide();setPanel(Panel::closed);}
        else syncSurface(bar);
        if (full) closePreview();
        updateSpectrumActivity();
        refreshDockVisibility();
        syncDeskWidgets(); // A plugin draws nothing while its widget is covered or the session cannot show it.
    }
    if (!wallpaper||!wallpaper->loaded()) return;
    const bool game=foregroundFull&&knownGame(active,gameRule.empty()?cfg.game:gameRule,cfg.keepPlaying);
    const bool covered=monitorFull||(IsZoomed(active)&&MonitorFromWindow(active,MONITOR_DEFAULTTONULL)==monitor);
    const bool pause=locked||screenOff||sleeping||game||(cfg.saver&&covered);
    const bool wasPaused=wallpaper->paused();
    wallpaper->updatePolicy(pause,ticks());
    if (wallpaper->paused()) KillTimer(bar,frameTimer);
    else if (wasPaused) SetTimer(bar,frameTimer,15,nullptr);
}
} // namespace dx
