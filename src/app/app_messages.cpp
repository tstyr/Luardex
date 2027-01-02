#include "app/app.h"

namespace dx {
namespace {
// Milliseconds since Windows created this process, and those a processor spent on it. A start with much of the
// first and little of the second was waiting. None if the clock was set back since.
std::optional<std::pair<ULONGLONG,ULONGLONG>> processAge() {
    FILETIME created{},exit{},kernel{},user{},now{};
    if(!GetProcessTimes(GetCurrentProcess(),&created,&exit,&kernel,&user))return {};
    GetSystemTimePreciseAsFileTime(&now);
    const auto value=[](const FILETIME& time){return (static_cast<ULONGLONG>(time.dwHighDateTime)<<32)|time.dwLowDateTime;};
    if(value(now)<=value(created))return {};
    return std::pair{(value(now)-value(created))/10000,(value(kernel)+value(user))/10000};
}
// Milliseconds since the last key or movement of the pointer.
ULONGLONG inputRest() {
    LASTINPUTINFO last{sizeof(last)};
    return GetLastInputInfo(&last)?GetTickCount()-last.dwTime:0;
}

// Settings draws its own frame, so Windows needs to be told where its sizing border is.
LRESULT settingsResizeHit(HWND window,POINT point) {
    RECT client{};
    if(!GetClientRect(window,&client)||!PtInRect(&client,point)||IsZoomed(window))return HTCLIENT;
    const auto dpi=GetDpiForWindow(window);
    const int edge=std::max(1,MulDiv(6,dpi,96));
    const int corner=MulDiv(ui::panelRadius,dpi,96);
    if(point.y<edge){
        if(point.x<corner)return HTTOPLEFT;
        if(point.x>=client.right-corner)return HTTOPRIGHT;
        return HTTOP;
    }
    if(point.y>=client.bottom-edge){
        if(point.x<corner)return HTBOTTOMLEFT;
        if(point.x>=client.right-corner)return HTBOTTOMRIGHT;
        return HTBOTTOM;
    }
    if(point.x<edge){
        if(point.y<corner)return HTTOPLEFT;
        if(point.y>=client.bottom-corner)return HTBOTTOMLEFT;
        return HTLEFT;
    }
    if(point.x>=client.right-edge){
        if(point.y<corner)return HTTOPRIGHT;
        if(point.y>=client.bottom-corner)return HTBOTTOMRIGHT;
        return HTRIGHT;
    }
    return HTCLIENT;
}
}
void App::serviceChanged(WPARAM reason) {
    if(reason==4&&weather){
        weatherUi.forecast=weather->values();measureBar();updateWidgets();InvalidateRect(bar,nullptr,FALSE);
        sendPluginWeather();
        if(panel==Panel::weather)layoutDropdown();
        if(tool&&toolType==Tool::settings&&page==8&&!toolClosing)updateWeatherSettings();
        return;
    }
    if(!services)return;
    // Before the snapshot, so that it holds every one of them.
    const auto arrived=reason==3?services->takeArrivals():std::vector<NoticeKey>{};
    auto next=services->snapshot();
    const bool playbackChanged=next.media.playing!=snapshot.media.playing;
    const bool titleChanged=next.media.title!=snapshot.media.title;
    const bool mediaDetailsChanged=titleChanged||next.media.artist!=snapshot.media.artist||
        next.media.album!=snapshot.media.album||next.media.app!=snapshot.media.app;
    const bool timelineChanged=next.media.length!=snapshot.media.length||next.media.start!=snapshot.media.start;
    const bool cancelSeek=panel==Panel::media&&slider&&GetCapture()==slider&&
        (timelineChanged||next.media.item!=snapshot.media.item||!next.media.canSeek());
    const bool artChanged=next.media.artwork!=snapshot.media.artwork;
    // The bell's caption follows the notice count, but its badge is drawn from unread.
    if(next.unread!=snapshot.unread)InvalidateRect(barItems[5].button,nullptr,FALSE);
    snapshot=std::move(next);
    if(noticeMode(snapshot)!=NoticeMode::list){
        // A banner owns a copy of its notice, independent of the service's list.
        const bool stays=bannerOwn||(awayUi.card&&!awayUi.card->has(WelcomeLine::Kind::notices));
        if(!bannerOwn)banner={};
        bannerArrival={};
        if(requestedPanel==Panel::fresh&&!stays)setPanel(Panel::closed);
        if(panel==Panel::fresh)InvalidateRect(dropdown,nullptr,FALSE);
    }
    if(playbackChanged||mediaDetailsChanged)sendPluginMedia();
    if(const bool poll=services->wantsNotificationPolling();poll!=noticePolling){
        if(!poll)KillTimer(bar,noticeTimer);
        noticePolling=poll&&SetCoalescableTimer(bar,noticeTimer,noticePollMs,nullptr,400)!=0;
    }
    if(cancelSeek)ReleaseCapture();
    if(artChanged){
        const auto oldTint=mediaUi.albumTint;
        loadArtwork();
        viewArtworkChanged();
        if(panel==Panel::media&&oldTint!=mediaUi.albumTint)syncSurface(dropdown);
    }
    if(artChanged||playbackChanged)updateAmbientAccent();
    if(artChanged||playbackChanged||titleChanged)InvalidateRect(barItems[2].button,nullptr,FALSE);
    if(playbackChanged||titleChanged)updateSpectrumActivity();
    if(!snapshot.media.app.empty())mediaAppName(snapshot.media.app);
    if(cfg.shows(BuiltInWidget::media)&&(playbackChanged||mediaDetailsChanged||timelineChanged||artChanged||
        reason==1))updateWidgets();
    // A notice that arrives while the previous one is still shown replaces it, and counts it when it is of the same app.
    const auto idleOrFresh=[](Panel value){return value==Panel::closed||value==Panel::fresh;};
    // Those that come behind a panel or a game are counted by the bell and not shown afterwards.
    std::optional<NoticeBanner> arrival;
    if(!arrived.empty()&&!welcomeTakes(arrived)&&idleOrFresh(requestedPanel)&&idleOrFresh(panel)&&!full&&cfg.showNotifications&&!layoutProfile(activeLayout).quiet){
        const bool shown=panel==Panel::fresh&&requestedPanel==Panel::fresh;
        arrival=nextBanner(shown?std::optional(banner):std::nullopt,snapshot.notices,arrived,cfg.quietNotices);
    }
    if(arrival){
        // A recording can have begun since the last look, and the text must not be on screen even for a moment.
        if(!safe){showPrivacyShield(lookForCapture());syncWidgetShield();}
        banner=std::move(*arrival);
        bannerOwn=false;
        bannerArrival=snapshot.arrival;
        DWORD length=5;SystemParametersInfoW(SPI_GETMESSAGEDURATION,0,&length,0);
        noticeUntil=ticks()+static_cast<ULONGLONG>(std::max(5UL,length))*1000;
        if(awayUi.card){awayUi.card.reset();showFreshPanel();}
        else setPanel(Panel::fresh);
        if(panel==Panel::fresh){requestNoticeIcons({banner.notice});InvalidateRect(dropdown,nullptr,FALSE);}
    }
    if(panel==Panel::media){
        updateMediaControls();
        updateMediaProgress(timelineChanged);
        if(artChanged||mediaDetailsChanged)InvalidateRect(GetDlgItem(dropdown,detail+mediaOpenSource),nullptr,FALSE);
    }else if(panel==Panel::notice&&reason!=1){
        // Marking read or an unchanged sync only repaints; compare with what the controls actually show.
        const bool changed=noticeMode(snapshot)!=shownNoticeMode||!sameNotices(noticeRows(snapshot,history),visibleNotices);
        // Rebuilding would destroy a pressed control; tickTimer does it after the release.
        refreshNoticePanel=changed&&GetCapture();
        if(changed&&!GetCapture())updateNoticePanel();
        // What arrives in the open panel is seen there.
        if(snapshot.unread&&noticePane.window&&services){services->markRead();snapshot.unread=0;InvalidateRect(barItems[5].button,nullptr,FALSE);}
    }
    if(reason!=1||titleChanged)measureBar();
}

void App::timer(UINT_PTR id) {
    switch(id) {
    case animationTimer:animate();break;
    case screenWarmTimer:warmScreenTiles();break;
    case launcherRestTimer:restLauncherIcons();break;
    case launcherAheadTimer:loadLauncherAhead();break;
    case gridBarTimer:
        KillTimer(bar,gridBarTimer);
        fadeGridBar(0);
        break;
    case dockPreviewTimer:
        updateDockHover();
        if(dockUi.previewDue&&ticks()>=dockUi.previewDue){
            dockUi.previewDue=0;
            KillTimer(bar,dockPreviewTimer);
            showDockPreview();
        }
        break;
    case toolTimer:animateTool();break;
    case storeTimer:animateStore();break;
    case segmentTimer:animateSegments();break;
    case toggleTimer:animateToggle();break;
    case settingsSliderTimer:animateSettingsSlider();break;
    case settingsPlateTimer:animateSettingsPlate();break;
    case pluginUsageTimer:updatePluginUsage();break;
    case toolFadeTimer:animateToolFade();break;
    case dockTimer:animateDock();break;
    case trayPeekTimer:updateTrayPeek();break;
    case trayRestoreTimer:
        KillTimer(bar,trayRestoreTimer);trayRestoreSoon=false;
        retryTaskbarRestore();refreshRestoreNote();
        break;
    case trayHideCheckTimer:
        if(shellHidden&&!trayRestore.pending&&!sessionEnding){
            const bool used=taskbarInUse(true);
            trayHideWaits=!recovery.hideTuckedTaskbar(!used,false)||used;
        }else trayHideChecks=0;
        if(--trayHideChecks<=0)KillTimer(bar,trayHideCheckTimer);
        break;
    case dockSpaceTimer:updateDockSpace();break;
    case mediaTimer:if(panel==Panel::media)updateMediaProgress();break;
    case noticeTimer:if(services)services->pollNotifications(locked||full||screenOff);break;
    case spectrumTimer:refreshSpectrum();break;
    case controlTipTimer:showControlTip();break;
    case captureTimer:updatePrivacyShield();break;
    case activityTimer:KillTimer(bar,activityTimer);activityChanged();break;
    case welcomeTimer:KillTimer(bar,welcomeTimer);if(ticks()<awayUi.lateUntil)showWelcome();break;
    case trayHoverTimer:KillTimer(bar,trayHoverTimer);showTrayTip();break;
    case tickTimer:{
        settingsSave.tick(bar,cfg);
        updateImeIndicator();
        refreshOverview();
        showActivities(); // How long ago each ended.
        followVolume();
        followBattery();
        if(refreshNoticePanel&&!GetCapture()){
            refreshNoticePanel=false;
            if(panel==Panel::notice)updateNoticePanel();
        }
        if(guard){
            recovery.heartbeat();
            if(!recovery.healthy()){
                recovery.stop();guard=false;
                guardExited(shellHidden,sessionRehide,[this]{return restoreTaskbarNow();},[this]{taskbar(false);});
                log(L"Guard exited; taskbar restoration requested");
            }
        }
        if(recheckRestoredSpace())trayRestore.begin(false);
        if(trayRestore.pending){if(!trayRestoreSoon)retryTaskbarRestore();}
        else if(shellHidden){
            const bool again=trayHideWaits&&trayHideChecks<=0&&!taskbarInUse(true);
            const bool done=recovery.hideTuckedTaskbar(again);
            if(again)trayHideWaits=!done;
        }
        refreshRestoreNote();
        if(!firstVideo.empty()&&wallpaper&&wallpaper->prepared())openFirstVideo(); // Its message did not come.
        if(cfg.showMetrics||cfg.shows(BuiltInWidget::stats)||panel==Panel::monitor)metrics.sample();
        if(panel==Panel::monitor&&!dropdownVisual.motion.started)telemetry.update(true);
        // Its message did not come, or another question was open. Not from here: a question would hold up the
        // rest of the tick, and the program can end while it is open.
        if(packageWork.answered())PostMessageW(bar,pluginPackageReady,0,0);
        if(galleryWork.answered())PostMessageW(bar,pluginGalleryReady,0,0);
        refreshPluginPage();
        refreshStoreWindow();
        if(desktopMoved)settleDesktop();
        // Not under a held button or a word still being composed: both would be cut off.
        if(launcherUi.moved&&!GetCapture()&&!composingLauncherText(find)){launcherUi.moved=false;fitLauncher();}
        if(std::any_of(cfg.widgets.begin(),cfg.widgets.end(),[](const auto& each){return each.shown;})&&widgets.needsTick())updateWidgets();
        auto currentClock=clockText();
        const auto secondaryVisible=cfg.showMetrics&&std::find(cfg.modules.begin(),cfg.modules.end(),4)!=cfg.modules.end();
        const bool minuteChanged=clock!=currentClock;
        if(minuteChanged)updateCalendarClocks();
        followSceneClock();
        if(secondaryVisible||minuteChanged||panel==Panel::monitor)measureBar();
        if(panel==Panel::calendar&&minuteChanged)InvalidateRect(dropdown,nullptr,FALSE);
        if(noticePane.window&&minuteChanged&&!GetCapture()){layoutNotices();InvalidateRect(noticePane.window,nullptr,FALSE);} // How long ago.
        if(panel==Panel::monitor)InvalidateRect(dropdown,nullptr,FALSE);
        policy();
        updateSpectrumActivity();
        retryDockIcons();
        if(panel==Panel::fresh&&ticks()>=noticeUntil){
            POINT cursor{};GetCursorPos(&cursor);
            if(!overDropdown(cursor))setPanel(Panel::closed);
        }
        static unsigned counter{};
        if(++counter%5==0){
            reconnect();refreshWindows();checkDockIconFiles();sendPluginApps();
            // At rest only a change of the windows leads to a look. Not every program that records has one.
            if(liveUi.privacy.detected||noticePane.window||panel==Panel::fresh)updatePrivacyShield();
            // A hide can fail while the guard is slow to start or a new taskbar is not visible yet. A shown
            // tray that was asked for, or a session end, is left alone.
            if(cfg.hideTaskbar&&(!shellHidden||trayRestore.hideAfter)&&!temporaryTray&&!sessionRehide&&!sessionEnding&&!trayUi.peek.active()&&
                hideFailures>0&&hideFailures<4)taskbar(true);
            if(videoRetries>0&&wallpaper&&!video.empty()&&!wallpaper->active()){
                --videoRetries;
                auto path=video;startVideo(path);
            }else videoRetries=0;
            if(services)services->checkPermission();
            if(weather&&(cfg.weatherBar||cfg.shows(BuiltInWidget::weather)))weather->update(cfg.city);
        }
        break;
    }
    case refreshTimer:
        if(!dropdownVisual.motion.started){KillTimer(bar,refreshTimer);refreshDelay.done();refreshWindows();sendPluginApps();updatePrivacyShield();}
        break;
    case edgeTimer:{
        POINT mouse{};GetCursorPos(&mouse);
        const auto now=ticks();
        const int edge=dockEdge();
        RECT dockInteraction=dockRect;
        dockInteraction.bottom=std::max<LONG>(edge,dockRect.bottom);
        const bool inside=dockUi.shown&&PtInRect(&dockInteraction,mouse);
        if(dockUi.shown&&PtInRect(&dockRect,mouse))dockUi.visibleUntil=0;
        const bool atEdge=(mouse.y>=edge-p(3)&&mouse.y<edge&&mouse.x>=dockRect.left&&mouse.x<dockRect.right)||
            PtInRect(&dockIndicatorBounds,mouse);
        const bool interacting=inside||atEdge||dockUi.menuOpen||dockUi.dragActive||overDockPreview(mouse)||
            (tool&&toolType==Tool::apps)||
            pressingDockPreview();
        if(interacting)dockUi.insideAt=now;
        if(atEdge&&dockUi.overlap&&!dockAlways()&&!full&&!layoutProfile(activeLayout).hideDock){
            // The pointer rests here since the last input, which the slower look may have missed.
            if(!dockUi.edgeSince)dockUi.edgeSince=now-std::min(inputRest(),dockEdgeHold);
            if(now-dockUi.edgeSince>=dockEdgeHold&&!dockUi.forced){dockUi.forced=true;dockUi.insideAt=now;refreshDockVisibility();}
        }else dockUi.edgeSince=0;
        if(dockUi.forced&&!interacting&&dockPeekExpired(now,dockUi.insideAt,dockUi.visibleUntil)){
            dockUi.forced=false;refreshDockVisibility();
        }
        if(requestedPanel!=Panel::closed&&requestedPanel!=Panel::fresh){
            const auto front=GetForegroundWindow();
            DWORD owner{};
            if(front)GetWindowThreadProcessId(front,&owner);
            if(front==dropdown)panelActivated=true;
            // A click can be shorter than the polling interval (a touchpad tap), so losing the foreground
            // to another program also counts. A tray icon's menu takes it while its panel has to stay.
            const bool left=panelActivated&&panel!=Panel::tray&&front&&owner!=GetCurrentProcessId();
            // Any button: these are the physical ones, which the user may have swapped.
            const bool pressed=(GetAsyncKeyState(VK_LBUTTON)|GetAsyncKeyState(VK_RBUTTON)|GetAsyncKeyState(VK_MBUTTON))&0x8000;
            GUITHREADINFO gui{sizeof(gui)};
            const bool menu=GetGUIThreadInfo(GetCurrentThreadId(),&gui)&&(gui.flags&GUI_INMENUMODE);
            if(now>dismissAfter&&(left||pressed)&&!menu&&!GetCapture()){
                RECT bounds{};GetWindowRect(bar,&bounds);
                if((left||!PtInRect(&bounds,mouse)&&!overDropdown(mouse)&&!pressedInputMethod(mouse))&&IsWindowEnabled(dropdown))
                    setPanel(Panel::closed);
            }
        }
        const bool watching=panel!=Panel::closed||requestedPanel!=Panel::closed||dockUi.forced||dockUi.edgeSince;
        const auto pace=dockEdgeInterval(watching,inputRest());
        if(dockUi.edgePace&&pace!=dockUi.edgePace)SetTimer(bar,edgeTimer,dockUi.edgePace=pace,nullptr);
        break;
    }
    case updateTimer:pollUpdater();break;
    case updateStartTimer:KillTimer(bar,updateStartTimer);checkForUpdatesQuietly();break;
    case updateNoticeTimer:removeUpdateNotice();break;
    case saveTimer:settingsSave.timer(bar,cfg);break;
    case frameTimer:
        if(wallpaper){
            wallpaper->render();
            // Rendering closes the player when the GPU device is lost; no video event follows.
            if(!wallpaper->active()){status=wallpaper->status();videoClosed();showWallpaper();}
        }
        break;
    case searchTimer:{
        KillTimer(bar,searchTimer);
        if(!tool||!find)break;
        if(toolType!=Tool::settings){fillResults();break;}
        auto query=windowText(find);
        if(query.empty())break;
        for(size_t i=0;i<static_cast<size_t>(settingsPageCount());++i)
            if(matchesSearch(pages[i],query)||(cfg.englishInterface&&matchesSearch(uiText(pages[i]),query))){
            if(page!=static_cast<int>(i)){
                page=static_cast<int>(i);buildTool();
                // The box stays while pages change. Only one that was made again gets the query back.
                if(find&&windowText(find)!=query){
                    SetWindowTextW(find,query.c_str());
                    SendMessageW(find,EM_SETSEL,query.size(),query.size());
                }
            }
            break;
        }
        break;
    }
    case searchAskTimer:KillTimer(bar,searchAskTimer);askSearchSources();break;
    case exerciseTimer:
        ++scenarioStep;
        if(scenarioStep==1){setPanel(Panel::wallpaper);log(L"Exercise selected wallpaper");}
        if(scenarioStep==2){setPanel(Panel::control);log(L"Exercise interrupted capsule expansion");}
        if(scenarioStep==3)setPanel(Panel::closed);
        if(scenarioStep==5){setPanel(Panel::monitor);log(L"Exercise selected live metrics");}
        if(scenarioStep==10){setPanel(Panel::closed);KillTimer(bar,exerciseTimer);}
        break;
    }
}

LRESULT CALLBACK App::callback(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE){
        auto ptr=reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(ptr));
    }
    auto self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    return self?self->handle(hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}

LRESULT App::handlePaint(HWND hwnd) {
    PAINTSTRUCT drawing{};HDC dc=BeginPaint(hwnd,&drawing);RECT rect{};GetClientRect(hwnd,&rect);
    if(hwnd==bar||hwnd==dropdown){
        auto* trace=hwnd==bar?capsuleTrace.get():dropdownTrace.get();
        auto* sample=trace?trace->currentFrame():nullptr;
        const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
        if(hwnd==bar)drawBar(dc,rect);
        else{
            const int offset=dropdownVisual.contentOffset;
            bufferedPaint(dc,offset?rect:drawing.rcPaint,[&](HDC output){
                drawDropdown(output,rect,output==dc?0:offset);
            });
        }
        if(sample)sample->paintMs+=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
    }
    if(hwnd==dock)drawDock(dc,rect);
    if(hwnd==dockIndicator){
        const auto& colors=palette();
        ui::fill(dc,rect,contrast?GetSysColor(COLOR_WINDOWTEXT):ui::mix(colors.quiet,colors.accent,.20));
    }
    if(hwnd==tool)bufferedPaint(dc,drawing.rcPaint,[&](HDC output){drawTool(output,rect);});
    if(hwnd==storeWindow)bufferedPaint(dc,drawing.rcPaint,[&](HDC output){drawStoreWindow(output,rect);});
    if(hwnd==launcherUi.gridViewport){
        paintLauncherUnder(dc,hwnd,rect);
        if(!launcherUi.gridSections.empty())drawGridLetters(dc,drawing.rcPaint);
        else if(launcherUi.gridMatches.empty()){
            const auto message=!indexReady?L"アプリを読み込んでいます…":
                !launcherUi.gridFolders.empty()?L"このフォルダーにアプリはありません":
                launcherUi.gridFilter==launcher::Filter::all&&launcherUi.gridOrder==launcher::Order::name&&
                !(cfg.launcherPinned&&cfg.launcherFrequent&&cfg.launcherRecent&&cfg.launcherAll)?
                L"設定の「ランチャー」で表示する区分を選べます":launcherUi.gridFilter==launcher::Filter::favorites?
                L"アプリの右クリックからお気に入りに追加できます":launcherUi.gridFilter==launcher::Filter::recent?
                L"最近使ったアプリはありません":L"表示する項目はありません";
            ui::label(dc,message,rect,launcherFont(font),launcherScreen()?palette().text:palette().quiet,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        }
    }
    if(hwnd==dockTip.window||hwnd==trayTip.window)bufferedPaint(dc,drawing.rcPaint,[&](HDC output){
        const auto& tip=hwnd==trayTip.window?trayTip:dockTip;
        ui::fill(output,rect,tip.glass?paintKey:materialFor(true).tone);
        const int bottom=tip.lines[1].empty()?rect.bottom:p(tooltipHeight);
        for(size_t i=0;i<tip.lines.size();++i){
            if(tip.lines[i].empty())continue;
            const int offset=i==0?0:p(19);
            ui::label(output,tip.lines[i],{p(12),offset,rect.right-p(12),bottom+offset},smallFont,palette().text,
                DT_VCENTER|DT_CENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        }
    });
    if(hwnd==previewImage)ui::fill(dc,rect,materialFor(true).tone);
    if(hwnd==preview){
        const auto material=materialFor(true);
        ui::fill(dc,rect,material.tone);
        const auto& colors = palette();
        ui::card(dc, rect, p(cardCorner()), CLR_INVALID, colors.line);
    }
    EndPaint(hwnd,&drawing);return 0;
}

// The rows of a SurfaceMenu. launcher: in the sizes of the launcher, which may stand on another display.
void App::measureMenuItem(MEASUREITEMSTRUCT& item,bool launcher) const {
    const auto& entry=*reinterpret_cast<const SurfaceMenu::Entry*>(item.itemData);
    const auto size=[&](int value){return launcher?lp(value):p(value);};
    using Kind=SurfaceMenu::Entry::Kind;
    if(entry.kind==Kind::rule){item.itemWidth=0;item.itemHeight=size(9);return;}
    const auto face=launcher?launcherFont(entry.kind==Kind::heading?smallFont:font):entry.kind==Kind::heading?smallFont:font;
    item.itemWidth=std::clamp(ui::textWidth(entry.title,face)+size(56),size(150),size(330));
    item.itemHeight=size(entry.kind==Kind::heading?26:32);
}

// Windows draws the frame around the rows: square, and grey in every theme. This gives the window of the menu the
// corners and the edge of the other surfaces of the app. In high contrast it stays as it is.
static void dressMenu(HDC dc,COLORREF face,COLORREF edge) {
    const auto window=WindowFromDC(dc); // None while the menu is drawn into a picture, to fade in.
    wchar_t name[16]{};
    if(!window||!GetClassNameW(window,name,static_cast<int>(std::size(name)))||wcscmp(name,L"#32768")!=0)return;
    const auto corners=DWMWCP_ROUND;
    DwmSetWindowAttribute(window,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
    DwmSetWindowAttribute(window,DWMWA_BORDER_COLOR,&edge,sizeof(edge));
    RECT area{},inside{};
    if(!GetWindowRect(window,&area)||!GetClientRect(window,&inside))return;
    MapWindowPoints(window,nullptr,reinterpret_cast<POINT*>(&inside),2);
    OffsetRect(&inside,-area.left,-area.top);
    OffsetRect(&area,-area.left,-area.top);
    const auto frame=GetWindowDC(window);
    if(!frame)return;
    ExcludeClipRect(frame,inside.left,inside.top,inside.right,inside.bottom);
    ui::fill(frame,area,face);
    ReleaseDC(window,frame);
}

void App::drawMenuItem(const DRAWITEMSTRUCT& item,bool launcher) const {
    const auto& entry=*reinterpret_cast<const SurfaceMenu::Entry*>(item.itemData);
    const auto size=[&](int value){return launcher?lp(value):p(value);};
    const auto& c=palette();
    auto area=item.rcItem;
    if(!highContrast())dressMenu(item.hDC,c.card,ui::mix(c.card,c.text,.14));
    ui::fill(item.hDC,area,c.card);
    using Kind=SurfaceMenu::Entry::Kind;
    if(entry.kind==Kind::rule){
        const int middle=(area.top+area.bottom)/2;
        ui::fill(item.hDC,{area.left+size(14),middle,area.right-size(14),middle+1},c.line);
    }else{
        const bool caption=entry.kind==Kind::heading,disabled=(item.itemState&(ODS_DISABLED|ODS_GRAYED))!=0;
        InflateRect(&area,-size(4),-size(1));
        // The arrow keys stop at a heading too, as they do in every menu: it says so, more quietly.
        if(item.itemState&ODS_SELECTED)
            ui::card(item.hDC,area,size(ui::controlRadius),caption?ui::mix(c.card,c.hover,.5):c.hover,highContrast()?c.focus:CLR_INVALID);
        const int mark=size(13);
        if(entry.chosen)ui::icon(item.hDC,Glyph::check,symbolAt(area.right-size(10)-mark,area.top+(height(area)-mark)/2,mark),c.accent);
        area.left+=size(10);area.right-=size(10)+(entry.chosen?mark+size(6):0);
        const auto face=caption?smallFont:font;
        // The colours of high contrast have no quieter text of their own; what cannot be chosen has one in Windows.
        const auto ink=!disabled?c.text:highContrast()&&!caption?GetSysColor(COLOR_GRAYTEXT):c.quiet;
        surfaceText(item.hDC,entry.title,area,launcher?launcherFont(face):face,ink);
    }
    // Windows would draw the arrow of a submenu or its own mark over this otherwise.
    ExcludeClipRect(item.hDC,item.rcItem.left,item.rcItem.top,item.rcItem.right,item.rcItem.bottom);
}

std::optional<LRESULT> App::handleDrawItem(HWND hwnd, LPARAM l) {
    if(l){
        const auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if(item.CtlType==ODT_MENU){
            if((hwnd!=dock&&hwnd!=tool)||!item.itemData)return std::nullopt;
            drawMenuItem(item,hwnd==tool);
        }else if(item.CtlType==ODT_LISTBOX){
            if(hwnd==tool&&toolType!=Tool::settings&&item.hwndItem==toolList){
                bufferedPaint(item.hDC,item.rcItem,[&](HDC output){
                    auto frame=item;
                    frame.hDC=output;
                    drawSearchRow(frame);
                });
            }else if(hwnd==tool){
                bufferedPaint(item.hDC,item.rcItem,[&](HDC output){
                    auto row=item;
                    row.hDC=output;
                    drawList(row,hwnd);
                });
            }else drawList(item,hwnd);
        }else if(hwnd==launcherUi.gridViewport&&toolType==Tool::apps){
            if(item.CtlID<gridItemId)drawGridHeading(item);
            else paintGridTile(item);
        }else if(hwnd==tool&&launcherScreen()&&item.CtlID>=gridDotId&&item.CtlID<gridDotId+launcher::dotLimit){
            drawGridDot(item);
        }else{
            auto* trace=hwnd==bar?capsuleTrace.get():hwnd==dropdown?dropdownTrace.get():nullptr;
            auto* sample=trace?trace->currentFrame():nullptr;
            const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
            bufferedPaint(item.hDC,item.rcItem,[&](HDC output){
                auto frame=item;
                frame.hDC=output;
                drawButton(frame,hwnd);
            });
            if(sample)sample->paintMs+=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
        }
        return TRUE;
    }
    return std::nullopt;
}

std::optional<LRESULT> App::handleCommand(HWND hwnd, WPARAM w, LPARAM l) {
    int id=LOWORD(w),event=HIWORD(w);
    if(hwnd==tool&&toolType==Tool::settings&&toolClosing)return 0; // Only its picture is still there.
    if(hwnd==tool&&toolType==Tool::settings&&(event==EN_SETFOCUS||event==EN_KILLFOCUS)&&l){
        const auto edit=reinterpret_cast<HWND>(l);
        const auto frame=settingsEditFrame(edit);
        InvalidateRect(GetParent(edit),&frame,FALSE);
        if(edit==find)InvalidateRect(edit,nullptr,FALSE);
    }
    if(hwnd==bar&&id>0&&id<=9){if(event==BN_CLICKED)mainCommand(id);return 0;}
    if(hwnd==bar&&id>=pluginButtonBase&&id<pluginButtonBase+pluginBarSlots){
        if(event==BN_CLICKED)pressPlugin(id-pluginButtonBase);
        return 0;
    }
    if(hwnd==bar&&id>=trayButtonBase&&id<=trayButtonBase+trayIconSlots){
        if(event==BN_CLICKED)trayBarCommand(id-trayButtonBase);
        return 0;
    }
    if(hwnd==dropdown&&id>=detail&&id<nav){
        if((id<detail+40&&buttonPressed(event))||id>=detail+40)panelCommand(id-detail,event);
        return 0;
    }
    if (preview && hwnd == preview) {
        if (event == BN_CLICKED && l) dockPreviewCommand(reinterpret_cast<HWND>(l));
        return 0;
    }
    if(hwnd==dock&&id>=dockId){
        // The launcher button toggles, so a quick second press counts. On an app it would start the app twice.
        if(event==BN_CLICKED||(id==dockId&&buttonPressed(event)))selectDock(id-dockId);
        return 0;
    }
    if(hwnd==launcherUi.gridViewport&&toolType==Tool::apps&&id>=gridSectionId&&id<gridSectionId+launcher::sectionKinds){
        if(event==BN_SETFOCUS)revealGridHeading(id-gridSectionId);
        else if(buttonPressed(event))toggleGridSection(id-gridSectionId);
        return 0;
    }
    if(hwnd==launcherUi.gridViewport&&toolType==Tool::apps&&id>=gridItemId){
        if(event==BN_CLICKED)openGridItem(static_cast<size_t>(id-gridItemId));
        return 0;
    }
    if(hwnd==tool&&launcherScreen()&&id>=gridDotId&&id<gridDotId+launcher::dotLimit){
        if(buttonPressed(event))pressGridDot(id-gridDotId);
        return 0;
    }
    if(hwnd==tool&&toolType!=Tool::settings){
        if((id==gridBackId||id==gridClearId||id==gridOptionsId||id==gridModeId)&&buttonPressed(event)){
            launcherCommand(id);
            return 0;
        }
        if(id==setting+90&&(event==EN_SETFOCUS||event==EN_KILLFOCUS)){
            const auto field=launcherChrome().field;
            InvalidateRect(hwnd,&field,FALSE);
        }
    }
    if(hwnd==bar&&id>=liveButtonBase&&id<liveButtonBase+livePills){
        if(event==BN_CLICKED){pressLive(id-liveButtonBase);syncWidgetShield();}
        return 0;
    }
    if(hwnd==bar&&id==debugButtonId){
        if(event==BN_CLICKED)openDebugPage();
        return 0;
    }
    if(hwnd==tool&&toolType==Tool::settings&&id>=nav&&id<nav+settingsPageCount()){
        // Rebuilding the controls also sends button focus notifications.
        if(event==BN_CLICKED){
            page=id-nav;
            buildTool();
        }
        return 0;
    }
    if(hwnd==tool&&id>=setting){settingsCommand(id-setting,event);return 0;}
    return std::nullopt;
}

std::optional<LRESULT> App::handleHorizontalScroll(HWND hwnd, WPARAM w, LPARAM l) {
    if(hwnd==tool&&l){
        auto control=reinterpret_cast<HWND>(l);
        const int id=GetDlgCtrlID(control)-setting;
        if(page==launcherPage&&id>=launcherIconSetting&&id<=launcherSpeedSetting){
            const auto value=static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));
            const auto text=std::to_wstring(value)+(id==launcherSpeedSetting?L"%":L" DIP");
            SetDlgItemTextW(settingsBody.window,setting+id+10,text.c_str());
            if(LOWORD(w)!=TB_THUMBTRACK){
                if(id==launcherIconSetting)cfg.launcherIcon=value;
                if(id==launcherWidthSetting)cfg.launcherWidth=value;
                if(id==launcherHeightSetting)cfg.launcherHeight=value;
                if(id==launcherSpeedSetting)cfg.launcherSpeed=value;
                settingsChanged();
            }
            return 0;
        }
        if(id>=60&&id<=62){
            const int value=static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));
            const auto text=std::to_wstring(value)+(id==62?L"%":L" DIP");
            SetDlgItemTextW(settingsBody.window,setting+id+10,text.c_str());
            if(LOWORD(w)!=TB_THUMBTRACK){
                if(id==60)cfg.corner=value;
                if(id==61)cfg.spacing=value;
                if(id==62)cfg.surfaceOpacity=value;
                settingsChanged();
                // layoutBar() and layoutDropdown() skip the backing when the geometry is unchanged,
                // as for an opacity or corner change.
                measureBar();layoutBar();syncSurface(bar);layoutDropdown();syncSurface(dropdown);layoutDock();
            }
            return 0;
        }
    }
    if(hwnd==dropdown&&l){
        auto ctrl=reinterpret_cast<HWND>(l);
        const int id=GetDlgCtrlID(ctrl);
        const auto code=LOWORD(w);
        if(panel==Panel::media&&ctrl==slider){
            if(GetCapture()!=slider&&seekRequested(code))commitMediaSeek();
        }else if(code==TB_ENDTRACK||code==TB_THUMBPOSITION){
            if(id==detail+31||id==detail+33)audioChanged(ctrl);
        }
        if(code==TB_THUMBTRACK&&(id==detail+31||id==detail+33))InvalidateRect(dropdown,nullptr,FALSE);
        return 0;
    }
    return std::nullopt;
}

std::optional<LRESULT> App::handleContextMenu(HWND hwnd, WPARAM w, LPARAM l) {
    if(trayContextMenu(hwnd,reinterpret_cast<HWND>(w),l))return 0;
    if((hwnd==launcherUi.gridViewport||hwnd==tool)&&toolType!=Tool::settings&&
        contextLauncher(reinterpret_cast<HWND>(w),{GET_X_LPARAM(l),GET_Y_LPARAM(l)}))return 0;
    if(hwnd==bar||hwnd==dropdown||hwnd==dock){
        if(hwnd!=dock){
            const auto menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,1,uiText(L"設定").c_str());
            // The pill is there only while there is something to hide or to undo.
            if(!safe)AppendMenuW(menu,MF_STRING|(liveUi.privacy.active()?MF_CHECKED:0u),4,uiText(L"プライバシーシールド").c_str());
            AppendMenuW(menu,MF_STRING,2,uiText(L"標準タスクバーを一時表示").c_str());
            AppendMenuW(menu,MF_STRING,3,uiText(L"終了").c_str());
            // An open panel owns its menu and so keeps keyboard focus. The notification popup takes no focus
            // and may time out under the menu, so the bar owns that one.
            const auto owner=hwnd==dropdown&&panel!=Panel::fresh?dropdown:bar;
            POINT cursor{};GetCursorPos(&cursor);SetForegroundWindow(owner);
            UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,cursor.x,cursor.y,0,owner,nullptr);
            DestroyMenu(menu);
            if(choice==1)showTool(Tool::settings);
            if(choice==2)taskbar(false,true);
            if(choice==3)PostMessageW(bar,WM_CLOSE,0,0);
            if(choice==4){togglePrivacyShield();syncWidgetShield();}
        }else contextDock(std::max(0,GetDlgCtrlID(reinterpret_cast<HWND>(w))-dockId));
        return 0;
    }
    return std::nullopt;
}

LRESULT App::handle(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_GETOBJECT)return answerAutomation(hwnd,w,l).value_or(0);
    if(hwnd==settingsBody.window)return settingsPaneMessage(settingsBody,msg,w,l);
    if(hwnd==settingsNav.window)return settingsPaneMessage(settingsNav,msg,w,l);
    if(hwnd==storeBody.window)return settingsPaneMessage(storeBody,msg,w,l);
    if(hwnd==storeWindow)if(const auto result=storeMessage(msg,w,l))return *result;
    if(taskbarCreated&&msg==taskbarCreated){if(hwnd==bar)reconnect();return 0;}
    switch(msg){
    case WM_NCCREATE:{
        // Mark the development bar now: FindWindowW cannot return it yet, so a waiting --exit never sees it
        // unmarked. bar is not assigned until CreateWindowExW returns, so identify it by class.
        wchar_t cls[64]{};
        if(dataProfile()==DataProfile::development&&GetClassNameW(hwnd,cls,64)&&std::wstring_view(cls)==barClass&&
            !SetPropW(hwnd,developmentBarProperty,reinterpret_cast<HANDLE>(1))){
            log(L"Development profile window identification failed");return FALSE; // CreateWindowExW then fails.
        }
        break;
    }
    case WM_NCCALCSIZE:case WM_NCPAINT:
        if(hwnd==tool&&toolType==Tool::settings)return 0;
        break;
    case WM_NCACTIVATE:
        if(hwnd==tool&&toolType==Tool::settings)return DefWindowProcW(hwnd,msg,w,-1);
        break;
    case WM_GETMINMAXINFO:
        if(hwnd==tool&&toolType==Tool::settings){
            auto limits=reinterpret_cast<MINMAXINFO*>(l);
            const auto room=settingsRoom(hwnd);
            limits->ptMinTrackSize={std::min(p(ui::settingsFrame::minWidth),width(room)),
                std::min(p(ui::settingsFrame::minHeight),height(room))};
            return 0;
        }
        break;
    case WM_SIZE:
        if(hwnd==tool&&toolType==Tool::settings&&w!=SIZE_MINIMIZED){
            endToolFade(); // The image no longer matches the window's size.
            // Nothing is drawn before everything has its place.
            ui::clipSurface(tool,LOWORD(l),HIWORD(l),p(ui::panelRadius),false);
            layoutSettings(true);
            return 0;
        }
        break;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:
        return handlePaint(hwnd);
    case WM_MEASUREITEM:
        if(l) {
            auto item=reinterpret_cast<MEASUREITEMSTRUCT*>(l);
            if(item->CtlType==ODT_LISTBOX){item->itemHeight=p(listItemHeight(static_cast<int>(item->CtlID)));return TRUE;}
            if(item->CtlType==ODT_MENU&&(hwnd==dock||hwnd==tool)&&item->itemData){measureMenuItem(*item,hwnd==tool);return TRUE;}
        }
        break;
    case WM_VSCROLL:
        if(hwnd==tool&&launcherUi.gridScroll&&reinterpret_cast<HWND>(l)==launcherUi.gridScroll){
            SCROLLINFO info{sizeof(info),SIF_TRACKPOS};
            GetScrollInfo(launcherUi.gridScroll,SB_CTL,&info);
            int next=launcherUi.gridOffset;
            switch(LOWORD(w)){
            case SB_TOP:next=0;break;
            case SB_BOTTOM:next=launcherUi.gridLayout.maximum();break;
            case SB_LINEUP:next=launcherUi.gridLayout.rowStop(launcherUi.gridOffset,-1);break;
            case SB_LINEDOWN:next=launcherUi.gridLayout.rowStop(launcherUi.gridOffset,1);break;
            case SB_PAGEUP:next-=launcherUi.gridLayout.height;break;
            case SB_PAGEDOWN:next+=launcherUi.gridLayout.height;break;
            case SB_THUMBTRACK:case SB_THUMBPOSITION:next=info.nTrackPos;break;
            default:return 0;
            }
            scrollGrid(next,false);
            return 0;
        }
        break;
    case WM_DRAWITEM:
        if(const auto result=handleDrawItem(hwnd,l))return *result;
        break;
    case WM_CTLCOLORBTN:case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{
        auto dc=reinterpret_cast<HDC>(w);
        const bool settingsEdit=hwnd==tool&&toolType==Tool::settings&&msg==WM_CTLCOLOREDIT;
        const bool searchList=hwnd==tool&&toolType!=Tool::settings&&reinterpret_cast<HWND>(l)==toolList;
        const bool field=(msg==WM_CTLCOLOREDIT&&!settingsEdit)||(msg==WM_CTLCOLORLISTBOX&&!searchList);
        SetTextColor(dc,palette().text);
        if((hwnd==bar&&barGlass)||(hwnd==dropdown&&dropdownGlass)||(hwnd==dock&&dockGlass)){
            SetBkColor(dc,paintKey);
            return reinterpret_cast<LRESULT>(clearBrush);
        }
        if(msg==WM_CTLCOLOREDIT&&hwnd==tool){
            const auto face=toolType!=Tool::settings?launcherFieldColor():
                settingsInset(reinterpret_cast<HWND>(l)==find?settingsPanel():palette().card);
            SetBkColor(dc,face);SetDCBrushColor(dc,face);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        if(searchList){
            const auto face=launcherBackground();
            SetBkColor(dc,face);SetDCBrushColor(dc,face);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        SetBkColor(dc,field?palette().card:palette().base);
        return reinterpret_cast<LRESULT>(field?cardBrush:baseBrush);
    }
    case WM_ACTIVATE:
        if(hwnd==tool&&LOWORD(w)!=WA_INACTIVE)startupMayHaveChanged();
        if(hwnd==tool&&toolType!=Tool::settings&&LOWORD(w)==WA_INACTIVE&&reinterpret_cast<HWND>(l)!=dock)
            PostMessageW(hwnd,dismissApps,0,0);
        break;
    case WM_ACTIVATEAPP:
        if(hwnd==tool&&toolType!=Tool::settings&&!w)PostMessageW(hwnd,dismissApps,0,0);
        break;
    case toolFadeReady:
        if(hwnd==bar){startToolFade();return 0;}
        break;
    case backdropReady:
        if(hwnd==bar){showBackdrop(static_cast<unsigned>(w),static_cast<launcher::BackdropTrouble>(l));return 0;}
        break;
    case sharpIconsReady:
        if(hwnd==bar){showSharpIcons();return 0;}
        break;
    case dismissApps:
        if(hwnd==tool&&toolType!=Tool::settings&&!launcherUi.gridMenuOpen&&GetForegroundWindow()!=tool)closeTool();
        return 0;
    case WM_LBUTTONDOWN:
        if(hwnd==tool&&toolType==Tool::settings&&focusSettingsEditAt(hwnd,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}))
            return 0;
        if(hwnd==tool&&toolType!=Tool::settings){
            const auto field=launcherChrome().field;
            if(PtInRect(&field,{GET_X_LPARAM(l),GET_Y_LPARAM(l)})){SetFocus(find);return 0;}
        }
        break;
    case WM_MOUSEACTIVATE:
        if(hwnd==preview||hwnd==previewImage||hwnd==dock||hwnd==dockIndicator||hwnd==bar||hwnd==dropdown)return MA_NOACTIVATE;
        break;
    case WM_MOUSEMOVE:
        if(hwnd==dock){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
            updateDockHover();
            return 0;
        }
        break;
    case WM_MOUSELEAVE:
        if(hwnd==dock){updateDockHover();return 0;}
        break;
    case WM_CAPTURECHANGED:case WM_CANCELMODE:
        // A drag of the launcher's pages that loses the mouse lets them come to rest. Taking the capture again
        // for the same window is no loss.
        if(hwnd==tool&&launcherScreen()&&!(msg==WM_CAPTURECHANGED&&reinterpret_cast<HWND>(l)==tool))endScreenPress(true);
        break;
    case WM_NCHITTEST:
        // Clicks on a capture reach the button below it.
        if(hwnd==previewImage||hwnd==dockIndicator||hwnd==dockTip.window||hwnd==trayTip.window)return HTTRANSPARENT;
        if(hwnd==storeWindow){ // As the settings: its header moves it.
            POINT position{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(hwnd,&position);
            if(const auto edge=settingsResizeHit(hwnd,position);edge!=HTCLIENT)return edge;
            if(position.y>=0&&position.y<p(ui::settingsFrame::header)&&ChildWindowFromPointEx(hwnd,position,CWP_SKIPINVISIBLE)==hwnd)
                return HTCAPTION;
        }
        if(hwnd==tool){
            POINT position{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(hwnd,&position);
            // Neither window has a title bar: the strip over the launcher's search field and the header of
            // the settings move them. The settings have their search field up there as well.
            if(toolType==Tool::settings){
                if(const auto edge=settingsResizeHit(hwnd,position);edge!=HTCLIENT)return edge;
                if(find&&setupStep<0){
                    const auto field=settingsEditFrame(find);
                    if(PtInRect(&field,position))break;
                }
            }
            if(position.y>=0&&position.y<(toolType==Tool::settings?p(ui::settingsFrame::header):lp(14))&&!launcherScreen()&&ChildWindowFromPointEx(hwnd,position,CWP_SKIPINVISIBLE)==hwnd)return HTCAPTION;
        }
        break;
    case WM_CONTEXTMENU:
        if(const auto result=handleContextMenu(hwnd,w,l))return *result;
        break;
    case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:
        if(hwnd==dropdown&&weatherWheel(msg,w,l))return 0;
        // With the focus on the panel itself the wheel arrives here rather than at the view.
        if(hwnd==dropdown&&msg==WM_MOUSEWHEEL&&panel==Panel::plugin&&pluginPane.window)
            return SendMessageW(pluginPane.window,msg,w,l);
        if(hwnd==dropdown&&msg==WM_MOUSEWHEEL&&mixerPane.window)return SendMessageW(mixerPane.window,msg,w,l);
        if(hwnd==dropdown&&msg==WM_MOUSEWHEEL&&wallPane.window)return SendMessageW(wallPane.window,msg,w,l);
        if(hwnd==dropdown&&msg==WM_MOUSEWHEEL&&noticePane.window)return SendMessageW(noticePane.window,msg,w,l);
        if(hwnd==dropdown&&msg==WM_MOUSEWHEEL&&listPane.window)return SendMessageW(listPane.window,msg,w,l);
        break;
    case WM_COMMAND:
        if(const auto result=handleCommand(hwnd,w,l))return *result;
        break;
    case WM_NOTIFY:
        if(const auto notice=reinterpret_cast<NMHDR*>(l);notice&&launcherUi.gridTooltip&&notice->hwndFrom==launcherUi.gridTooltip&&notice->code==TTN_GETDISPINFOW){
            const auto slot=GetDlgCtrlID(reinterpret_cast<HWND>(notice->idFrom))-gridItemId;
            auto* data=reinterpret_cast<NMTTDISPINFOW*>(l);
            launcherUi.gridTooltipText=slot>=0&&static_cast<size_t>(slot)<launcherUi.visibleGrid.size()?launcherUi.visibleGrid[slot].name:std::wstring{};
            data->lpszText=launcherUi.gridTooltipText.data();
            return 0;
        }
        if(hwnd==tool&&toolType==Tool::settings&&page==4&&l&&reinterpret_cast<NMHDR*>(l)->hwndFrom==toolList&&
            (reinterpret_cast<NMHDR*>(l)->code==NM_DBLCLK||reinterpret_cast<NMHDR*>(l)->code==NM_RETURN)){
            auto selectedItem=ListView_GetNextItem(toolList,-1,LVNI_SELECTED);
            if(selectedItem>=0&&static_cast<size_t>(selectedItem)<galleryDisplayed.size())applyWallpaper(std::wstring(galleryDisplayed[selectedItem]),tool);
            return 0;
        }
        break;
    case slideFinished:if(hwnd==bar)audioChanged(reinterpret_cast<HWND>(l));return 0;
    case radiosReady:
        {
        const bool wasEthernet=radio.usesEthernet(),hadBattery=radio.battery.present();
        if(async){std::lock_guard lock(async->mutex);radio=async->radio;}
        radio.battery=readBattery();
        const bool networkChanged=wasEthernet!=radio.usesEthernet();
        if(panel==Panel::control){
            if(controlPage==ControlPage::overview){
                controlCardsChanged();
                const auto brightness=GetDlgItem(dropdown,detail+33);
                const bool brightnessChanged=(brightness!=nullptr)!=(radio.brightness>=0);
                const bool batteryChanged=hadBattery!=radio.battery.present();
                refreshRadioPanel=refreshRadioPanel||brightnessChanged||batteryChanged;
                if(brightness&&radio.brightness>=0&&GetCapture()!=brightness)
                    SendMessageW(brightness,TBM_SETPOS,TRUE,radio.brightness);
                refreshOverview();
            }else if(networkPage()){
                if(networkChanged)SetDlgItemTextW(dropdown,detail+19,networkSettingsLabel());
                this->networkChanged();
            }
            InvalidateRect(dropdown,nullptr,FALSE);
        }
        return 0;
        }
    case WM_THUMBNAILS:
        if(thumbs)thumbs->acknowledge();
        if(cfg.wallAccent)refreshWallpaperTint();
        if(panel==Panel::wallpaper)showWallpaper();
        if(tool&&toolType==Tool::settings&&page==4)refreshGalleryIcons();
        return 0;
    case trayAppsReady:
        if(hwnd==bar&&trayUi.started){
            if(w==1)showSystemTray();
            else updateTrayApps();
        }
        return 0;
    case filesReady:
        if(tool&&toolType!=Tool::settings&&searchVisible()&&windowText(find)==latestSearch)fillResults();
        return 0;
    case wallpaperFound:{
        if(hwnd==bar&&!exiting&&wallPane.updates){
            if(auto path=wallPane.updates->take())wallpaperChanged(std::move(*path));
        }
        return 0;
    }
    case pluginsReady:if(hwnd==bar&&!exiting)pluginsChanged();return 0;
    case pluginPackageReady:if(hwnd==bar)packageWorkAnswered();return 0;
    case pluginGalleryReady:if(hwnd==bar)galleryWorkAnswered();return 0;
    case pluginNetworkReady:if(hwnd==bar&&!exiting){watchPluginNetwork();sendPluginNetwork();}return 0;
    case noticeIconsReady:
        if(hwnd!=bar||exiting)return 0;
        if(noticePane.window)InvalidateRect(noticePane.window,nullptr,FALSE);
        else if(panel==Panel::fresh)InvalidateRect(dropdown,nullptr,FALSE);
        return 0;
    // Either can switch the privacy shield, which the widgets on the desktop follow.
    case micReady:if(hwnd==bar&&!exiting){micChanged();syncWidgetShield();}return 0;
    case WM_COPYDATA:return hwnd==bar&&l&&receiveActivity(*reinterpret_cast<const COPYDATASTRUCT*>(l))?TRUE:FALSE;
    case activityArrived:if(hwnd==bar&&!exiting)takeActivities();return 0;
    case captureReady:if(hwnd==bar&&!exiting){captureLooked();syncWidgetShield();}return 0;
    case mixerReady:if(hwnd==bar&&!exiting)mixerChanged();return 0;
    case outputsReady:if(hwnd==bar&&!exiting)outputsChanged();return 0;
    case wifiReady:if(hwnd==bar&&!exiting){networkChanged();controlCardsChanged();}return 0;
    case bluetoothReady:if(hwnd==bar&&!exiting)bluetoothChanged();return 0;
    case WM_HSCROLL:
        if(const auto result=handleHorizontalScroll(hwnd,w,l))return *result;
        break;
    case imeStatusReady:if(hwnd==bar&&!exiting)applyImeIndicator();return 0;
    case videoDeviceReady:
        if(hwnd==bar&&!exiting&&!firstVideo.empty())openFirstVideo();
        return 0;
    case startedDue:
        // From before the program loaded to the first message after init(): only now does it answer.
        if(hwnd!=bar)return 0;
        endStartPriority();
        if(const auto age=processAge())log(L"Input answered "+std::to_wstring(age->first)+L" ms after the process started; processor time "+
            std::to_wstring(age->second)+L" ms");
        if(firstRunSetup&&initialRoute.empty()&&!showSettings&&!tool&&!exiting&&
            dataProfile()==DataProfile::product)showSetup();
        return 0;
    case healthDue:if(hwnd==bar&&!exiting)reportHealth();return 0;
    case updateNoticeMessage:if(hwnd==bar&&!exiting)updateNoticeEvent(LOWORD(l));return 0;
    case WM_TIMER:if(hwnd==bar)timer(w);return 0;
    case WM_SIZING:
        if(hwnd==tool&&toolType==Tool::settings)settingsResizing=true;
        break;
    case WM_EXITSIZEMOVE:
        if(hwnd==tool&&toolType==Tool::settings){
            RECT client{};
            if(std::exchange(settingsResizing,false)&&setupStep<0&&GetClientRect(tool,&client)){
                // Only remember a resize the user made. A DPI change can send WM_SIZE before the bar has its new scale.
                const int unit=std::max(1,p(96));
                settingsSize={MulDiv(width(client),96,unit),MulDiv(height(client),96,unit)};
            }
        }else if(hwnd==tool&&!launcherUi.started){
            RECT moved{};
            if(GetWindowRect(hwnd,&moved)){
                if(appSearch)OffsetRect(&launcherUi.browserBounds,moved.left-toolFinal.left,moved.top-toolFinal.top);
                toolFinal=moved;
            }
        }
        break;
    case WM_WINDOWPOSCHANGED:
        if(hwnd==tool&&tool)syncSurface(tool);
        break;
    case WM_HOTKEY:
        if(w==1)taskbar(false,true);
        else if(w==2)showTool(Tool::search);
        else if(w==3)taskbar(true);
        else if(w==4)showTool(Tool::settings);
        else if(w==widgetHotKey)toggleRaisedWidgets();
        return 0;
    case ui::WM_SURFACE_OBJECT:{
        const auto* query=ui::surfaceObjectQuery();
        return query&&!exiting?answerCover(query->input,hwnd,query->w,query->l).value_or(0):0;
    }
    case ui::WM_SURFACE_HOVER: {
        if(hwnd==dock){updateDockHover();return 0;}
        if(hwnd==bar){hoverTray(reinterpret_cast<HWND>(w));return 0;}
        if(hwnd!=dropdown)return 0;
        if(plateHover()){updateControlHover();return 0;}
        // The buttons outside the list follow below.
        if(mixerPage())updateMixerHover();
        if(listPage())updateListHover();
        if(noticePane.window)updateNoticeHover();
        auto next=reinterpret_cast<HWND>(w);
        // The controls of a plugin view are one level down.
        const auto holder=next?GetParent(next):nullptr;
        if(!next||(holder!=dropdown&&holder!=pluginPane.window)||!tracksButtonHover(next))next=nullptr;
        if(next!=dropdownHover){
            if(dropdownHover&&IsWindow(dropdownHover)){
                RemovePropW(dropdownHover,buttonHover);InvalidateRect(dropdownHover,nullptr,FALSE);
            }
            dropdownHover=next;
            if(next){
                SetPropW(next,buttonHover,reinterpret_cast<HANDLE>(1));
                InvalidateRect(next,nullptr,FALSE);
            }
        }
        return 0;
    }
    case WM_TRACK:
        if(!exiting){
            if(refreshDelay.event(ticks())&&!SetTimer(bar,refreshTimer,RefreshDelay::quietMs,nullptr))refreshDelay.done();
            policy();
            sendPluginForeground();
        }
        return 0;
    case WM_SERVICE:if(!exiting)serviceChanged(w);return 0;
    case WM_VIDEO:
        if(!exiting&&wallpaper&&wallpaper->matches(reinterpret_cast<HWND>(w))){
            wallpaper->event(LOWORD(l),0);status=wallpaper->status();policy();
            if(!wallpaper->active())videoClosed();
            if(panel==Panel::wallpaper)InvalidateRect(dropdown,nullptr,FALSE);
        }
        return 0;
    case WM_DISPLAYCHANGE:case WM_DPICHANGED:
        if(hwnd==bar&&!exiting){
            const bool restored=followTopology();
            display();
            if(restored&&initialized)settleTopology();
            sendPluginDisplay();refreshWindows();if(trayUi.started)trayUi.apps.refresh();
        }else if(hwnd==tool&&toolType!=Tool::settings&&msg==WM_DPICHANGED&&l)
            launcherDpiChanged(HIWORD(w),*reinterpret_cast<const RECT*>(l));
        return 0;
    case WM_SETTINGCHANGE:case WM_THEMECHANGED:
        if(hwnd==bar&&!exiting&&msg==WM_SETTINGCHANGE){
            updateCalendarClocks();
            if(cfg.shows(BuiltInWidget::clock)&&w!=SPI_SETWORKAREA)updateWidgets(); // Date format may have changed.
            // The scale of the main display can change without a word to a bar on another one. The same is not sent twice.
            sendPluginDisplay();
        }
        if(hwnd==bar&&!exiting){
            // A work-area change, often our own reservation, needs no new material. layoutDock() reads
            // the work area once the reservations have been adjusted.
            if(msg!=WM_SETTINGCHANGE||w!=SPI_SETWORKAREA)material();
            reserve();
            if(dockRegistered)reserveDock();
            layoutDock();
            fitControlCenter();
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if(w==WTS_SESSION_LOCK){
            locked=true;
            if(hwnd==bar)wentAway();
            if(pluginPanel.open)setPanel(Panel::closed); // Its plugin would go on drawing unseen.
        }
        if(w==WTS_SESSION_UNLOCK){
            locked=false;
            if(trayUi.started)trayUi.apps.refresh();
            if(hwnd==bar)cameBack();
        }
        policy();return 0;
    case WM_POWERBROADCAST:
        if(w==PBT_APMSUSPEND){
            sleeping=true;
            if(pluginPanel.open)setPanel(Panel::closed);
        }
        if(w==PBT_APMRESUMEAUTOMATIC||w==PBT_APMRESUMESUSPEND){sleeping=false;reconnect();}
        // Every top-level window is told, so only the bar counts. A return from sleep sends the first of these
        // once; a change of source or charge the second.
        if(hwnd==bar&&!exiting){
            if(w==PBT_APMRESUMEAUTOMATIC)++pluginResumes;
            if(w==PBT_APMRESUMEAUTOMATIC||w==PBT_APMPOWERSTATUSCHANGE){readPowerSource();sendPluginPower();}
        }
        if(w==PBT_POWERSETTINGCHANGE&&l){
            auto data=reinterpret_cast<POWERBROADCAST_SETTING*>(l);
            if(IsEqualGUID(data->PowerSetting,GUID_SESSION_DISPLAY_STATUS)&&data->DataLength>=sizeof(DWORD))
                screenOff=*reinterpret_cast<const DWORD*>(data->Data)==PowerMonitorOff;
            if(data->DataLength>=sizeof(DWORD)&&
                powerSaving.note(data->PowerSetting,*reinterpret_cast<const DWORD*>(data->Data)))paceDeskWidgets();
        }
        policy();return TRUE;
    case appbarMessage:
        if(w==ABN_POSCHANGED&&hwnd==reservedWindow)reserve();
        if(w==ABN_POSCHANGED&&hwnd==dockReservedWindow&&dockRegistered&&!exiting){reserveDock();layoutDock();}
        return 0;
    case appsReady:
        if(tool&&toolType!=Tool::settings)fillResults();
        loadLauncherAhead();
        return 0;
    case gridImagesReady:
        {
            std::vector<std::wstring> arrived,fallbacks;
            {
                std::lock_guard lock(index.mutex);
                index.imagesPosted=false;
                arrived=std::exchange(index.arrived,{});
                fallbacks=std::exchange(index.fallbackUsed,{});
                dockImages.sync(dockItems,index.images,[&](size_t slot){
                    if(slot+1<dockChildren.size())InvalidateRect(dockChildren[slot+1],nullptr,FALSE);
                });
            }
            noteDockIconArrivals(arrived,fallbacks);
            takeGridImages(arrived);
            static bool reported;
            if(DockImages::listFailures()&&!std::exchange(reported,true))log(L"Icons: the shell keeps the large icons that were read");
        }
        return 0;
    case restoreMessage:
        if(hwnd==bar)receiveRestoreMessage(w,l,ticks(),restoredSpace,[this](bool explicitlyRequested){taskbar(false,explicitlyRequested);});
        return 0;
    case openSurface:if(hwnd==bar&&w>=1&&w<=routes.size())openRoute(static_cast<unsigned>(w));return 0;
    case WM_QUERYENDSESSION:
        if(hwnd==bar){
            const bool wasHidden=shellHidden;
            peekAfterRestore=false;
            trayUi.peek.cancel(); // Nothing is hidden again while a session end is pending.
            sessionEnding=true;
            if(trayRestore.takeHide())sessionRehide=true;
            querySessionEnd(shellHidden,sessionRehide,[this]{return restoreTaskbarNow();});
            if(wasHidden)layoutDock();
        }
        return TRUE;
    case WM_ENDSESSION:
        if(hwnd!=bar)return 0;
        sessionEnding=w!=0; // Still true once Windows ends the session: nothing is hidden any more.
        if(w){
            endVideoTrial();
            settingsSave.flush(bar,cfg); // The process ends without shutdown().
            // History is erased and saved on its own thread, which Windows does not wait for.
            if(services&&!services->waitForHistory(std::chrono::milliseconds(1500)))
                log(L"Notification history was not written or erased before the session ended");
            if(leaveAfterSessionEnd(true,l)){log(L"Closing for the Restart Manager");PostMessageW(bar,WM_CLOSE,0,0);}
        }else cancelSessionEnd(shellHidden,sessionRehide,temporaryTray,[this]{return restoreTaskbarNow();},[this]{taskbar(true);});
        return 0;
    case WM_CLOSE:
        if(hwnd==bar){
            if(!initialized){closeRequested=true;return 0;} // init() posts it again when everything exists.
            shutdown();DestroyWindow(hwnd);PostQuitMessage(0);return 0;
        }
        if(hwnd==dropdown){setPanel(Panel::closed);return 0;}
        if(hwnd==tool){closeTool();return 0;}
        return 0; // Alt+F4 must not destroy the Dock or an auxiliary window; teardown uses DestroyWindow.
    case WM_DESTROY:
        if(hwnd==tool){
            endToolFade();
            toolSurface.hide();toolSurface.reset();
            closeLauncherScreen();
            const bool wasLauncher=toolType==Tool::apps;
            tool=nullptr;toolChildren.clear();find=nullptr;toolList=nullptr;
            releaseLauncherFonts();launcherDpi=0;
            settingsResizing=false;
            settingsBody={};settingsNav={};settingsRows.clear();settingsLinks.clear();settingsBuiltPage=-1;pluginPage.editId.clear();
            setupStep=-1;setupBackButton=setupNextButton=nullptr;startupShown.reset();
            leavePluginSettings(); // Nothing is fetched for a page that is gone.
            pluginPage.filterDraft.reset(); // Opened again, the box shows what is applied.
            KillTimer(bar,settingsPlateTimer);settingsPlate={};settingsHeaderRule=false;
            launcherUi.gridButtons.clear();launcherUi.visibleGrid.clear();launcherUi.gridMatches.clear();launcherUi.gridSections.clear();launcherUi.gridFolders.clear();launcherUi.gridFolderIcons.clear();
            launcherUi.gridViewport=launcherUi.gridScroll=launcherUi.gridTooltip=nullptr;launcherUi.gridHeadings.fill(nullptr);launcherUi.gridTooltipText.clear();
            stopGridScroll();stopLauncherFades();launcherUi.gridMenuOpen=false;appSearch=false;results.clear();searchRows.clear();
            KillTimer(bar,searchAskTimer);searchAsked.clear();endPluginSearch();
            galleryButtons.clear();
            KillTimer(bar,toolTimer);KillTimer(bar,searchTimer);toolStart=0;launcherUi.started.reset();toolClosing=false;
            if(wasLauncher&&!exiting)refreshDockVisibility();
            if(async){
                std::lock_guard lock(async->mutex);
                ++async->generation;
                async->exactFiles.pendingQuery.clear();
                async->substringFiles.pendingQuery.clear();
            }
            if(toolType==Tool::settings)launcherUi.ahead.again(); // Ends at once where nothing else is shown first now.
            // Not before the icons have been packed: opened again soon, the launcher finds everything as it was.
            if(!launcherUi.ahead.over()&&!exiting)SetTimer(bar,launcherAheadTimer,launcherAheadPause,nullptr);
        }
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

void App::openRoute(unsigned route) {
    // "settings-general" to "settings-about" name pages 0 to 13; later pages have their own route.
    const bool pluginRoute=route==routeNumber(L"settings-plugins");
    const bool launcherRoute=route==routeNumber(L"settings-launcher");
    if(pluginRoute||launcherRoute||(route>=routeNumber(L"settings-general")&&route<=routeNumber(L"settings-about"))){
        page=launcherRoute?launcherPage:pluginRoute?pluginsPage:static_cast<int>(route-routeNumber(L"settings-general"));
        if(tool&&toolType==Tool::settings&&!toolClosing&&setupStep<0)buildTool();
        else showTool(Tool::settings);
        return;
    }
    if(route==1){showTool(Tool::settings);return;}
    if(route==2){showTool(Tool::search);return;}
    if(route==3){showTool(Tool::apps);return;}
    if(route==11){page=4;showTool(Tool::settings);return;}
    if(route==routeNumber(L"setup")){showSetup();return;}
    if(route==routeNumber(L"plugin-store")){showPluginStore();return;}
    if(route==routeNumber(L"widgets")){closeTool();toggleRaisedWidgets();return;}
    if(route==routeNumber(L"activity")){
        if(tool)DestroyWindow(tool);
        setPanel(Panel::control,0,ControlPage::activity);
        return;
    }
    if(route==12){
        dockUi.forced=true;dockUi.insideAt=ticks();dockUi.visibleUntil=dockUi.insideAt+4200;refreshDockVisibility();
        return;
    }
    if(tool)DestroyWindow(tool);
    Panel next=Panel::closed;
    switch(route){
    case 4:case 10:next=Panel::control;break;
    case 5:next=Panel::media;break;
    case 6:next=Panel::notice;break;
    case 7:next=Panel::wallpaper;break;
    case 8:next=Panel::weather;break;
    case 9:next=Panel::monitor;break;
    case 27:next=Panel::calendar;break;
    default:return;
    }
    setPanel(next,next==Panel::monitor?4:0,route==10?ControlPage::mixer:ControlPage::overview);
}
} // namespace dx
