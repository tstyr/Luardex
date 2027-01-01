#include "app/app.h"
#include "app/display_area.h"
#include "app/panels/plugin_widgets.h"
#include <shellscalingapi.h>

namespace dx {
ui::Material App::materialFor(bool soft,bool media,float density) const {
    const auto c=palette();
    const bool light=lightTheme();
    auto tint=cfg.wallAccent&&wallpaperTint!=CLR_INVALID?wallpaperTint:ui::mix(c.base,c.accent,.25);
    if(media&&mediaUi.albumTint!=CLR_INVALID)tint=mediaUi.albumTint;
    const auto base=ui::mix(c.base,tint,media?.12:cfg.wallAccent?.045:.015);
    return {ui::mix(c.raised,tint,media?.21:.055),base,
            light?RGB(255,255,255):RGB(222,227,238),tint,light,soft||!cfg.glass,opaque,surfaceOpacity(),density,!systemLight};
}

void App::syncSurface(HWND target) {
    if(target==bar&&barGlass&&IsWindowVisible(bar)){
        if(!barSurface.sync(bar,currentBarRadius(),p(11),materialFor(),ui::SurfaceInput::aboveContent)){
            barGlass=false;
            barSurface.hide();
            SetLayeredWindowAttributes(bar,0,255,LWA_ALPHA);
            RedrawWindow(bar,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
            log(L"Capsule backing unavailable; clipped opaque fallback");
        }
    }else if(target==dropdown&&dropdownGlass&&IsWindowVisible(dropdown)){
        dropdownSurface.setPlates(dropdownPlates());
        if(waveShown())dropdownSurface.setOverlay([this](const ui::OverlayPixels& pixels){paintWave(pixels);});
        else dropdownSurface.setOverlay({});
        if(!dropdownSurface.sync(dropdown,p(panelCorner()),p(9),materialFor(false,panel==Panel::media,panel==Panel::weather?.90f:1.f),ui::SurfaceInput::behindContent,dropdownAlpha())){
            dropdownGlass=false;dropdownSurface.hide();SetLayeredWindowAttributes(dropdown,0,dropdownAlpha(),LWA_ALPHA);
            RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
    }else if(target==dock&&dockGlass&&IsWindowVisible(dock)){
        if(!dockSurface.sync(dock,p(24),p(dockFringe),materialFor(false,false,.16f),ui::SurfaceInput::behindContent)){
            dockGlass=false;InvalidateRect(dock,nullptr,FALSE);log(L"Dock backing unavailable; clipped opaque fallback");
        }
    }
    else if(target==tool && tool && launcherScreen())toolSurface.hide(); // Opaque, with its own picture behind.
    else if(target==tool && tool && (!toolClosing||toolType!=Tool::settings)){
        // Until the settings are there, the backing keeps the step the window has reached; sync() would otherwise
        // show it whole for a frame.
        toolSurface.sync(tool,toolType==Tool::settings?p(ui::panelRadius):lp(ui::panelRadius),toolType==Tool::settings?p(13):lp(13),
            materialFor(true),ui::SurfaceInput::none,toolType!=Tool::settings?launcherOpacity():toolAlpha());
    }
    else if(target==storeWindow && storeWindow && !storeClosing) // Likewise with its step.
        storeSurface.sync(storeWindow,p(ui::panelRadius),p(13),materialFor(true),ui::SurfaceInput::none,storeAlpha());
}

void App::material() {
    launcherUi.gridPictures.clear(); // Drawn in the colours until now.
    DWORD transparency=1,size=sizeof(transparency);
    HIGHCONTRASTW high{sizeof(high)};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(high),&high,0);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"EnableTransparency",RRF_RT_REG_DWORD,nullptr,&transparency,&size);
    DWORD appTheme=1;
    size=sizeof(appTheme);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&appTheme,&size);
    systemLight=appTheme!=0;
    contrast=(high.dwFlags&HCF_HIGHCONTRASTON)!=0;opaque=!transparency||contrast;
    // The colour of the album art for the theme and the contrast as they are now, at once: all is drawn again below.
    const auto ambientBefore=mediaUi.ambientAccent;
    aimAmbientAccent(false);
    if(plugins)plugins->setTheme({lightTheme(),contrast,settledAccent()});
    // The widgets of the desktop keep the accent they were made with, so one that ended here is taken from them.
    if(initialized&&ambientBefore!=mediaUi.ambientAccent)updateWidgets();
    for(const auto& widget:widgetUi.deskWidgets)if(widget->window)InvalidateRect(widget->window,nullptr,FALSE);
    paintKey=lightTheme()?RGB(242,244,247):RGB(36,39,45);
    auto set=[&](HWND surface,BYTE alpha=255) {
        if(!surface)return false;
        auto styles=GetWindowLongPtrW(surface,GWL_EXSTYLE);
        SetWindowLongPtrW(surface,GWL_EXSTYLE,styles|WS_EX_LAYERED);
        DWM_WINDOW_CORNER_PREFERENCE corners=DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(surface,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
        const auto backdrop=DWMSBT_NONE;
        DwmSetWindowAttribute(surface,DWMWA_SYSTEMBACKDROP_TYPE,&backdrop,sizeof(backdrop));
        const MARGINS margins{};
        DwmExtendFrameIntoClientArea(surface,&margins);
        const bool keyed=SetLayeredWindowAttributes(surface,paintKey,alpha,LWA_COLORKEY|LWA_ALPHA)!=FALSE;
        SetWindowPos(surface,nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        RedrawWindow(surface,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        return keyed;
    };
    barGlass=set(bar);dropdownGlass=set(dropdown,contentAlpha(true));dockGlass=set(dock);
    if(dropdown&&!dropdownGlass){
        dropdownSurface.hide();
        SetLayeredWindowAttributes(dropdown,0,dropdownAlpha(),LWA_ALPHA);
    }
    if(dockIndicator){
        SetLayeredWindowAttributes(dockIndicator,0,contrast?255:150,LWA_ALPHA);
        InvalidateRect(dockIndicator,nullptr,FALSE);
    }
    syncSurface(bar); syncSurface(dropdown); syncSurface(dock);
    if(tool&&toolType!=Tool::settings&&!toolStart)presentLauncher();
    else syncSurface(tool);
    syncSurface(storeWindow);
    // The view pane takes its scroll bar theme and metrics when it is made.
    if(panel==Panel::plugin&&pluginPane.window){panelWidgets();layoutDropdown();}
    log(barGlass?L"Glass PBGRA surface; keyed Win32 content":L"Glass surface unavailable; opaque content fallback");
    if(baseBrush)DeleteObject(baseBrush);
    if(cardBrush)DeleteObject(cardBrush);
    baseBrush=CreateSolidBrush(palette().base);cardBrush=CreateSolidBrush(palette().card);
    if(clearBrush)DeleteObject(clearBrush);
    clearBrush=CreateSolidBrush(paintKey);
    syncTip(dockTip);syncTip(trayTip);
    if(preview)InvalidateRect(preview,nullptr,FALSE);
    if(launcherScreen()){stopScreenMotion(false);requestBackdrop();} // In the colours of the theme as it is now.
    if(tool&&toolType==Tool::settings)paintSettings(tool,false);
    else if(tool)RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_ERASE);
    if(storeWindow)paintSettings(storeWindow,false);
    if(initialized)updateWidgets(); // A high-contrast scheme has colours of its own.
}

std::vector<std::pair<std::wstring,std::wstring>> App::shellDisplays() const {
    using Choices=std::vector<std::pair<std::wstring,std::wstring>>;
    Choices screens{{L"",L"メイン ディスプレイ"}};
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR handle,HDC,LPRECT,LPARAM value)->BOOL{
        auto& displays=*reinterpret_cast<Choices*>(value);
        MONITORINFOEXW info{};info.cbSize=sizeof(info);
        if(!GetMonitorInfoW(handle,&info)||(info.dwFlags&MONITORINFOF_PRIMARY))return TRUE;
        const auto path=displayDevicePath(handle);
        if(path.empty())return TRUE;
        DISPLAY_DEVICEW display{sizeof(display)};
        std::wstring label=info.szDevice;
        if(EnumDisplayDevicesW(info.szDevice,0,&display,0)&&*display.DeviceString)
            label=std::wstring(display.DeviceString)+L" ("+label+L")";
        displays.emplace_back(path,std::move(label));
        return TRUE;
    },reinterpret_cast<LPARAM>(&screens));
    return screens;
}

// Before display() when the displays may have changed: keeps the places for those that were connected and takes those
// for the ones that are. True when the settings changed; settleTopology() then follows display(). Windows of other
// programs stay where Windows put them.
bool App::followTopology() {
    auto key=topologyKey(connectedMonitors(displayDevicePath));
    if(key==topologyNow)return false;
    // Unreadable in the middle of a change, the key is empty: until the next message nothing is saved for any displays.
    const auto now=ticks();
    const auto before=std::exchange(topologyNow,std::move(key));
    const auto since=std::exchange(topologySince,now);
    if(!keepsTopology())return false;
    // Windows can pass through other sets on the way. One that was there for a moment only is not worth a place, and a
    // change of the settings during it is saved by settingsChanged().
    if(!before.empty()&&now-since>=3000){
        saveTopologySnapshot(cfg.topologyProfiles,captureTopology(cfg,before));
        if(!settingsSave.unread.newer)settingsSave.changed(bar);
    }
    if(topologyNow.empty()||widgetUi.toolbar)return false; // Or the widgets are being arranged for these displays now.
    const auto current=captureTopology(cfg,topologyNow);
    auto places=current;
    if(!applyTopologySnapshot(cfg.topologyProfiles,topologyNow,places)){
        // At the start only kept in memory: a first run must not write settings by itself.
        if(before.empty())saveTopologySnapshot(cfg.topologyProfiles,current);
        log(L"Display topology "+topologyNow+L" is new");
        return false;
    }
    if(places==current)return false; // As at most starts: nothing to move and nothing to write.
    restoreTopology(places,cfg);
    if(!settingsSave.unread.newer)settingsSave.changed(bar);
    log(L"Display topology "+topologyNow+L" restored");
    return true;
}
// What display() does not reach: the widgets of plugins and the room that is held for the Dock.
void App::settleTopology() {
    syncDeskWidgets();
    applyDockSpace();
}

void App::display() {
    if(readingDisplays)return;
    readingDisplays=true;
    struct Reading { bool& busy; ~Reading(){busy=false;} } reading{readingDisplays};
    if(wallpaper)wallpaper->cancelFade();
    auto old=screen.rcMonitor;
    const auto primary=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    struct Match { const std::wstring& path; HMONITOR monitor{}; } wanted{cfg.shellDisplay};
    if(!cfg.shellDisplay.empty())EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR handle,HDC,LPRECT,LPARAM value)->BOOL{
        auto& match=*reinterpret_cast<Match*>(value);
        if(displayDevicePath(handle)!=match.path)return TRUE;
        match.monitor=handle;
        return FALSE;
    },reinterpret_cast<LPARAM>(&wanted));
    const auto previousMonitor=monitor;
    monitor=wanted.monitor?wanted.monitor:primary;
    MONITORINFOEXW output{};output.cbSize=sizeof(output);
    DWORD refresh{};
    const auto read=[&](HMONITOR handle){
        return GetMonitorInfoW(handle,&output)&&validWorkArea(output.rcMonitor,output.rcWork);
    };
    bool ready=read(monitor);
    if(!ready&&monitor!=primary){monitor=primary;ready=read(monitor);}
    if(ready){
        screen={sizeof(screen),output.rcMonitor,output.rcWork,output.dwFlags};
        DEVMODEW mode{};mode.dmSize=sizeof(mode);
        if(EnumDisplaySettingsW(output.szDevice,ENUM_CURRENT_SETTINGS,&mode))refresh=mode.dmDisplayFrequency;
    }else{
        RECT work{};
        if(!SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0))work={};
        screen=primaryFallback(screen,{GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)},work);
        log(L"Primary monitor unavailable; using fallback display area");
    }
    if(refresh>=30)displayHz=refresh;
    if(previousMonitor&&previousMonitor!=monitor){
        unreserve();
        unreserveDock();
    }
    const auto oldDpi=dpi;
    UINT across{},down{};
    if(SUCCEEDED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&across,&down))&&across)dpi=across;
    else if(const auto found=GetDpiForWindow(bar))dpi=found;
    const auto chosen=appearanceFace();
    const auto face=ui::installedFace(chosen);
    ui::useJapaneseFace(chosen);
    auto make=[&](ui::TypeStyle style) {return CreateFontW(-p(style.size),0,0,0,style.weight,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,face.c_str());};
    auto oldFonts=std::array{font,editFont,bold,smallFont,heading,plainHeading,batteryFont,headline,hero,mono,weatherTemperatureFont,pluginIconFont};
    // Plugins name icons by their code in the Windows icon font.
    pluginIconFont=CreateFontW(-p(17),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe Fluent Icons");
    font=make(typeStyle(1));bold=make(typeStyle(2));smallFont=make(typeStyle(0));
    editFont=ui::createInputFont(chosen,p(typeStyle(1).size),typeStyle(1).weight);
    heading=make(typeStyle(3));hero=make(typeStyle(4));
    plainHeading=make({typeStyle(3).size,FW_NORMAL});
    headline=make(ui::type::headline);
    batteryFont=make({10,FW_NORMAL});
    weatherTemperatureFont=make(typeStyle(5));
    mono=CreateFontW(-p(typeStyle(6).size),0,0,0,typeStyle(6).weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FIXED_PITCH,L"Cascadia Mono");
    mediaUi.measuredWidth=0;pluginSpans.fill(0);
    for (auto& item:barItems) if(item.button) SendMessageW(item.button,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    for(const auto& item:trayUi.buttons)if(item.button)SendMessageW(item.button,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    hoverTray(nullptr);
    hoverDock(-1); // Retire thumbnails and hit areas measured with the previous scale.
    for (HWND ctrl:dockChildren) SendMessageW(ctrl,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    // The settings on their way out would keep the fonts that are deleted below.
    if (tool&&toolClosing&&toolType==Tool::settings) DestroyWindow(tool);
    else if (tool) buildTool(true); // Every control gets the new fonts.
    if (storeWindow&&storeClosing) DestroyWindow(storeWindow);
    else remakeStore();
    if (panel!=Panel::closed) panelWidgets(true);
    refreshDebugFonts();
    layoutDeskWidgets();
    placeWidgetField(); // An open one gets the new font and size.
    for (auto handle:oldFonts) if(handle) DeleteObject(handle);
    log(L"Display "+std::to_wstring(width(screen.rcMonitor))+L"x"+std::to_wstring(height(screen.rcMonitor))+
        L" dpi="+std::to_wstring(dpi)+L" refresh="+std::to_wstring(refresh));
    if(oldDpi!=dpi||!EqualRect(&old,&screen.rcMonitor)){
        // Room that was given up at the old size is worth another try.
        if(topArea.overlay())unreserve();
        if(dockArea.overlay())unreserveDock();
    }
    reserve();
    if(dockRegistered)reserveDock();
    measureBar(); layoutBar(); layoutDropdown(); layoutDock();
    if(initialized)updateDockHover();
    fitControlCenter(); // The panel was built before the bar and the work area had their places.
    fitSettings();
    fitStore();
    fitLauncher(); // Likewise. The work area may follow later, so the next tick looks once more.
    launcherUi.moved=tool&&toolType==Tool::apps;
    RedrawWindow(bar,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
    const int left=GetSystemMetrics(SM_XVIRTUALSCREEN),top=GetSystemMetrics(SM_YVIRTUALSCREEN);
    const RECT desktop{left,top,left+GetSystemMetrics(SM_CXVIRTUALSCREEN),top+GetSystemMetrics(SM_CYVIRTUALSCREEN)};
    const bool moved=!EqualRect(&desktop,&desktopArea);
    desktopArea=desktop;
    // Explorer may resize the desktop windows after this message, so the next tick places them once more.
    if(moved&&initialized)desktopMoved=true;
    if(initialized)updateWidgets(); // Another scale or face.
    if (wallpaper&&wallpaper->active()&&(moved||!EqualRect(&old,&screen.rcMonitor))&&!wallpaper->reconnect(screen.rcMonitor))
        startVideo(video);
}

// Places the windows inside the desktop again. Their positions are relative to the virtual screen.
void App::settleDesktop() {
    desktopMoved=false;
    if(wallpaper&&wallpaper->active()&&!wallpaper->reconnect(screen.rcMonitor)){
        auto path=video;startVideo(path);
    }
    widgets.relayout();updateWidgets();
    syncDeskWidgets(); // Their place and size follow the display.
}

namespace {
constexpr UINT_PTR appBarRetryTimer=1; // On the reserving window itself, which has no other timer.

void removeAppBar(HWND window,bool& registered) {
    APPBARDATA data{sizeof(data),window};
    SHAppBarMessage(ABM_REMOVE,&data);registered=false;
}

// Brings the app bar to data.rc. On AppBarState::Result::overlay the caller removes it. `name` is for the log.
AppBarState::Result settleAppBar(AppBarState& area,APPBARDATA& data,TIMERPROC retry,const wchar_t* name) {
    using Result=AppBarState::Result;
    DWORD error{};
    bool asked{};
    const auto result=area.update(data.rc,[&](const RECT&){
        asked=true;
        SHAppBarMessage(ABM_SETPOS,&data); // Always TRUE; the answer is the rectangle.
        return data.rc;
    },[&](const RECT& room){
        if(SetWindowPos(data.hWnd,HWND_BOTTOM,room.left,room.top,width(room),height(room),SWP_NOACTIVATE))return true;
        error=GetLastError();
        return false;
    },[&](const RECT& room){
        RECT now{};
        return GetWindowRect(data.hWnd,&now)&&EqualRect(&now,&room);
    });
    if(result==Result::retry){
        log(std::wstring(name)+L" work area window not placed: "+std::to_wstring(error)+L"; attempt "+
            std::to_wstring(area.failures())+L" of "+std::to_wstring(AppBarState::limit));
        // Without the timer, the next display or work-area message tries again.
        if(!SetTimer(data.hWnd,appBarRetryTimer,AppBarState::retryMs,retry))area.retryDue();
    }else if(result==Result::overlay)
        log(std::wstring(name)+L" work area window not placed: "+std::to_wstring(error)+L"; released, shown over windows");
    else if(result==Result::unconfirmed&&asked)log(std::wstring(name)+L" work area window stands elsewhere");
    return result;
}
}

// Goes the way of a notification from Explorer, which also lays out the Dock.
void CALLBACK App::retryAppBar(HWND window,UINT,UINT_PTR id,DWORD) {
    KillTimer(window,id);
    auto self=reinterpret_cast<App*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if(!self||self->exiting)return;
    (window==self->dockReservedWindow?self->dockArea:self->topArea).retryDue();
    SendMessageW(window,appbarMessage,ABN_POSCHANGED,0);
}

void App::reserve() {
    if (!reservedWindow||!cfg.reserveTop||safe||exiting||layoutProfile(activeLayout).hideBar) { unreserve(); return; }
    if (topArea.overlay()) return; // Until unreserve(), or another size or scale of the display.
    APPBARDATA data{sizeof(data),reservedWindow,appbarMessage,ABE_TOP};
    if (!registered) registered=SHAppBarMessage(ABM_NEW,&data)!=0;
    if (!registered) return;
    data.rc=screen.rcMonitor; data.rc.bottom=data.rc.top+p(54);
    SHAppBarMessage(ABM_QUERYPOS,&data);
    data.rc.bottom=data.rc.top+p(54);
    if (settleAppBar(topArea,data,retryAppBar,L"Top bar")==AppBarState::Result::overlay)
        removeAppBar(reservedWindow,registered);
}

void App::unreserve() {
    if (reservedWindow) KillTimer(reservedWindow,appBarRetryTimer);
    topArea.reset(); // Also after the fallback, which has removed the app bar already.
    if (registered) removeAppBar(reservedWindow,registered);
}

// The bottom strip for the expanded Dock. Windows releases it by itself if the process dies.
void App::reserveDock() {
    if (!dockReservedWindow) return;
    // The fallback also sets dockSpaceFailed, which keeps callers away. Cleared, the settings ask for another try.
    if (dockArea.overlay()) dockArea.reset();
    APPBARDATA data{sizeof(data),dockReservedWindow,appbarMessage,ABE_BOTTOM};
    if (!dockRegistered) {
        dockRegistered=SHAppBarMessage(ABM_NEW,&data)!=0;
        if (!dockRegistered) { dockSpaceFailed=true; log(L"Dock work area unavailable"); return; }
    }
    data.rc=screen.rcMonitor; data.rc.top=data.rc.bottom-p(67+8+4);
    SHAppBarMessage(ABM_QUERYPOS,&data);
    const LONG edge=shellHidden?screen.rcMonitor.bottom:data.rc.bottom;
    data.rc=dockReservation(data.rc,edge,p(67),p(8),p(4));
    const RECT before=dockReserved;
    if (settleAppBar(dockArea,data,retryAppBar,L"Dock")==AppBarState::Result::overlay) {
        removeAppBar(dockReservedWindow,dockRegistered);
        dockSpaceFailed=true;
    } else if (!EqualRect(&before,&dockReserved))
        log(L"Dock work area reserved "+std::to_wstring(dockReserved.top)+L".."+std::to_wstring(dockReserved.bottom));
}

void App::unreserveDock() {
    if (dockReservedWindow) KillTimer(dockReservedWindow,appBarRetryTimer);
    if (dockArea.overlay()) dockSpaceFailed=false; // Set by the fallback. A refused registration is left alone.
    dockArea.reset();
    if (!dockRegistered) return;
    removeAppBar(dockReservedWindow,dockRegistered);
    log(L"Dock work area released");
}

bool App::recheckRestoredSpace() {
    // Only while the taskbar is shown on request: a hide that waits for a restore has its own record.
    if (!temporaryTray||sessionEnding||exiting) return false;
    const auto result=restoredSpace.check(ticks(),recheckTaskbarSpace);
    if (result==RestoredSpace::Check::expired) log(L"Could not save the restored taskbar state after an Explorer restart");
    return result==RestoredSpace::Check::settled;
}

void App::retryTaskbarRestore() {
    // Showing goes on while a session end is pending; only hiding waits for its outcome.
    if (!trayRestore.remaining||exiting) return;
    const bool initial=trayRestore.remaining==TaskbarRestore::limit;
    const bool space=trayRestore.waitingForSpace;
    trayRestore.attempt(shellHidden,[this](bool explicitlyRequested) {
        const auto restored=tryRestoreTaskbar(explicitlyRequested);
        if(explicitlyRequested&&restored.previousSpace)restoredSpace.remember(*restored.previousSpace,ticks());
        return restored;
    });
    // Explorer handles the show within milliseconds, so the next tick would be a late second look.
    if (initial&&trayRestore.pending) trayRestoreSoon=SetTimer(bar,trayRestoreTimer,60,nullptr)!=0;
    if (!trayRestore.pending||(!space&&trayRestore.waitingForSpace)) {
        if (!trayRestore.pending&&trayRestore.takeHide()) taskbar(true);
        if (!shellHidden) {
            // Work-area messages that arrived before the confirmation still measured from the monitor edge.
            if (dockRegistered) reserveDock();
            layoutDock();
        }
        if (trayUi.started) trayUi.apps.refresh();
    }
    if (!trayRestore.pending&&peekAfterRestore) {
        peekAfterRestore=false;
        trayUi.peek.start(ticks()); SetTimer(bar,trayPeekTimer,400,nullptr);
    }
    if (trayRestore.pending&&!trayRestore.remaining) {
        peekAfterRestore=false;
        log(trayRestore.waitingForSpace?L"Taskbar work area still pending; retry with Ctrl+Alt+Shift+F12":
            L"Taskbar visibility unconfirmed; retry with Ctrl+Alt+Shift+F12");
    }
    // Withheld while the restore was unconfirmed, or while hiding was on and the guard was slow.
    if (!trayRestore.pending&&initialized) reportHealth();
}

// For the paths that wait for the result. A success also ends a restore that is still being retried.
bool App::restoreTaskbarNow() {
    const bool restored=restoreTaskbar(trayRestore.pending&&trayRestore.explicitShow);
    if (restored) {
        trayRestore.finish();
        if (initialized) reportHealth(); // Confirmed here instead of by a retry.
    }
    return restored;
}

// Called from timers only. A rebuild replaces every control, so a pressed one or a search being typed comes
// first. A search that is only left in the box is carried over.
void App::refreshRestoreNote() {
    if (!tool||toolType!=Tool::settings||page!=12||restoreNote==trayRestore.status()) return;
    rebuildSettingsPage();
}
// For a change that comes by itself. False: something is being pressed or searched for, so try again later.
bool App::rebuildSettingsPage() {
    const int length=find?GetWindowTextLengthW(find):0;
    if (GetCapture()||(length>0&&GetFocus()==find)) return false;
    std::wstring typed(static_cast<size_t>(length)+1,L'\0');
    if (find) GetWindowTextW(find,typed.data(),length+1);
    buildTool();
    if (find&&length>0&&windowText(find)!=typed.c_str()) SetWindowTextW(find,typed.c_str());
    return true;
}

void App::taskbar(bool hide,bool explicitlyRequested) {
    if (hide&&(safe||noTaskbar)&&(trayRestore.pending||sessionEnding)) return;
    peekAfterRestore=false;
    // Any other show or hide, recovery included, takes over from a temporary show.
    trayUi.peek.cancel(); KillTimer(bar,trayPeekTimer);
    if (!hide) {KillTimer(bar,trayHideCheckTimer);trayHideChecks=0;trayHideWaits=false;}
    if (hide&&(trayRestore.pending||sessionEnding)) {
        // Remembered, not dropped: it runs once the restore is confirmed or the session end is cancelled.
        temporaryTray=false;
        if (sessionEnding) sessionRehide=true;
        else if (trayRestore.deferHide()) {
            ++hideFailures; // Bounds the periodic check, which can end up here too.
            retryTaskbarRestore();
        } else if (!hideFailures) hideFailures=1; // Lets the periodic check resume if the attempts run out.
        return;
    }
    if (!hide) {
        temporaryTray=true; hideFailures=0;
        trayRestore.hideAfter=false;
        trayRestore.begin(explicitlyRequested);
        retryTaskbarRestore(); // Also reports a withheld update health once the taskbar is confirmed.
        return;
    }
    if (safe||noTaskbar||shellHidden) return;
    restoredSpace.forget();
    guard=recovery.start(); // Keeps a running guard; replaces one that exited since the last tick.
    if (!guard) { ++hideFailures; log(L"Guard unavailable; taskbar unchanged"); return; }
    temporaryTray=false;
    // Before hiding: turning auto-hide on shows the taskbar for a moment.
    const bool spaceReleased=recovery.releaseTaskbarSpace();
    if (!spaceReleased) log(L"Taskbar space unavailable; taskbar hide skipped");
    shellHidden=spaceReleased&&recovery.hideTaskbar();
    if (shellHidden) {
        // Hiding the primary taskbar can make Explorer show a secondary taskbar again.
        trayHideChecks=trayHideCheckMost;
        if (FindWindowW(L"Shell_SecondaryTrayWnd",nullptr)&&!SetTimer(bar,trayHideCheckTimer,trayHideCheckMs,nullptr))
            log(L"Unable to schedule the secondary taskbar check");
    } else {
        trayRestore.begin(false);
        retryTaskbarRestore();
    }
    hideFailures=shellHidden?0:hideFailures+1; // The periodic check tries a failed hide a few more times.
    layoutDock();
    // Withheld at start-up while the guard was slow. Every way to hide the taskbar comes through here.
    // After a failed hide it stays withheld until retryTaskbarRestore() confirms the taskbar.
    if (initialized) reportHealth();
}

void App::reconnect() {
    const auto current=shellSnapshot();
    const auto change=shellChange(explorer,current);
    // A plugin widget has no window, or no desktop behind it, after Explorer went away.
    if (std::any_of(widgetUi.deskWidgets.begin(),widgetUi.deskWidgets.end(),[](const auto& widget){
            return !widget->window||!IsWindow(GetWindow(widget->window,GW_OWNER));
        })) syncDeskWidgets();
    if (change==ShellChange::none) return;
    explorer=current;
    const bool restarted=change==ShellChange::restarted;
    log(restarted?L"Explorer restarted":L"Taskbar windows changed");
    if(trayUi.started)trayUi.apps.refresh();
    if(restarted){
        restoredSpace.explorerRestarted(ticks());
        recheckRestoredSpace(); // The restore below follows in any case. Until it succeeds, each tick asks again.
    }
    // Shown and hidden again so that the journal covers every taskbar there is now.
    // Preserve an explicit show request across a replacement Explorer.
    trayRestore.begin(false);
    retryTaskbarRestore();
    if (restarted) {
        // A new Explorer knows neither app bar; updateDockSpace() registers the Dock's again. Removing
        // first is harmless there, and never leaves a registration behind that we no longer track.
        unreserve(); reserve();
        unreserveDock(); dockSpaceFailed=false; dockSpace.reset();
        hideFailures=0;
    } else reserve();
    // An exited guard is left to the periodic check, which shows the tray instead of replacing the guard.
    if (cfg.hideTaskbar&&!temporaryTray&&!sessionEnding&&(!guard||recovery.healthy())) {
        taskbar(true); // Waits for both restores to be confirmed.
    }
    refreshDockVisibility();
    if (wallpaper&&!video.empty()&&(!wallpaper->active()||!wallpaper->reconnect(screen.rcMonitor))) {
        auto path=video; startVideo(path);
        // The new desktop may not be ready yet.
        videoRetries=wallpaper->active()?0:3;
    }
}
} // namespace dx
