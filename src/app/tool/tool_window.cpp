#include "app/app.h"

namespace dx {
namespace {
constexpr int launcherRise=10; // How far below its place the launcher starts.
LRESULT CALLBACK moduleOrderWheel(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_MOUSEWHEEL){
        // With every row in sight the wheel is for the page behind the list.
        RECT client{};GetClientRect(hwnd,&client);
        if(SendMessageW(hwnd,LB_GETCOUNT,0,0)*SendMessageW(hwnd,LB_GETITEMHEIGHT,0,0)<=client.bottom)
            return SendMessageW(GetParent(hwnd),msg,w,l);
        // Use one row per detent. Keep partial deltas without basing travel on input timing.
        const int delta=static_cast<int>(static_cast<INT_PTR>(context))+GET_WHEEL_DELTA_WPARAM(w);
        if(SetWindowSubclass(hwnd,moduleOrderWheel,key,static_cast<DWORD_PTR>(static_cast<INT_PTR>(delta%WHEEL_DELTA)))){
            const int steps=delta/WHEEL_DELTA;
            SCROLLINFO scroll{sizeof(scroll),SIF_RANGE|SIF_PAGE|SIF_POS};
            if(steps&&GetScrollInfo(hwnd,SB_VERT,&scroll)){
                const int last=std::max(scroll.nMin,scroll.nMax-std::max(0,static_cast<int>(scroll.nPage)-1));
                SendMessageW(hwnd,LB_SETTOPINDEX,std::clamp(scroll.nPos-steps,scroll.nMin,last),0);
            }
            return 0;
        }
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,moduleOrderWheel,key);
    return DefSubclassProc(hwnd,msg,w,l);
}
}

// The part of the primary work area that the bar and the Dock leave free: they lie over it unless they reserve
// it. Nothing where the launcher would not fit between the two.
std::optional<RECT> App::launcherRoom() const {
    RECT room=screen.rcWork,edge{};
    if(bar&&GetWindowRect(bar,&edge))room.top=std::max(room.top,edge.bottom);
    if(dock&&!IsRectEmpty(&dockRect))room.bottom=std::min(room.bottom,dockRect.top);
    if(height(room)<p(300)+p(24))return std::nullopt; // Too low for a useful list.
    return room;
}

RECT App::toolPlacement(Tool type,const RECT& work) const {
    // The whole screen, also under the bar and the Dock, which stay in front of it.
    if(type==Tool::apps&&launcherUi.full)return screen.rcMonitor;
    const bool settings=type==Tool::settings;
    if(settings){
        // Like the windowed launcher, settings must fit beneath the bar even when it reserves no work area.
        const auto room=settingsRoom(nullptr);
        const auto size=ui::settingsWindowSize({settingsSize.cx,settingsSize.cy},{width(room),height(room)},
            [this](int value){return p(value);});
        const int x=room.left+(width(room)-size.width)/2,y=room.top+(height(room)-size.height)/2;
        return {x,y,x+size.width,y+size.height};
    }
    const int wide=lp(type==Tool::search?668:cfg.launcherWidth);
    const int tall=lp(type==Tool::search?450:cfg.launcherHeight);
    const int margin=lp(24);
    const int w=std::max(1,std::min(wide,width(work)-margin));
    int h=std::max(1,std::min(tall,height(work)-margin));
    const int x=work.left+(width(work)-w)/2;
    int y=work.top+(height(work)-h)/(type==Tool::search?3:2);
    if(type==Tool::apps&&cfg.launcherPosition!=1){
        if(const auto room=launcherRoom()){
            h=std::min(h,height(*room)-lp(24));
            y=cfg.launcherPosition==0?room->top+lp(12):room->bottom-lp(12)-h;
        } // Otherwise it stays in the middle.
    }
    return {x,y,x+w,y+h};
}

RECT App::settingsRoom(HWND window) const {
    if(window){
        const auto display=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
        MONITORINFO current{sizeof(current)};
        if(display!=monitor&&GetMonitorInfoW(display,&current))return current.rcWork;
    }
    return launcherRoom().value_or(screen.rcWork);
}

void App::fitSettings() {
    RECT bounds{};
    if(!tool||toolType!=Tool::settings||toolClosing||settingsResizing||IsIconic(tool)||!GetWindowRect(tool,&bounds))return;
    const auto room=settingsRoom(tool);
    const auto size=ui::settingsWindowSize({settingsSize.cx,settingsSize.cy},{width(room),height(room)},
        [this](int value){return p(value);});
    // Keep the position chosen by the user where it still fits after the display changes.
    const auto x=std::clamp(bounds.left,room.left,std::max(room.left,room.right-size.width));
    const auto y=std::clamp(bounds.top,room.top,std::max(room.top,room.bottom-size.height));
    const RECT wanted{x,y,x+size.width,y+size.height};
    if(!EqualRect(&bounds,&wanted))SetWindowPos(tool,nullptr,x,y,size.width,size.height,SWP_NOZORDER|SWP_NOACTIVATE);
}

// Where the bar and the Dock are is known only after the display change. The Dock coming and going does not
// move an open launcher.
void App::fitLauncher() {
    if(!tool||toolType!=Tool::apps||toolClosing)return;
    const auto wanted=toolPlacement(toolType,screen.rcWork);
    if(launcherScreen()){
        // Its window is the screen; what moves is the room that the bar and the Dock leave in it.
        const auto room=launcherContent();
        if(!EqualRect(&wanted,&toolFinal)||!EqualRect(&room,&launcherUi.screenContent))buildTool();
        return;
    }
    if(!EqualRect(&wanted,appSearch?&launcherUi.browserBounds:&toolFinal))buildTool();
}

void App::showTool(Tool type) {
    const auto began=std::chrono::steady_clock::now();
    if(requestedPanel!=Panel::closed)setPanel(Panel::closed);
    if(tool&&toolType==Tool::apps&&type==Tool::apps&&toolClosing&&gridMotionEnabled()){
        toolClosing=false;startLauncherMotion();
        fillResults(); // Closing gave up the files and the plugins, so they are asked again.
        if(launcherScreen()&&!launcherUi.backdropPicture.bitmap&&!launcherUi.backdropAsked)requestBackdrop(); // It came too late to be kept.
        // A click elsewhere may have closed it. Without the foreground it takes no typing and no outside click.
        SetForegroundWindow(tool);
        if(find)SetFocus(find);
        return;
    }
    // Where the user works, for the search. Asked before the window that is there goes.
    const auto foreground=GetForegroundWindow();
    const auto display=MonitorFromWindow(!tool&&foreground?foreground:tool,MONITOR_DEFAULTTOPRIMARY);
    if(tool&&toolType!=type)dropTool();
    const bool fresh=tool==nullptr;
    // The settings asked for again while they leave come back from where they are.
    const bool returning=tool&&toolClosing&&toolStart&&toolType==Tool::settings&&type==Tool::settings&&settingsMotion();
    endToolFade(); // Its image belongs to what the window showed until now.
    stopScreenMotion(false);
    toolType=type;
    launcherUi.full=type==Tool::apps&&cfg.launcherStyle==launcher::styleScreen;
    launcherUi.opened|=launcherUi.full;
    if(!tool)tool=window(panelClass,L"Luardex",WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN,
        WS_EX_APPWINDOW|WS_EX_LAYERED,p(780),p(649));
    if(!tool)return;
    endSearchSources();
    toolClosing=false;latestSearch.clear();searchSelectionExplicit=false;launcherUi.gridOffset=launcherUi.gridScrollTarget=0;
    appSearch=false;launcherUi.browserBounds={};
    searchReveal.reset();searchRevealAmount=1.;
    launcherUi.gridFilter=launcher::Filter::all;launcherUi.gridOrder=static_cast<launcher::Order>(cfg.launcherOrder);launcherUi.gridFolders.clear();
    KillTimer(bar,searchTimer);
    SetWindowTextW(tool,uiText(type==Tool::settings?L"Luardex 設定":type==Tool::search?
        L"Luardex 検索":L"Luardex アプリ一覧").c_str());
    const auto style=GetWindowLongPtrW(tool,GWL_STYLE);
    SetWindowLongPtrW(tool,GWL_STYLE,type==Tool::settings?style|WS_THICKFRAME:style&~WS_THICKFRAME);
    const COLORREF border=DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(tool,DWMWA_BORDER_COLOR,&border,sizeof(border));
    const auto corners=DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(tool,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
    RECT work=screen.rcWork;
    launcherDpi=type==Tool::settings?0:dpi;
    if(type==Tool::search){
        // The search opens where the user works, at the scale of that display.
        MONITORINFO chosen{sizeof(chosen)};
        if(GetMonitorInfoW(display,&chosen))work=chosen.rcWork;
        // Asked of our own window: one of a program that is not aware of the scale would always say 96.
        if(fresh)SetWindowPos(tool,nullptr,work.left,work.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        if(const auto scale=GetDpiForWindow(tool))launcherDpi=scale;
    }
    if(!returning||!GetWindowRect(tool,&toolFinal))toolFinal=toolPlacement(type,work);
    const int w=width(toolFinal),h=height(toolFinal),x=toolFinal.left,y=toolFinal.top;
    if(launcherUi.full){
        SetWindowRgn(tool,nullptr,FALSE);
        toolSurface.hide();
        // A window as large as the screen would send the taskbar of Windows behind everything, as a game does.
        if(!SetPropW(tool,launcherNonRude,reinterpret_cast<HANDLE>(1)))log(L"Launcher could not be marked as not full screen");
        launcherUi.screenKeep=SIZE_MAX;launcherUi.gridWheel.reset();
        requestBackdrop();
    }else{
        RemovePropW(tool,launcherNonRude);
        releaseBackdrop();
        crop(tool,w,h,type==Tool::settings?p(ui::panelRadius):lp(ui::panelRadius));
    }
    launcherUi.started.reset();launcherUi.alpha=launcherUi.alphaFrom=1.;
    // Windows works out what is visible again for every control added to a window on screen, which took
    // over 100 ms for the launcher. It stays hidden until its controls are in place.
    const bool launcher=fresh&&type!=Tool::settings;
    // Settings that do not fade in are there in one frame. Shown first, they were an empty window until then.
    const bool atOnce=fresh&&type==Tool::settings&&!settingsMotion();
    if(launcher){
        toolStart=0;launcherUi.alpha=launcherUi.alphaFrom=0.;
        SetLayeredWindowAttributes(tool,0,0,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y+(launcherUi.full?0:lp(launcherRise)),w,h,SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }else if(atOnce){
        toolStart=0;
        SetLayeredWindowAttributes(tool,0,0,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y,w,h,SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }else if(fresh||returning){
        // The settings only fade in. Their content does not move: every control would be painted again for each step.
        toolStart=ticks();toolAlphaFrom=returning?toolAlpha():BYTE{0};
        SetLayeredWindowAttributes(tool,0,toolAlphaFrom,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y,w,h,SWP_SHOWWINDOW|SWP_FRAMECHANGED);
        toolSurface.present(toolFinal,toolAlphaFrom);
        if(!SetTimer(bar,toolTimer,10,nullptr)){
            toolStart=0;
            SetLayeredWindowAttributes(tool,0,255,LWA_ALPHA);
            toolSurface.present(toolFinal,255);
        }
    }else{
        toolStart=0;
        SetLayeredWindowAttributes(tool,0,255,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y,w,h,SWP_SHOWWINDOW|SWP_FRAMECHANGED);
    }
    const bool measure=launcher&&type==Tool::apps&&dataProfile()==DataProfile::development;
    const auto building=measure?std::chrono::steady_clock::now():began;
    buildTool();
    const auto built=measure?std::chrono::steady_clock::now():began;
    if(launcher){
        awaitBackdrop();
        const auto backdropDone=measure?std::chrono::steady_clock::now():began;
        SetWindowPos(tool,HWND_TOP,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
        SetForegroundWindow(tool);
        if(find)SetFocus(find);
        const auto focused=measure?std::chrono::steady_clock::now():began;
        // Paint while still transparent so that the fade starts from a complete launcher.
        const bool singlePassGrid=launcherScreen()&&!appSearch&&!launcherUi.visibleGrid.empty()&&!launcherUi.screenVeil&&
            launcherUi.gridViewport&&IsWindowVisible(launcherUi.gridViewport);
        if(singlePassGrid){
            RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_VALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
            InvalidateRect(tool,nullptr,FALSE);
            for(const auto ctrl:toolChildren){
                if(!ctrl||ctrl==launcherUi.gridViewport||ctrl==launcherUi.gridTooltip||!IsWindowVisible(ctrl))continue;
                InvalidateRect(ctrl,nullptr,ctrl==find||ctrl==toolList);
            }
            RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
            InvalidateRect(launcherUi.gridViewport,nullptr,FALSE);
            paintGridPage();
            if(GetUpdateRect(launcherUi.gridViewport,nullptr,FALSE))
                RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        }else{
            RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
            RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        }
        GdiFlush();
        if(measure){
            const auto painted=std::chrono::steady_clock::now();
            const auto ms=[](auto from,auto to){
                return std::to_wstring(std::chrono::duration_cast<std::chrono::milliseconds>(to-from).count());
            };
            size_t loading{};
            {std::lock_guard lock(index.mutex);loading=index.pending.size();}
            log(L"Launcher opened in "+ms(began,painted)+L" ms, icons to load "+std::to_wstring(loading)+
                (launcherUi.backdropPicture.bitmap?L", backdrop ready":launcherUi.backdropAsked?L", backdrop late":L", no backdrop"));
            log(L"Launcher stages (ms): window "+ms(began,building)+L", controls "+ms(building,built)+
                L", focus "+ms(backdropDone,focused)+L", backdrop "+ms(built,backdropDone)+L", paint "+ms(focused,painted));
        }
        if(gridMotionEnabled())startLauncherMotion();
        else finishLauncherMotion();
        if(type==Tool::apps)refreshDockVisibility();
        return;
    }
    if(atOnce)SetWindowPos(tool,HWND_TOP,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE);
    SetForegroundWindow(tool);
    if(find)SetFocus(find);
    if(type==Tool::apps)refreshDockVisibility();
    if(type!=Tool::settings)presentLauncher();
    if(type==Tool::settings&&toolStart){
        // Building took longer than a part of the fade, which therefore begins now, with the page painted.
        RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        GdiFlush();
        toolStart=ticks();
    }
    if(atOnce){
        RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        GdiFlush();
        SetLayeredWindowAttributes(tool,0,255,LWA_ALPHA);
        toolSurface.present(toolFinal,255);
    }
}

// The window goes at once, for one of another kind. The launcher, the search and the settings differ in size, in
// shape and in what lies behind them. A window on screen that was turned from one into the other could be seen in
// between, until its new content was built: the settings in the corner of a black screen, or a piece of the
// launcher in the frame of the settings.
void App::dropTool() {
    // The app stays in front meanwhile. Windows would not let it bring the new window there otherwise.
    if(GetForegroundWindow()==tool)SetForegroundWindow(bar);
    DestroyWindow(tool);
}

void App::closeTool() {
    if(!tool||toolClosing)return;
    KillTimer(bar,searchTimer);
    endSearchSources();
    endToolFade();
    endGridFade();
    if(toolType==Tool::settings){
        closeSettingChoices();
        leaveGallery(); // Now, not once the window has faded out.
        if(!IsWindowVisible(tool)||!settingsMotion()||exiting){DestroyWindow(tool);return;}
        toolAlphaFrom=toolAlpha(); // A window that is still arriving leaves from where it is.
        toolClosing=true;toolStart=ticks();
        if(!SetTimer(bar,toolTimer,10,nullptr))DestroyWindow(tool);
        return;
    }
    if(!gridMotionEnabled()){DestroyWindow(tool);return;}
    toolClosing=true;
    startLauncherMotion();
}

BYTE App::toolAlpha() const {
    BYTE alpha=255;DWORD flags=0;
    return GetLayeredWindowAttributes(tool,nullptr,&alpha,&flags)&&(flags&LWA_ALPHA)?alpha:BYTE{255};
}

// The settings window arriving or leaving. The material behind it follows, or it would be an empty panel.
void App::animateTool() {
    const FrameScope probe{*this};
    if(!tool||!toolStart){KillTimer(bar,toolTimer);return;}
    const int duration=toolClosing?ui::motion::close:ui::motion::open;
    const double progress=std::min(1.0,motionSince(toolStart)/static_cast<double>(duration));
    const double amount=ui::ease(progress);
    const auto alpha=static_cast<BYTE>(std::lround(std::lerp(toolAlphaFrom,toolClosing?0.:255.,amount)));
    SetLayeredWindowAttributes(tool,0,alpha,LWA_ALPHA);
    // The window may have been dragged since it was placed.
    if(RECT bounds{};GetWindowRect(tool,&bounds))toolSurface.present(bounds,alpha);
    if(progress>=1){
        toolStart=0;KillTimer(bar,toolTimer);
        if(toolClosing)DestroyWindow(tool);
    }
}

// Motion of the whole window or page. In safe mode, and over Remote Desktop unless the user has asked for it,
// every change is immediate.
bool App::settingsMotion() const {
    return animationsEnabled()&&!safe&&!remoteStill();
}

void App::startLauncherMotion() {
    launcherUi.alphaFrom=launcherUi.alpha;
    launcherUi.started.emplace().start(std::chrono::steady_clock::now());
    scheduleFrame();
    if(!frameArmed){finishLauncherMotion();return;}
    if(launcherScreen()){
        startScreenShow();
        // Painting the picture of the page is not part of the movement: it starts when the picture is there.
        if(launcherUi.started)launcherUi.started->start(std::chrono::steady_clock::now());
    }
}

void App::animateLauncher() {
    if(!launcherUi.started)return;
    const double age=launcherUi.started->age(std::chrono::steady_clock::now());
    // What covers the screen gets more time than a window (graphics/motion.h).
    const double duration=(launcherScreen()?toolClosing?ui::motion::stageOut:ui::motion::show:
        toolClosing?launcher::hideMs:launcher::showMs)*100./cfg.launcherSpeed;
    const double progress=age*motionSpeed/duration;
    if(progress>=1.){finishLauncherMotion();return;}
    launcherUi.alpha=std::lerp(launcherUi.alphaFrom,toolClosing?0.:1.,ui::ease(progress));
    presentLauncher();
}

void App::finishLauncherMotion() {
    launcherUi.started.reset();
    if(launcherScreen())stopScreenMotion(!toolClosing);
    if(toolClosing){DestroyWindow(tool);return;}
    launcherUi.alpha=1.;
    presentLauncher();
}

// The material behind the content fades and moves with it. Shown at once, it would be an empty panel.
void App::presentLauncher() {
    if(launcherScreen()){
        // Opaque and in its place: only how much of it shows changes.
        SetLayeredWindowAttributes(tool,0,launcherOpacity(),LWA_ALPHA);
        return;
    }
    RECT bounds=toolFinal;
    OffsetRect(&bounds,0,static_cast<int>((1-launcherUi.alpha)*lp(toolClosing?6:launcherRise)));
    toolSurface.present(bounds,launcherOpacity());
    const bool translucent=cfg.glass&&!opaque&&!safe&&!GetSystemMetrics(SM_REMOTESESSION);
    const auto opacity=static_cast<BYTE>(std::lround(launcherUi.alpha*(translucent?248.:255.)));
    SetLayeredWindowAttributes(tool,0,opacity,LWA_ALPHA);
    SetWindowPos(tool,nullptr,bounds.left,bounds.top,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
}

// Keeps the current look of the settings window above it while it changes underneath. A duration of
// 0 removes the image as soon as the new look is painted, so it appears in one frame, not in parts.
void App::beginToolFade(int duration) {
    if(!tool||toolType!=Tool::settings||!IsWindowVisible(tool)||toolStart||toolClosing||exiting)return;
    if(!animationsEnabled())duration=0;
    toolFadeArea={}; // Whoever changes only a part says so afterwards.
    if(toolFadePending){toolFadeLength=std::max(toolFadeLength,duration);return;}
    if(!toolFade.capture(tool,p(ui::panelRadius))||!toolFade.show(1)){
        static bool reported;
        if(!std::exchange(reported,true))log(L"Settings transition image unavailable; drawing directly");
        endToolFade();
        return;
    }
    KillTimer(bar,toolFadeTimer);toolFadeStart=0;toolFadeLength=duration;
    // Posted messages come before WM_PAINT, so this runs once the change has been applied.
    toolFadePending=PostMessageW(bar,toolFadeReady,0,0)!=FALSE;
    if(!toolFadePending)endToolFade();
}

void App::startToolFade() {
    toolFadePending=false;
    if(!tool||!toolFade.active()){endToolFade();return;}
    // Finish the new look under the image before it is removed.
    RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    GdiFlush();
    if(toolFadeLength<=0){endToolFade();return;}
    // Only what changes fades. The sidebar is already right, and the plate in it is on its way.
    if(!IsRectEmpty(&toolFadeArea)){toolFade.limit(toolFadeArea);toolFade.show(1);}
    toolFadeStart=ticks();
    if(!SetTimer(bar,toolFadeTimer,10,nullptr))endToolFade();
}

void App::animateToolFade() {
    const FrameScope probe{*this};
    if(!tool||!toolFadeStart){endToolFade();return;}
    const double progress=static_cast<double>(motionSince(toolFadeStart))/std::max(1,toolFadeLength);
    if(progress>=1||!toolFade.show(1-ui::ease(progress)))endToolFade();
}

void App::endToolFade() {
    KillTimer(bar,toolFadeTimer);
    toolFadeStart=0;toolFadeLength=0;toolFadePending=false;toolFadeArea={};
    toolFade.reset();
}

void App::buildTool() {
    if(!tool||(toolClosing&&toolType==Tool::settings))return; // The settings leave with what they show.
    closeSettingChoices(true);
    const auto focused=GetFocus();
    const int focusId=IsChild(tool,focused)?GetDlgCtrlID(focused):0;
    // WM_SETREDRAW would clear WS_VISIBLE, and DWM would then show no window for a frame. Nothing
    // paints until the message loop runs, so the controls are replaced and then painted at once.
    const bool settings=toolType==Tool::settings&&IsWindowVisible(tool);
    if(settings){
        // A new page crossfades; the same page built again appears in one frame.
        const bool turning=settingsBuiltPage>=0&&page!=settingsBuiltPage&&settingsMotion();
        beginToolFade(turning?ui::motion::change:0);
        if(turning&&toolFadePending){
            GetClientRect(tool,&toolFadeArea);
            toolFadeArea.left=p(ui::settingsFrame::sidebar)+1;
        }
    }
    settingsBuilding=settings;
    for(auto* pane:{&settingsBody,&settingsNav}){
        if(pane->window)DestroyWindow(pane->window);
        pane->window=nullptr;pane->sections.clear();pane->rules.clear();pane->dragOffset=-1;
        pane->scrollHover=false;
        pane->motion={};
    }
    settingsRows.clear();settingsLinks.clear();
    // Keep the list itself through a display change so that its focus, selection and scroll position survive.
    const auto searchList=toolType!=Tool::settings&&!toolClosing&&searchVisible()?toolList:nullptr;
    searchPress.reset();
    // The page with the first item on screen is shown again, however many items the new layout puts on a page.
    if(launcherScreen()&&launcherUi.gridViewport&&!appSearch&&!launcherUi.visibleGrid.empty())launcherUi.screenKeep=launcherUi.gridFirst;
    endScreenPress();
    for(auto ctrl:toolChildren)if(ctrl!=searchList&&IsWindow(ctrl))DestroyWindow(ctrl);
    launcherUi.gridButtons.clear();launcherUi.gridHeadings.fill(nullptr);launcherUi.gridDots.clear();
    // The fonts may be new ones: the font of the names and the pictures of the tiles are made from them again.
    if(launcherUi.screenLabel.face)DeleteObject(launcherUi.screenLabel.face);
    launcherUi.screenLabel={};
    clearScreenTiles();
    launcherUi.gridViewport=launcherUi.gridScroll=launcherUi.gridTooltip=nullptr;launcherUi.gridBindingsDirty=true;
    stopGridScroll();
    stopLauncherFades();
    toolChildren.clear();find=nullptr;toolList=searchList;gameEdit=nullptr;ruleEdit=nullptr;cityEdit=nullptr;pluginFilterEdit=nullptr;
    if(toolType==Tool::settings)releaseLauncherFonts();
    else{
        if(toolType==Tool::apps)launcherDpi=dpi; // It opens beside the bar and the Dock.
        updateLauncherFonts();
    }
    if(searchList){
        toolChildren.push_back(searchList);
        searchHover=-1;
        SendMessageW(searchList,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        SendMessageW(searchList,LB_SETITEMHEIGHT,0,lp(launcher::searchRowHeight));
    }
    galleryButtons.clear();
    // The scale or the display may have changed while the launcher stayed open: the window follows.
    if(toolType==Tool::apps&&!toolClosing){
        const auto wanted=toolPlacement(toolType,screen.rcWork);
        if(launcherScreen()){
            if(!EqualRect(&wanted,&toolFinal)){
                toolFinal=wanted;
                SetWindowPos(tool,nullptr,wanted.left,wanted.top,width(wanted),height(wanted),SWP_NOZORDER|SWP_NOACTIVATE);
            }
            requestBackdrop(); // Its size or the colours of the theme may be new.
        }
        else if(appSearch){
            launcherUi.browserBounds=wanted; // The results take their place from it once they are listed.
            // On the display of the window, so it goes there first when the displays have changed.
            if(MonitorFromWindow(tool,MONITOR_DEFAULTTONEAREST)!=MonitorFromRect(&wanted,MONITOR_DEFAULTTONEAREST)){
                SetWindowPos(tool,nullptr,wanted.left,wanted.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
                OffsetRect(&toolFinal,wanted.left-toolFinal.left,wanted.top-toolFinal.top);
            }
        }
        else if(!EqualRect(&wanted,&toolFinal)){
            toolFinal=wanted;
            crop(tool,width(wanted),height(wanted),lp(ui::panelRadius));
            SetWindowPos(tool,nullptr,wanted.left,wanted.top,width(wanted),height(wanted),SWP_NOZORDER|SWP_NOACTIVATE);
            syncSurface(tool);
        }
    }
    // The launcher has no close button: Esc and a click elsewhere close it.
    if(toolType==Tool::settings)toolChildren.push_back(button(tool,L"閉じる",setting+98,0,0,1,1));
    if(toolType==Tool::settings) {
        buildSettings();
        if(settingsBody.window){
            const auto order=GetDlgItem(settingsBody.window,setting+92);
            if(order&&!SetWindowSubclass(order,moduleOrderWheel,0,0))log(L"Could not set the module list scroll handler");
        }
        settingsBuilding=false;
        // RDW_FRAME and RDW_ERASE: the controls were moved without redrawing, list frames included.
        if(settings)RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        startSettingsPlate();
        if(focusId){
            auto replacement=GetDlgItem(tool,focusId);
            if(!replacement&&settingsNav.window)replacement=GetDlgItem(settingsNav.window,focusId);
            if(!replacement&&settingsBody.window)replacement=GetDlgItem(settingsBody.window,focusId);
            if(replacement){SetFocus(replacement);ensureSettingVisible(replacement);}
        }
    }
    else if(toolType==Tool::apps)buildLauncher();
    else {
        buildSearchField();
        toolChildren.push_back(button(tool,L"閉じる",setting+98,0,0,1,1));
        if(!toolList)buildSearchList();
        indexApps();
        fillResults();
    }
    if(toolType!=Tool::settings){
        // The new search field precedes the results, just as when both are created together.
        if(searchList&&!SetWindowPos(searchList,HWND_BOTTOM,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOREDRAW))
            log(L"Could not restore the launcher search tab order");
        if(focusId&&find&&(focused!=searchList||!IsWindowVisible(searchList)))SetFocus(find);
    }
    if(IsWindowVisible(tool))InvalidateRect(tool,nullptr,FALSE);
}

void App::drawTool(HDC dc,RECT rect) {
    const auto& c=palette();
    if(toolType!=Tool::settings){drawLauncher(dc,rect);return;}
    const auto ground=settingsGround(),panelFace=settingsPanel();
    ui::fill(dc,rect,ground);
    namespace frame=ui::settingsFrame;
    const int sidebar=p(frame::sidebar),header=p(frame::header),inset=p(frame::panelInset);
    // The list of pages lies on a panel of its own, whose corners follow those of the window.
    ui::card(dc,{inset,inset,inset+p(frame::panelWidth),rect.bottom-inset},ui::innerRadius(p(ui::panelRadius),inset),
        panelFace,highContrast()?c.line:ui::mix(panelFace,c.text,lightTheme()?.05:.06));
    drawSettingsEdit(dc,find,c);
    // The title and its sign stand in the column of the cards below them.
    const auto column=ui::settingsColumn(sidebar,rect.right,p(frame::margin),p(frame::contentWidest));
    const int tile=p(frame::titleTile),right=column.left+column.width;
    drawSettingsTile(dc,symbolAt(column.left,p(24),tile),page,p(12),p(frame::titleGlyph));
    const int left=column.left+tile+p(ui::space::m);
    surfaceText(dc,uiText(pages[page]),{left,p(19),std::min(right,static_cast<int>(rect.right)-p(48)),p(53)},hero,c.text);
    constexpr std::array<const wchar_t*,std::tuple_size_v<decltype(pageGlyphs)>> descriptions{
        L"設定を保存、復元、初期化します。",L"表面の素材と表示の密度を調整します。",L"カプセルに表示する情報を整理します。",
        L"表示方法とピン留めを管理します。",L"静止画・動画と再生ルールを選びます。",L"時計、天気、監視をデスクトップに配置します。",
        L"再生中の情報をカプセルで表示します。",L"アクセス許可と履歴を管理します。",L"予報を表示する場所を選びます。",
        L"システムの使用状況を表示します。",L"キーボードでの操作を確認します。",L"描画と再生の設定を確認します。",
        L"標準タスクバーの表示と復旧手順です。",L"このビルドの情報を表示します。",L"追加した機能の有効・無効を切り替えます。",L"アプリ一覧の表示、履歴、動きを調整します。",
        L"動き、部品、見た目を確かめる開発用の機能です。"};
    static_assert(descriptions.back()!=nullptr,"every settings page needs a description");
    surfaceText(dc,uiText(descriptions[page]),{left,p(53),right,p(73)},smallFont,c.quiet);
    if(settingsBody.scroll>0)ui::fill(dc,{sidebar+1,header-1,rect.right,header},highContrast()?c.line:ui::mix(ground,c.text,.1));
    ui::card(dc,rect,p(ui::panelRadius),CLR_INVALID,highContrast()?c.line:ui::mix(ground,c.text,.12));
}

HFONT App::launcherFont(HFONT normal) const {
    const std::array faces{font,bold,smallFont,pluginIconFont,editFont};
    const auto at=std::find(faces.begin(),faces.end(),normal);
    const auto replacement=at==faces.end()?nullptr:launcherFonts[at-faces.begin()];
    return replacement?replacement:normal;
}

void App::releaseLauncherFonts() {
    for(auto& face:launcherFonts)if(face)DeleteObject(std::exchange(face,nullptr));
}

void App::updateLauncherFonts() {
    auto previous=std::exchange(launcherFonts,{});
    if(launcherDpi&&launcherDpi!=dpi){
        const std::array faces{font,bold,smallFont,pluginIconFont,editFont};
        for(size_t i=0;i<faces.size();++i){
            LOGFONTW description{};
            if(GetObjectW(faces[i],sizeof(description),&description)){
                description.lfHeight=MulDiv(description.lfHeight,launcherDpi,dpi);
                // Another size can need another way of smoothing.
                launcherFonts[i]=faces[i]==editFont?ui::createInputFont(description.lfFaceName,-description.lfHeight,description.lfWeight):
                    CreateFontIndirectW(&description);
            }
        }
    }
    if(find)SendMessageW(find,WM_SETFONT,reinterpret_cast<WPARAM>(launcherFont(editFont)),FALSE);
    for(const auto tile:launcherUi.gridButtons)
        SendMessageW(tile,WM_SETFONT,reinterpret_cast<WPARAM>(launcherFont(font)),FALSE);
    for(const auto face:previous)if(face)DeleteObject(face);
}

void App::launcherDpiChanged(UINT next,RECT bounds) {
    if(launcherScreen())return; // It follows the bar, whose change of scale lays it out again.
    if(!next||next==launcherDpi)return;
    const auto prior=launcherDpi?launcherDpi:dpi;
    launcherDpi=next;
    // Before buildTool has created the children, the opening window still needs the suggested geometry.
    if(!find)return;
    endToolFade();
    stopGridScroll();
    updateLauncherFonts();
    launcherUi.gridOffset=MulDiv(launcherUi.gridOffset,next,prior);
    for(auto& level:launcherUi.gridFolders)level.parentOffset=MulDiv(level.parentOffset,next,prior);
    if(appSearch){
        const int wide=MulDiv(width(launcherUi.browserBounds),next,prior),tall=MulDiv(height(launcherUi.browserBounds),next,prior);
        const int center=bounds.left+width(bounds)/2;
        launcherUi.browserBounds={center-wide/2,bounds.top,center-wide/2+wide,bounds.top+tall};
    }
    resizeLauncher(bounds);
    if(searchVisible()&&toolList){
        SendMessageW(toolList,LB_SETITEMHEIGHT,0,lp(launcher::searchRowHeight));
        positionSearchResults();
    }else filterGrid();
    RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}

bool App::drawToolChromeButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& cardBox=paint.cardBox;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    if(toolType!=Tool::settings&&(id==gridBackId||id==gridClearId||id==gridOptionsId||id==gridModeId)){
        // The card of a folder that opens or closes is a picture above the window, with this button on it.
        if(id==gridBackId&&launcherScreen()&&launcherUi.screenVeil)return true;
        // On the search field: the button that clears it, and on the whole screen the order as well.
        const bool inField=id==gridClearId||(launcherScreen()&&id==gridOptionsId);
        if(inField){
            POINT origin{};
            MapWindowPoints(paint.window,tool,&origin,1);
            drawLauncherField(dc,origin);
        }
        const double level=launcherLevel(paint.window,isHover||pressed?launcher::hoverLevel:launcher::restLevel);
        const auto under=inField?launcherFieldColor():launcherUnderColor(paint.window);
        if(level>0||focused)ui::card(dc,cardBox,inField?height(cardBox)/2:lp(9),level>0?launcherFace(under,level):CLR_INVALID,
            focused?c.focus:CLR_INVALID);
        const auto glyph=id==gridBackId?Glyph::back:id==gridClearId?Glyph::close:id==gridOptionsId?Glyph::controls:
            cfg.launcherList?Glyph::grid:Glyph::list;
        // The accent says that the list is narrowed or reordered.
        const bool active=id==gridOptionsId&&(launcherUi.gridFilter!=launcher::Filter::all||launcherUi.gridOrder!=launcher::Order::name);
        paint.centered(glyph,lp(id==gridClearId?12:inField?16:17),active?ui::readable(c.accent,c.text,under,3):
            inField&&level<=0?ui::readable(c.quiet,c.text,under):tint);return true;
    }
    if(id==setting+98){
        const auto size=[&](int value){return toolType==Tool::settings?p(value):lp(value);};
        if(isHover||pressed||focused)ui::card(dc,cardBox,height(cardBox)/2,isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        paint.centered(Glyph::close,size(17),tint);return true;
    }
    return false;
}
} // namespace dx
