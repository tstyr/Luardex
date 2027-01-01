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
    if(wallpaper->refused()){
        const auto before=videoTrial.refused();
        if(!before){showWallpaper();return;} // It has played before: the file or its drive may come back.
        const auto reason=wallpaper->status();
        if(!holdsPath(unplayableVideos,cfg.video))unplayableVideos.push_back(cfg.video);
        cfg.video=*before;
        startVideo(cfg.video); // Kept when it cannot be opened now, as at the start: its drive may come back.
        refreshWallpaperTint();
        log(L"Wallpaper choice taken back");
        settingsChanged();
        // The panel tells it, at once or when it is opened next. Nothing is opened from here: this runs inside the
        // message of the video, and a dialog, a menu or another panel may be in use.
        wallpaperNote=reason;
        wallpaperNoteWaits=panel!=Panel::wallpaper;
        showWallpaper();
        return;
    }
    showWallpaper();
    if(!wallpaper->deviceLost())return;
    // The periodic check opens it again on the device that comes back.
    if(videoLosses.reopen(ticks()))videoRetries=3;
    else log(L"Wallpaper stays closed; the GPU device was lost too often");
}

void App::endVideoTrial() {
    const auto before=videoTrial.interrupted();
    if(!before)return;
    cfg.video=*before;
    settingsChanged();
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
    showWallpaper(); // Its button tells whether a video plays.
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
        if (wallpaper&&wallpaper->active()) {videoTrial.begin(path,cfg.video);cfg.video=path;refreshWallpaperTint();}
        else {
            error=wallpaper?status:L"動画壁紙を開始できませんでした。";
            // The one that was playing goes on: a file that has gone must not cost it.
            if (wallpaper&&!cfg.video.empty()&&cfg.video!=path) startVideo(cfg.video);
            const bool back=wallpaper&&wallpaper->active();
            std::error_code missing;
            // Only where it is the file: without a player nothing opens, and that may pass.
            if ((back||!fs::exists(path,missing))&&!holdsPath(unplayableVideos,path)) unplayableVideos.push_back(path);
            // cfg.video stays: when its drive is away now, the next start finds it again.
            if (!back) {
                endVideoTrial(); // One that nobody has seen play is not kept.
                video.clear();
                refreshWallpaperTint();
            }
        }
    } else {
        const auto hr=wallpaper?wallpaper->staticImage(path,monitor,animationsEnabled()&&!safe&&!full):E_UNEXPECTED;
        if (FAILED(hr)) {
            error=L"静止画を適用できませんでした。 "+errorHex(hr);
            status=error;
            if(panel==Panel::wallpaper)InvalidateRect(dropdown,nullptr,FALSE);
        } else {
            videoTrial.end();
            cfg.image=wallpaperNow=path;cfg.video.clear();startVideo({});refreshWallpaperTint();
            if(wallpaper&&wallpaper->fading()){
                scheduleFrame();
                if(!frameArmed)wallpaper->cancelFade();
            }
        }
    }
    if (adding||error.empty()) {
        const bool settled=error.empty()&&!videoTrial.open(); // policy() does it once a video plays.
        if (adding||settled) keepInGallery(cfg.gallery,cfg.favorites,path,adding);
        if (settled) rememberWallpaper(cfg.wallpaperHistory,path);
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
    wallpaperNoteWaits=false;
    if (error.empty()&&!videoTrial.open()) stoppedVideo.clear();
    showWallpaper();
    if (!error.empty()) {
        log(L"Wallpaper "+error);
        if (adding) error=L"ギャラリーに追加しました。\n"+error;
        if (owner!=dropdown) MessageBoxW(owner,error.c_str(),L"壁紙",MB_OK|MB_ICONWARNING);
    }
}

void App::readPowerSource() {
    const auto battery=readBattery();
    onBattery=battery.present()&&!battery.plugged;
}

void App::updateLayoutProfile(HWND foreground) {
    DWORD pid{};
    if(foreground)GetWindowThreadProcessId(foreground,&pid);
    // Opening Luardex settings to edit a rule must not deactivate that rule.
    if(pid!=GetCurrentProcessId()&&(foreground!=layoutForeground||pid!=layoutForegroundPid)){
        layoutForeground=foreground;
        layoutForegroundPid=pid;
        layoutForegroundExe.clear();
        layoutAppRead=false;
    }
    SceneInputs in;
    in.base=static_cast<LayoutMode>(cfg.layoutMode);
    if(safe)in.manual=LayoutMode::regular;
    else if(!cfg.autoScene)in.manual=in.base;
    const bool hasRules=std::any_of(cfg.layoutApps.begin(),cfg.layoutApps.end(),[](const auto& name){return !name.empty();});
    if(!in.manual&&layoutForeground&&hasRules){
        if(!layoutAppRead){
            layoutForegroundExe=filename(processPath(layoutForeground));
            layoutAppRead=true;
        }
        if(!layoutForegroundExe.empty())
            for(size_t i=0;i<cfg.layoutApps.size();++i)
                if(equal(cfg.layoutApps[i],layoutForegroundExe)){in.app=static_cast<LayoutMode>(i+1);break;}
    }
    if(!in.manual){
        // The presentation mode of Windows. Nothing tells that another program shares the screen, so that is not
        // noticed. This runs with every window event, so the answer is used for a second.
        if(!presentingRead||ticks()-presentingRead>=900){
            QUERY_USER_NOTIFICATION_STATE state{};
            presenting=SUCCEEDED(SHQueryUserNotificationState(&state))&&state==QUNS_PRESENTATION_MODE;
            presentingRead=ticks();
        }
        in.presentation=presenting;
        in.battery=onBattery||powerSaving.on();
    }
    const auto turn=scene.update(evaluateScene(in),ticks());
    if(!turn.changed())return;
    const auto next=turn.to;
    activeLayout=next;
    const auto mode=layoutProfile(next);
    if(plugins)plugins->setSceneSuspended(mode.suspendHeavyPlugins);
    ShowWindow(bar,full||mode.hideBar?SW_HIDE:SW_SHOWNOACTIVATE);
    if(mode.hideBar){hoverTray(nullptr);barSurface.hide();}
    if(mode.hideBar||(mode.quiet&&panel==Panel::fresh))setPanel(Panel::closed);
    measureBar();
    if(!mode.hideBar&&!full)syncSurface(bar);
    reserve();
    refreshDockVisibility();
    updateWidgets();
    syncDeskWidgets();
    updateSpectrumActivity();
    sceneChanged();
    if(noticePane.window){
        if(GetCapture())refreshNoticePanel=true;
        else layoutNotices();
        InvalidateRect(noticePane.window,nullptr,FALSE);
    }
}

void App::policy() {
    auto active=GetForegroundWindow();
    updateLayoutProfile(active);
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
        ShowWindow(bar,full||layoutProfile(activeLayout).hideBar?SW_HIDE:SW_SHOWNOACTIVATE);
        if(full){hoverTray(nullptr);barSurface.hide();dockSurface.hide();setPanel(Panel::closed);}
        else if(!layoutProfile(activeLayout).hideBar)syncSurface(bar);
        if (full) closePreview();
        updateSpectrumActivity();
        refreshDockVisibility();
        syncDeskWidgets(); // A plugin draws nothing while its widget is covered or the session cannot show it.
    }
    if (!wallpaper||!wallpaper->loaded()) return;
    if(videoTrial.open()){
        videoTrial.end();
        stoppedVideo.clear();
        dropPath(unplayableVideos,cfg.video);
        keepInGallery(cfg.gallery,cfg.favorites,cfg.video,false);
        rememberWallpaper(cfg.wallpaperHistory,cfg.video);
        settingsChanged();
        refreshWallpapers(true);
    }
    const bool game=foregroundFull&&knownGame(active,gameRule.empty()?cfg.game:gameRule,cfg.keepPlaying);
    const bool covered=monitorFull||(IsZoomed(active)&&MonitorFromWindow(active,MONITOR_DEFAULTTONULL)==monitor);
    const bool pause=locked||screenOff||sleeping||game||layoutProfile(activeLayout).pauseVideo||(cfg.saver&&covered);
    const bool wasPaused=wallpaper->paused();
    wallpaper->updatePolicy(pause,ticks());
    if (wallpaper->paused()) KillTimer(bar,frameTimer);
    else if (wasPaused) SetTimer(bar,frameTimer,15,nullptr);
}
} // namespace dx
