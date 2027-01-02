#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/widget_place.h"
#include <oleacc.h>

namespace dx {
WidgetContent App::builtInContent(BuiltInWidget kind,WidgetSize size,bool mediaLeftAlign,bool mediaShowAlbum,bool mediaCover) const {
    if(kind==BuiltInWidget::weather)return weatherContent(size,weatherUi.forecast);
    if(kind==BuiltInWidget::stats)return statsContent(size,metrics.cpu,metrics.ram,metrics.history);
    if(kind==BuiltInWidget::media){
        const auto& media=snapshot.media;
        MediaWidgetInput input;
        input.active=!media.title.empty()||!media.app.empty();
        input.playing=media.playing;
        input.canPrevious=media.previous;
        input.canToggle=media.toggle;
        input.canNext=media.next;
        input.leftAlign=mediaLeftAlign;
        input.showAlbum=mediaShowAlbum;
        input.cover=mediaCover;
        input.hasTimeline=media.length>0;
        input.position=media.pendingPosition?*media.pendingPosition:media.positionNow(ticks());
        input.length=media.length;
        input.title=media.title;
        input.artist=media.artist;
        input.album=media.album;
        input.artId=mediaUi.widgetArtId;
        input.art=mediaUi.widgetArt;
        return mediaContent(size,input);
    }
    return {};
}
std::wstring App::shellFace() const {
    LOGFONTW shell{};
    if(!font||GetObjectW(font,sizeof(shell),&shell)!=sizeof(shell))return {};
    return shell.lfFaceName;
}
// The same in both themes: a widget lies on the wallpaper.
COLORREF App::widgetAccent() const { return paletteFor(true,false).accent; }
WidgetStyle App::builtInStyle(BuiltInWidget kind,WidgetSize size,WidgetLook look,UINT pixels) const {
    return {kind,pixels,look,shellFace(),size,look==WidgetLook::accent?widgetAccent():COLORREF{},widgetContrast()};
}
std::optional<WidgetContrast> App::widgetContrast() const {
    if(!contrast)return std::nullopt;
    return WidgetContrast{GetSysColor(COLOR_WINDOWTEXT),GetSysColor(COLOR_WINDOW),GetSysColor(COLOR_HIGHLIGHT),GetSysColor(COLOR_HIGHLIGHTTEXT)};
}
WidgetItem::Spot App::builtInSpot(BuiltInWidget kind,WidgetSize sized,const std::wstring& path,int x,int y) const {
    // Without its display it is shown on the primary one; what is saved stays as it is.
    const auto display=widgetDisplay(path,screen.rcWork);
    const UINT scale=std::max(1u,deskScale(display.dpi)),pixels=display.dpi?display.dpi:dpi;
    const SIZE size=builtInWidgetSize(kind,sized,pixels);
    RECT box=widgetPixels(display.work,{x,y,x,y},scale);
    box.right=box.left+size.cx;box.bottom=box.top+size.cy;
    return {keepWidgetWithin(display.work,box),pixels};
}
void App::updateWidgets() {
    if(widgetUi.toolbar){ // Others stand in for them.
        dropStackCovers();
        for(const auto& widget:widgetUi.deskWidgets)if(widget->builtIn())paintBuiltInStandIn(*widget);
        return;
    }
    const bool show=!layoutProfile(activeLayout).hideWidgets;
    const auto members=stackMembers();
    WidgetItems items;
    for(size_t kind=0;show&&kind<builtInWidgetCount;++kind)for(const auto& placed:cfg.widgets){
        if(!placed.shown||static_cast<size_t>(placed.kind)!=kind)continue;
        if(behindInStack(members,{},placed.id))continue; // Not drawn until it comes to the front. The CPU is still sampled: its line would have a gap.
        WidgetItem item{placed.id,placed.kind,placed.look(),placed.opacity,placed.corner,{},{},placed.sized()};
        if(!placed.automatic)item.spot=builtInSpot(placed.kind,item.size,placed.monitor,placed.x,placed.y);
        item.content=builtInContent(placed.kind,item.size,placed.mediaLeftAlign,placed.mediaShowAlbum,placed.mediaCover);
        items.push_back(std::move(item));
    }
    if(!widgets.update(screen.rcMonitor,dpi,items,shellFace(),widgetAccent(),widgetContrast()))log(L"Widget desktop attachment unavailable");
    widgetUi.stacksShown=members;
    syncStackCovers(members);
    showRaisedPictures(items);
}

void App::init() {
    auto popup=(inspection?WS_EX_APPWINDOW:WS_EX_TOOLWINDOW)|WS_EX_TOPMOST|WS_EX_NOACTIVATE;
    bar=window(barClass,uiText(L"Luardex トップバー").c_str(),WS_POPUP|WS_CLIPCHILDREN,popup);
    dropdown=window(dropdownClass,uiText(L"Luardex 詳細").c_str(),WS_POPUP|WS_CLIPCHILDREN,popup);
    dock=window(dockClass,L"Luardex Dock",WS_POPUP|WS_CLIPCHILDREN,popup);
    if(!safe) dockIndicator=window(dockIndicatorClass,L"",WS_POPUP,
        WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_LAYERED|WS_EX_TOPMOST);
    reservedWindow=window(reserveClass,L"Luardex 作業領域",WS_POPUP,WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE);
    dockReservedWindow=window(reserveClass,L"Luardex Dock 作業領域",WS_POPUP,WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE);
    if(!bar||!dropdown||!dock||!reservedWindow||!dockReservedWindow){log(L"Required window creation failed");PostQuitMessage(2);return;}
    async=std::make_shared<AsyncSurface>();async->owner=bar;
    thumbs=std::make_unique<Thumbnails>(bar);
    refreshAdditionalClocks();
    followTopology(); // The displays may be others than at the end of the last run.
    display();
    clock=clockText();
    for(size_t i=0;i<modules.size();++i){
        const int id=static_cast<int>(i)+1;
        if(id!=retiredWallpaperModule)barItems[i].button=button(bar,modules[i],id,0,0,0);
    }
    if (!safe) imeIndicator.button=child(bar,L"STATIC",L"",imeIndicatorId,0,0,0,0,SS_OWNERDRAW,false);
    // Hidden at size 0 until the debug menu is unlocked; the product profile has no such window.
    if(dataProfile()==DataProfile::development)debugButton.button=button(bar,L"デバッグ",debugButtonId,0,0,0);
    if(!safe)createLiveButtons();
    createTrayButtons();
    syncTrayApps();
    material();
    measureBar();
    ShowWindow(bar,SW_SHOWNOACTIVATE);
    // display() measured the bar before its child buttons were created.
    layoutBar();
    // layoutBar() skips the backing when the hidden measure already set this geometry.
    syncSurface(bar);
    UpdateWindow(bar);
    tracker.start(bar);
    refreshWindows();
    if(dockUi.shown)UpdateWindow(dock);
    log(L"Bar and Dock input ready after "+std::to_wstring(ticks()-started)+L" ms");
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    explorer=shellSnapshot();
    if(!RegisterHotKey(bar,1,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,VK_F12))log(L"Recovery hotkey unavailable; use command or settings");
    // Only beside a working recovery key, and not where the taskbar is left alone.
    else if(!safe&&!noTaskbar&&!RegisterHotKey(bar,3,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,VK_F11))log(L"Taskbar hide hotkey unavailable; use settings");
    if(!RegisterHotKey(bar,2,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_SPACE))log(L"Launcher hotkey unavailable; use bar");
    if(!RegisterHotKey(bar,4,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,'L'))
        log(L"Settings hotkey unavailable; use --open settings");
    syncWidgetKey();
    WTSRegisterSessionNotification(bar,NOTIFY_FOR_THIS_SESSION);
    displayNotice=RegisterPowerSettingNotification(bar,&GUID_SESSION_DISPLAY_STATUS,DEVICE_NOTIFY_WINDOW_HANDLE);
    // The battery saver and the energy saver, for the widgets of plugins. Each notification tells its state at once.
    // Without one, the state of the battery saver at the start stays.
    if(SYSTEM_POWER_STATUS power{};GetSystemPowerStatus(&power))powerSaving.battery=power.SystemStatusFlag==1;
    readPowerSource();
    savingNotice=RegisterPowerSettingNotification(bar,&GUID_POWER_SAVING_STATUS,DEVICE_NOTIFY_WINDOW_HANDLE);
    if(!savingNotice)log(L"Battery saver changes are not watched: "+std::to_wstring(GetLastError()));
    energyNotice=RegisterPowerSettingNotification(bar,&GUID_ENERGY_SAVER_STATUS,DEVICE_NOTIFY_WINDOW_HANDLE);
    if(!energyNotice)log(L"Energy saver changes are not watched: "+std::to_wstring(GetLastError()));
    if(cfg.hideTaskbar)taskbar(true);
    wallpaper=std::make_unique<Wallpaper>(bar);
    if(!safe){
        if(cfg.wallAccent)refreshWallpaperTint();
        firstVideo=testVideo.empty()?cfg.video:testVideo;
        if(!firstVideo.empty()){
            status=L"動画を準備中";
            if(!wallpaper->prepare(videoDeviceReady))openFirstVideo();
        }
        services=std::make_unique<Services>(bar);
        services->persistHistory(cfg.persistNotices);
        services->start(cfg.notificationAccess||notificationProbe);
        snapshot=services->snapshot();
        liveUi.mic.open(bar,micReady);
        weather=std::make_unique<Weather>(bar);
        if(cfg.weatherBar||cfg.shows(BuiltInWidget::weather))weather->update(cfg.city);
        restorePlugins();
        syncPlugins(); // Their thread starts them, so input does not wait.
    }
    SetTimer(bar,tickTimer,1000,nullptr);
    if(exercise)SetTimer(bar,exerciseTimer,150,nullptr);
    indexApps();
    if(showSettings)showTool(Tool::settings);
    if(!initialRoute.empty())openRoute(routeNumber(initialRoute));
    initialized=true;
    if(!PostMessageW(bar,startedDue,0,0)){
        log(L"End of the start not announced: "+std::to_wstring(GetLastError()));
        endStartPriority();
    }
    // Posted, so that the signal also shows that the message loop runs.
    if(!healthToken.empty())PostMessageW(bar,healthDue,0,0);
    scheduleUpdateCheck();
    if(closeRequested)PostMessageW(bar,WM_CLOSE,0,0);
}

void App::settingsChanged() {
    syncWidgetKey();
    // What is saved for the displays of now follows every change, so that the next start finds it whole.
    if(keepsTopology())saveTopologySnapshot(cfg.topologyProfiles,captureTopology(cfg,topologyNow));
    // Settings of a newer version stay as they are; the page "一般" says so.
    if(!safe&&!exercise&&reviewAssets.empty()&&!settingsSave.unread.newer)settingsSave.changed(bar);
}

void App::endStartPriority() {
    if(startPriority&&!startPriority->end())log(L"Start-up priority could not be lowered: "+std::to_wstring(GetLastError()));
}

void App::shutdown() {
    if(exiting)return;
    exiting=true;
    endStartPriority(); // Asked to end during the start.
    logCapsuleTrace(capsuleTrace.get(),L"bar",L"shutdown");
    logCapsuleTrace(dropdownTrace.get(),L"dropdown",L"shutdown");
    removeUpdateNotice();
    if(updateUi.updater){CloseHandle(updateUi.updater);updateUi.updater=nullptr;} // It goes on by itself.
    trayUi.apps.stop();
    packageWork.stop();
    galleryWork.stop();
    hoverTray(nullptr);
    trayTip.surface.reset();
    if(trayTip.window){DestroyWindow(trayTip.window);trayTip.window=nullptr;}
    indexWorker.stop();
    if(async){std::lock_guard lock(async->mutex);async->owner=nullptr;}
    {std::lock_guard lock(liveUi.captureLook->lock);liveUi.captureLook->owner=nullptr;}
    releaseNoticeIcons(); // exiting: also takes the window from the thread that reads them.
    if(plugins)plugins->quit(); // They stop while the rest is taken down; waited for further below.
    KillTimer(bar,frameTimer);
    if(displayNotice)UnregisterPowerSettingNotification(displayNotice);
    if(savingNotice)UnregisterPowerSettingNotification(savingNotice);
    if(energyNotice)UnregisterPowerSettingNotification(energyNotice);
    WTSUnRegisterSessionNotification(bar);
    UnregisterHotKey(bar,1);UnregisterHotKey(bar,2);UnregisterHotKey(bar,3);UnregisterHotKey(bar,4);
    syncWidgetKey();
    // Destroying these waits without a limit, for the history write and for the graphics driver, so that is left
    // until the taskbar is back.
    auto retiring=std::move(services);
    auto retiringVideo=std::move(wallpaper);
    weather.reset();thumbs.reset();widgets.clear();closeDeskWidgets();
    weatherUi.art.reset();weatherUi.chart.reset();
    if(weatherTemperatureFont){DeleteObject(weatherTemperatureFont);weatherTemperatureFont=nullptr;}
    if(pluginIconFont){DeleteObject(pluginIconFont);pluginIconFont=nullptr;}
    mediaUi.spectrum.close();
    mediaUi.art.reset();mediaUi.artStream.Reset();
    mediaUi.widgetArt.reset();mediaUi.widgetArtId=0;
    // These COM references must not outlive the apartment. describeWeather() first clears the annotation.
    closeMixer();
    outputs.close();
    wifi.close();
    bluetooth.close();
    liveUi.mic.close();
    if(dropdownAccessibility){panel=Panel::closed;describeWeather();}
    imeReader.reset();
    tracker.stop();closePreview();
    unreserveDock();unreserve();restoreTaskbar();
    recovery.stop();
    // What was changed just before the end. Any of the waits below can outlast the patience of --exit or of Windows.
    endVideoTrial();
    settingsSave.flush(bar,cfg);
    retiringVideo.reset();
    retiring.reset();
    watchPluginNetwork(); // exiting: stops the report before its receiver goes.
    plugins.reset(); // After the taskbar is back: a plugin that hangs while starting can take seconds.
    // --exit gives the whole process 10 seconds. Of that, the history write above has no limit and the plugins
    // can take seconds; from here on, these seven workers and the catalog further below wait 2.5 seconds at most,
    // and wWinMain half a second for the threads that nobody joins (core/background.h).
    // They were asked to end above and end side by side, so one deadline holds for all of them: a wait of
    // its own for each would add up.
    const auto due=GetTickCount64()+2000;
    const auto left=[due]{const auto now=GetTickCount64();return now<due?static_cast<DWORD>(due-now):0ul;};
    // A worker must not run into the end of the program.
    if(!mixer.finish(left()))log(L"Audio mixer did not end in time");
    if(!outputs.finish(left()))log(L"Audio outputs did not end in time");
    if(!wifi.finish(left()))log(L"Wi-Fi did not end in time");
    if(!bluetooth.finish(left()))log(L"Bluetooth did not end in time");
    if(!liveUi.mic.finish(left()))log(L"Microphone monitor did not end in time");
    if(!mediaUi.spectrum.finish(left()))log(L"Audio spectrum did not end in time");
    // Left behind while it replaces a folder, the next start puts the old one back, as after a power cut.
    if(!packageWork.finish(left()))log(L"Plugin package work did not end in time");
    // A transfer that waits for the server does not end at once; it touches only its own data and the list.
    if(!galleryWork.finish(left()))log(L"Plugin list work did not end in time");
    dockTip.surface.reset();
    if(dockTip.window){DestroyWindow(dockTip.window);dockTip.window=nullptr;}
    barSurface.reset();dropdownSurface.reset();dockSurface.reset();toolSurface.reset();storeSurface.reset();
    settingsSave.flush(bar,cfg); // Once more if another program held the file above.
    closeDebugWindows();
    if(tool)DestroyWindow(tool);
    if(storeWindow)DestroyWindow(storeWindow);
    if(dropdown)DestroyWindow(dropdown);
    dropdownAccessibility.Reset();
    if(preview)DestroyWindow(preview); // Also destroys the owned thumbnail window.
    if(dock)DestroyWindow(dock);
    if(dockIndicator)DestroyWindow(dockIndicator);
    if(reservedWindow)DestroyWindow(reservedWindow);
    if(dockReservedWindow)DestroyWindow(dockReservedWindow);
    if(!indexWorker.finish(500))log(L"Catalog still completing a shell call; notification target disconnected");
    if(baseBrush)DeleteObject(baseBrush);
    if(cardBrush)DeleteObject(cardBrush);
    if(clearBrush)DeleteObject(clearBrush);
    for(auto handle:{font,editFont,bold,heading,plainHeading,headline,batteryFont,smallFont,hero,mono}) if(handle)DeleteObject(handle);
    icons.clear();
    dockImages.clear();
    ui::releaseResources();
}

App::~App() {
    // A normal exit has already shut down. After an error this releases what init() acquired while App is
    // still whole, so that no window can reach a destroyed App when the apartment is torn down.
    if(bar){
        try{shutdown();}catch(...){log(L"Shutdown after an error failed");}
        if(IsWindow(bar))DestroyWindow(bar);
    }
    if(paintReady)BufferedPaintUnInit();
    if(frameClock)CloseHandle(frameClock);
}

bool App::handleGridWheel(const MSG& msg) {
    if(launcherScreen()&&(msg.message==WM_MOUSEWHEEL||msg.message==WM_MOUSEHWHEEL))return turnScreenWheel(msg);
    if(msg.message!=WM_MOUSEWHEEL||!launcherUi.gridViewport||toolType!=Tool::apps||appSearch||
        (msg.hwnd!=tool&&!IsChild(tool,msg.hwnd)))return false;
    UINT lines=3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
    if(!lines)return true;
    const int delta=GET_WHEEL_DELTA_WPARAM(msg.wParam);
    if(!delta)return true;
    // One row a notch, whatever the number of text lines set in Windows.
    const int rows=lines==WHEEL_PAGESCROLL?std::max(1,launcherUi.gridLayout.height/launcherUi.gridLayout.rowHeight):1;
    if((launcherUi.gridWheelRemainder>0)!=(delta>0))launcherUi.gridWheelRemainder=0;
    if(launcherUi.gridScrollMotion.active&&(launcherUi.gridScrollTarget-launcherUi.gridOffset>0)==(delta>0)){
        // Turned back on the way: answer at once, from the place on screen.
        launcherUi.gridScrollTarget=launcherUi.gridOffset;stopGridScroll();
    }
    if(delta%WHEEL_DELTA==0){
        launcherUi.gridWheelRemainder=0;
        scrollGrid(launcherUi.gridLayout.rowStop(launcherUi.gridScrollTarget,-delta/WHEEL_DELTA*rows),true);
        return true;
    }
    // Touchpads and finer wheels send parts of a notch, which move the list by as much of a row.
    launcherUi.gridWheelRemainder+=delta*rows*launcherUi.gridLayout.rowHeight;
    const int movement=launcherUi.gridWheelRemainder/WHEEL_DELTA;
    launcherUi.gridWheelRemainder%=WHEEL_DELTA;
    if(movement)scrollGrid(launcherUi.gridScrollTarget-movement,true);
    return true;
}

bool App::handleWeatherKey(const MSG& msg) {
    if(panel==Panel::weather&&(msg.hwnd==dropdown||IsChild(dropdown,msg.hwnd))&&
        (msg.wParam==VK_LEFT||msg.wParam==VK_RIGHT)){
        scrollWeatherHours(msg.wParam==VK_LEFT?-1:1);
        return true;
    }
    return false;
}

bool composingLauncherText(HWND edit){
    if(GetPropW(edit,launcherImeActive))return true;
    const auto ime=ImmGetContext(edit);
    if(!ime)return false;
    const bool composing=ImmGetCompositionStringW(ime,GCS_COMPSTR,nullptr,0)>0;
    ImmReleaseContext(edit,ime);
    return composing;
}

LRESULT composeOverCue(HWND edit,UINT message,WPARAM w,LPARAM l){
    const bool starts=message==WM_IME_STARTCOMPOSITION;
    if(starts)SetPropW(edit,launcherImeActive,reinterpret_cast<HANDLE>(1));
    const auto result=DefSubclassProc(edit,message,w,l);
    if(!starts)RemovePropW(edit,launcherImeActive);
    if(!GetWindowTextLengthW(edit))InvalidateRect(edit,nullptr,FALSE);
    return result;
}

bool App::handleGridKey(const MSG& msg) {
    const auto key=msg.wParam;
    if(msg.hwnd==find&&composingLauncherText(find))return false;
    if(key=='F'&&(GetKeyState(VK_CONTROL)&0x8000)){SetFocus(find);return true;}
    const auto found=std::find(launcherUi.gridButtons.begin(),launcherUi.gridButtons.end(),msg.hwnd);
    const auto slot=static_cast<size_t>(found-launcherUi.gridButtons.begin());
    const bool tile=slot<launcherUi.visibleGrid.size()&&found!=launcherUi.gridButtons.end();
    if(key==VK_RETURN&&(tile||msg.hwnd==find)&&!launcherUi.visibleGrid.empty()){
        // A held key must never open the first item of the next folder.
        if(!(msg.lParam&(1LL<<30)))openGridItem(tile?slot:0);
        return true;
    }
    if(launcherScreen())return handleScreenKey(msg,tile?launcherUi.gridFirst+slot:SIZE_MAX);
    const auto headed=std::find(launcherUi.gridHeadings.begin(),launcherUi.gridHeadings.end(),msg.hwnd);
    if(msg.hwnd&&headed!=launcherUi.gridHeadings.end()){
        const auto kind=static_cast<int>(headed-launcherUi.gridHeadings.begin());
        if(key==VK_RETURN){
            if(!(msg.lParam&(1LL<<30)))toggleGridSection(kind);
            return true;
        }
        if(key!=VK_DOWN&&key!=VK_UP)return false;
        const auto section=std::find_if(launcherUi.gridSections.begin(),launcherUi.gridSections.end(),
            [kind](const GridSection& entry){return entry.kind==kind;});
        if(section==launcherUi.gridSections.end())return false;
        if(key==VK_UP&&!section->first){SetFocus(find);return true;}
        if(key==VK_DOWN&&section->first>=launcherUi.gridMatches.size())return true;
        focusGridItem(key==VK_UP?section->first-1:section->first);
        return true;
    }
    const int count=static_cast<int>(launcherUi.gridMatches.size());
    if(count==0)return false;
    const int at=static_cast<int>(launcherUi.gridFirst+(tile?slot:0));
    int selected=std::min(at,count-1);
    // Up and down keep the column, across headings and rows that are not full.
    const auto vertical=[&](bool down,int rows){
        for(int row=0;row<rows;++row){
            const auto next=launcherUi.gridLayout.step(static_cast<size_t>(selected),down);
            if(!next){
                if(rows>1)selected=down?count-1:0;
                return row>0;
            }
            selected=static_cast<int>(*next);
        }
        return true;
    };
    if(key==VK_PRIOR||key==VK_NEXT)vertical(key==VK_NEXT,std::max(1,launcherUi.gridLayout.height/launcherUi.gridLayout.rowHeight));
    else if(tile){
        switch(key){
        case VK_LEFT:--selected;break;
        case VK_RIGHT:++selected;break;
        case VK_UP:
            if(!vertical(false,1)){SetFocus(find);return true;}
            break;
        case VK_DOWN:vertical(true,1);break;
        case VK_HOME:selected=0;break;
        case VK_END:selected=count-1;break;
        default:return false;
        }
    }else if(key!=VK_DOWN||msg.hwnd!=find)return false;
    focusGridItem(static_cast<size_t>(std::clamp(selected,0,count-1)));
    return true;
}

void App::focusGridItem(size_t at) {
    if(launcherScreen())scrollGrid(launcherUi.gridPages.pageOf(at),true);
    else scrollGrid(launcherUi.gridLayout.reveal(at,launcherUi.gridOffset),false);
    if(at>=launcherUi.gridFirst&&at-launcherUi.gridFirst<launcherUi.visibleGrid.size())SetFocus(launcherUi.gridButtons[at-launcherUi.gridFirst]);
}

bool App::handleSearchKey(const MSG& msg) {
    if(!find||toolClosing||composingLauncherText(find))return false;
    const auto key=msg.wParam;
    if(key=='F'&&(GetKeyState(VK_CONTROL)&0x8000)){SetFocus(find);return true;}
    if(msg.hwnd!=find&&msg.hwnd!=toolList)return false;
    if(key!=VK_UP&&key!=VK_DOWN&&key!=VK_RETURN)return false;
    const bool changed=windowText(find)!=latestSearch;
    flushSearch();
    // Without its list a search shows no results, and the tiles behind it are not what was typed: Enter must not
    // open the first of them. The next change of the text tries the list again.
    if(!searchVisible()||!toolList)return !windowText(find).empty();
    if(key==VK_RETURN){
        if(!(msg.lParam&(1LL<<30)))openResult();
        return true;
    }
    if(msg.hwnd==toolList)return false; // Native list navigation and LBN_SELCHANGE.
    if(!results.empty()&&!changed){
        const auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
        const auto next=std::clamp(at+(key==VK_DOWN?1:-1),0LL,static_cast<long long>(results.size())-1);
        searchSelectionExplicit=true;
        SendMessageW(toolList,LB_SETCURSEL,next,0);
    }
    return true;
}

bool App::handleInput(const MSG& msg) {
    if(widgetArrangeKey(msg))return true;
    if(watchDebugSequence(msg))return true;
    if(handleSettingsInput(msg))return true;
    if(handleStoreInput(msg))return true;
    if(handleScreenInput(msg))return true;
    if(msg.message==WM_LBUTTONDOWN&&toolType!=Tool::settings&&searchVisible()&&toolList&&msg.hwnd==toolList){
        const auto item=SendMessageW(toolList,LB_ITEMFROMPOINT,0,msg.lParam);
        RECT bounds{};
        if(!HIWORD(item)&&LOWORD(item)<results.size()&&
            SendMessageW(toolList,LB_GETITEMRECT,LOWORD(item),reinterpret_cast<LPARAM>(&bounds))!=LB_ERR&&
            PtInRect(&bounds,POINT{GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)}))
            searchSelectionExplicit=true;
    }
    if((msg.message==WM_MOUSEWHEEL||msg.message==WM_MOUSEHWHEEL)&&msg.hwnd!=dropdown&&
        weatherWheel(msg.message,msg.wParam,msg.lParam))return true;
    if(handleGridWheel(msg))return true;
    if(msg.message==WM_KEYDOWN&&(msg.hwnd==bar||IsChild(bar,msg.hwnd)||msg.hwnd==dropdown||IsChild(dropdown,msg.hwnd)||
        tool&&(msg.hwnd==tool||IsChild(tool,msg.hwnd)))){
        const bool inTool=tool&&(msg.hwnd==tool||IsChild(tool,msg.hwnd));
        if(msg.wParam==VK_RETURN&&isLiveButton(msg.hwnd)&&IsWindowVisible(msg.hwnd)){
            // As for the buttons of plugins below.
            if(!(msg.lParam&(1LL<<30))){pressLive(GetDlgCtrlID(msg.hwnd)-liveButtonBase);syncWidgetShield();}
            return true;
        }
        if(msg.wParam==VK_RETURN&&GetParent(msg.hwnd)==bar){
            const int slot=GetDlgCtrlID(msg.hwnd)-pluginButtonBase;
            if(slot>=0&&slot<pluginBarSlots&&pluginSlots[slot].item.type==PluginItemType::button&&
                IsWindowVisible(msg.hwnd)&&IsWindowEnabled(msg.hwnd)){
                // IsDialogMessage otherwise routes Enter to the bar's default command.
                if(!(msg.lParam&(1LL<<30)))pressPlugin(slot);
                return true;
            }
        }
        if(handleWeatherKey(msg)||wallpaperKey(msg)||mixerKey(msg)||listKey(msg)||noticeKey(msg))return true;
        // Enter in the box that filters the plugins. One that commits composed words is left to the
        // input method.
        if(inTool&&msg.wParam==VK_RETURN&&msg.hwnd==pluginFilterEdit&&!composingLauncherText(msg.hwnd)){
            if(!(msg.lParam&(1LL<<30))){
                settingsCommand(pluginFilterApply,BN_CLICKED);
                // It is a new box after this: the caret goes on at its end.
                if(pluginFilterEdit&&GetFocus()==pluginFilterEdit){
                    const auto end=GetWindowTextLengthW(pluginFilterEdit);
                    SendMessageW(pluginFilterEdit,EM_SETSEL,end,end);
                }
            }
            return true;
        }
        if(msg.wParam==VK_ESCAPE){
            if(inTool&&(msg.hwnd==find||msg.hwnd==pluginFilterEdit)&&composingLauncherText(msg.hwnd))return false;
            if(pluginPane.window&&GetParent(msg.hwnd)==pluginPane.window&&composingLauncherText(msg.hwnd))return false;
            if(inTool&&toolType!=Tool::settings&&find&&!windowText(find).empty())launcherCommand(gridClearId);
            else if(inTool&&toolType==Tool::apps&&!launcherUi.gridFolders.empty())leaveGridFolder();
            else if(inTool)closeTool();
            else if(panel!=Panel::closed)setPanel(Panel::closed);
            return true;
        }
        if(inTool&&toolType!=Tool::settings){
            if((searchVisible()||(msg.hwnd==find&&!windowText(find).empty()))&&handleSearchKey(msg))return true;
            if(toolType==Tool::apps&&!appSearch&&handleGridKey(msg))return true;
        }
    }
    return false;
}

int App::run() {
    for(const auto cls:{barClass,dropdownClass,dockClass,dockIndicatorClass,panelClass,reserveClass,previewClass,tipClass,launcherViewportClass,settingsPaneClass,storeClass}){
        WNDCLASSW c{};c.hInstance=instance();c.lpszClassName=cls;c.lpfnWndProc=callback;
        c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hIcon=LoadIconW(instance(),MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&c))return 2;
    }
    frameClock=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_MODIFY_STATE|SYNCHRONIZE);
    if(!frameClock)frameClock=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    paintReady=SUCCEEDED(BufferedPaintInit());
    LARGE_INTEGER frequency{};
    if(QueryPerformanceFrequency(&frequency))motionFrequency=frequency.QuadPart;
    if(traceCapsule){
        capsuleTrace=std::make_unique<ui::CapsuleTrace>();
        dropdownTrace=std::make_unique<ui::CapsuleTrace>();
    }
    init();
    MSG msg{};
    for(;;){
        if(frameClock&&WaitForSingleObject(frameClock,0)==WAIT_OBJECT_0)animate();
        if(!PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            const DWORD count=frameClock?1u:0u;
            const auto state=MsgWaitForMultipleObjectsEx(count,frameClock?&frameClock:nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(state==WAIT_FAILED)break;
            if(count&&state==WAIT_OBJECT_0)animate();
            continue;
        }
        if(msg.message==WM_QUIT)break;
        if(handleInput(msg))continue;
        if(tool&&(msg.hwnd==tool||IsChild(tool,msg.hwnd))){
            const auto previousFocus=toolType==Tool::settings?GetFocus():nullptr;
            const bool imeEditKey=msg.message==WM_KEYDOWN&&(msg.hwnd==find||msg.hwnd==pluginFilterEdit)&&
                (msg.wParam==VK_ESCAPE||msg.wParam==VK_RETURN)&&composingLauncherText(msg.hwnd);
            if(!imeEditKey&&IsDialogMessageW(tool,&msg)){
                // Dialog processing also dispatches mouse messages. Only reveal newly focused controls.
                if(toolType==Tool::settings){
                    const auto focused=GetFocus();
                    if(focused!=previousFocus)ensureSettingVisible(focused);
                }
                continue;
            }
        }
        if(storeWindow&&(msg.hwnd==storeWindow||IsChild(storeWindow,msg.hwnd))){
            // As above: the keys that end a composition are the input method's.
            const auto previousFocus=GetFocus();
            const bool imeEditKey=msg.message==WM_KEYDOWN&&msg.hwnd==storeSearchEdit&&
                (msg.wParam==VK_ESCAPE||msg.wParam==VK_RETURN)&&composingLauncherText(msg.hwnd);
            if(!imeEditKey&&IsDialogMessageW(storeWindow,&msg)){
                const auto focused=GetFocus();
                if(focused!=previousFocus)ensureSettingVisible(focused);
                continue;
            }
        }
        if(debugUi.views&&(msg.hwnd==debugUi.views||IsChild(debugUi.views,msg.hwnd))){
            if(viewPaneKey(debugUi.viewPane,msg))continue;
            const auto previousFocus=GetFocus();
            if(IsDialogMessageW(debugUi.views,&msg)){
                const auto focused=GetFocus();
                if(focused!=previousFocus)revealViewControl(debugUi.viewPane,focused);
                continue;
            }
        }
        // Tab moves among the buttons of the widget arranging bar.
        if(widgetUi.panel&&(msg.hwnd==widgetUi.panel||IsChild(widgetUi.panel,msg.hwnd))&&IsDialogMessageW(widgetUi.panel,&msg))continue;
        if(widgetUi.toolbar&&IsDialogMessageW(widgetUi.toolbar,&msg))continue;
        if(pluginPane.window&&(msg.hwnd==dropdown||IsChild(dropdown,msg.hwnd))){
            if(viewPaneKey(pluginPane,msg))continue;
            const auto previousFocus=GetFocus();
            if(IsDialogMessageW(dropdown,&msg)){
                const auto focused=GetFocus();
                if(focused!=previousFocus)revealViewControl(pluginPane,focused);
                continue;
            }
        }
        if(msg.hwnd!=bar&&IsChild(bar,msg.hwnd)&&IsDialogMessageW(bar,&msg))continue;
        if(msg.hwnd!=dropdown&&IsChild(dropdown,msg.hwnd)&&IsDialogMessageW(dropdown,&msg))continue;
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    shutdown();
    return static_cast<int>(msg.wParam);
}
} // namespace dx
