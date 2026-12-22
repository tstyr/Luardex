#include "app/app.h"

namespace dx {
namespace {
constexpr int launcherRise=10; // How far below its place the launcher starts.
LRESULT CALLBACK moduleOrderWheel(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_MOUSEWHEEL){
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

void App::showTool(Tool type) {
    if(requestedPanel!=Panel::closed)setPanel(Panel::closed);
    if(tool&&toolType==Tool::apps&&type==Tool::apps&&toolClosing&&gridMotionEnabled()){
        toolClosing=false;startLauncherMotion();
        fillResults();
        // A click elsewhere may have closed it. Without the foreground it takes no typing and no outside click.
        SetForegroundWindow(tool);
        if(find)SetFocus(find);
        return;
    }
    const bool fresh=tool==nullptr;
    endToolFade(); // Its image belongs to what the window showed until now.
    toolType=type;
    const auto foreground=GetForegroundWindow();
    if(!tool)tool=window(panelClass,L"Luardex",WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN,
        WS_EX_APPWINDOW|WS_EX_LAYERED,p(780),p(649));
    if(!tool)return;
    endPluginSearch();
    toolClosing=false;latestSearch.clear();searchSelectionExplicit=false;gridOffset=gridScrollTarget=0;
    appSearch=false;browserBounds={};filePending=fileUnavailable=false;
    searchReveal.reset();searchRevealAmount=1.;
    requestFiles({});
    gridFilter=launcher::Filter::all;gridOrder=launcher::Order::name;gridFolders.clear();
    KillTimer(bar,searchTimer);
    SetWindowTextW(tool,type==Tool::settings?L"Luardex 設定":type==Tool::search?
        L"Luardex 検索":L"Luardex アプリ一覧");
    const auto style=GetWindowLongPtrW(tool,GWL_STYLE);
    SetWindowLongPtrW(tool,GWL_STYLE,type==Tool::settings?style|WS_THICKFRAME:style&~WS_THICKFRAME);
    const COLORREF border=DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(tool,DWMWA_BORDER_COLOR,&border,sizeof(border));
    const auto corners=DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(tool,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
    RECT work=screen.rcWork;
    if(type!=Tool::settings){
        MONITORINFO chosen{sizeof(chosen)};
        const auto reference=type==Tool::search&&foreground?foreground:dock?dock:bar;
        if(GetMonitorInfoW(MonitorFromWindow(reference,MONITOR_DEFAULTTOPRIMARY),&chosen))work=chosen.rcWork;
        launcherDpi=GetDpiForWindow(reference);
    }
    const int w=std::max(1,std::min(type==Tool::settings?p(settingsSize.cx?settingsSize.cx:805):
        lp(type==Tool::search?668:cfg.launcherWidth),width(work)-p(24)));
    const int h=std::max(1,std::min(type==Tool::settings?p(settingsSize.cy?settingsSize.cy:687):
        lp(type==Tool::search?450:cfg.launcherHeight),height(work)-p(24)));
    const int x=work.left+(width(work)-w)/2;
    const int y=work.top+(height(work)-h)/(type==Tool::search?3:2);
    toolFinal={x,y,x+w,y+h}; crop(tool,w,h,type==Tool::settings?p(23):lp(ui::panelRadius));
    BOOL animations=TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    launcherStarted.reset();launcherAlpha=launcherAlphaFrom=1.;
    // Windows works out what is visible again for every control added to a window on screen, which took
    // over 100 ms for the launcher. It stays hidden until its controls are in place.
    const bool launcher=fresh&&type!=Tool::settings;
    if(launcher){
        toolStart=0;launcherAlpha=launcherAlphaFrom=0.;
        SetLayeredWindowAttributes(tool,0,0,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y+lp(launcherRise),w,h,SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }else if(fresh&&animations&&!cfg.reduceMotion){
        toolStart=ticks();
        SetLayeredWindowAttributes(tool,0,40,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y+p(12),w,h,SWP_SHOWWINDOW|SWP_FRAMECHANGED);
        SetTimer(bar,toolTimer,10,nullptr);
    }else{
        toolStart=0;
        SetLayeredWindowAttributes(tool,0,255,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y,w,h,SWP_SHOWWINDOW|SWP_FRAMECHANGED);
    }
    buildTool();
    if(launcher)SetWindowPos(tool,HWND_TOP,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE);
    SetForegroundWindow(tool);
    if(find)SetFocus(find);
    if(type==Tool::apps)refreshDockVisibility();
    if(!launcher&&type!=Tool::settings)presentLauncher();
    if(launcher){
        // Painted while still transparent, so that the fade starts from a complete launcher and none of it
        // passes during the painting.
        RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        GdiFlush();
        if(gridMotionEnabled())startLauncherMotion();
        else finishLauncherMotion();
    }
}

void App::closeTool() {
    if(!tool||toolClosing)return;
    KillTimer(bar,searchTimer);
    searchReveal.reset();searchRevealAmount=1.;
    endPluginSearch();
    if(toolType!=Tool::settings)requestFiles({});
    endToolFade();
    if(toolType==Tool::settings||!gridMotionEnabled()){DestroyWindow(tool);return;}
    toolClosing=true;
    startLauncherMotion();
}

void App::animateTool() {
    const FrameScope probe{*this};
    if(!tool||!toolStart){KillTimer(bar,toolTimer);return;}
    const auto age=motionSince(toolStart);
    const auto amount=ui::ease(static_cast<double>(age)/ui::fadeDuration);
    const auto opacity=toolClosing?1-amount:amount;
    SetLayeredWindowAttributes(tool,0,static_cast<BYTE>(opacity*255),LWA_ALPHA);
    SetWindowPos(tool,nullptr,toolFinal.left,toolFinal.top+static_cast<int>((1-opacity)*p(12)),0,0,
        SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
    if(age>=ui::fadeDuration){
        toolStart=0;KillTimer(bar,toolTimer);
        if(toolClosing)DestroyWindow(tool);
    }
}

void App::startLauncherMotion() {
    launcherAlphaFrom=launcherAlpha;
    launcherStarted=std::chrono::steady_clock::now();
    scheduleFrame();
    if(!frameArmed)finishLauncherMotion();
}

void App::animateLauncher() {
    if(!launcherStarted)return;
    const std::chrono::duration<double,std::milli> age=std::chrono::steady_clock::now()-*launcherStarted;
    const double duration=(toolClosing?140.:190.)*100./cfg.launcherSpeed;
    const double progress=age.count()*motionSpeed/duration;
    if(progress>=1.){finishLauncherMotion();return;}
    launcherAlpha=std::lerp(launcherAlphaFrom,toolClosing?0.:1.,ui::ease(progress));
    presentLauncher();
}

void App::finishLauncherMotion() {
    launcherStarted.reset();
    if(toolClosing){DestroyWindow(tool);return;}
    launcherAlpha=1.;
    presentLauncher();
}

// The material behind the content fades and moves with it. Shown at once, it would be an empty panel.
void App::presentLauncher() {
    RECT bounds=toolFinal;
    OffsetRect(&bounds,0,static_cast<int>((1-launcherAlpha)*lp(toolClosing?6:launcherRise)));
    toolSurface.present(bounds,launcherOpacity());
    const bool translucent=cfg.glass&&!opaque&&!safe&&!GetSystemMetrics(SM_REMOTESESSION);
    const auto opacity=static_cast<BYTE>(std::lround(launcherAlpha*(translucent?248.:255.)));
    SetLayeredWindowAttributes(tool,0,opacity,LWA_ALPHA);
    SetWindowPos(tool,nullptr,bounds.left,bounds.top,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
}

// Keeps the current look of the settings window above it while it changes underneath. A duration of
// 0 removes the image as soon as the new look is painted, so it appears in one frame, not in parts.
void App::beginToolFade(int duration) {
    if(!tool||!IsWindowVisible(tool)||toolStart||toolClosing||exiting)return;
    if(toolType!=Tool::settings&&(!gridMotionEnabled()||launcherStarted))return;
    BOOL animations=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(!animations||cfg.reduceMotion)duration=0;
    if(toolFadePending){toolFadeLength=std::max(toolFadeLength,duration);return;}
    if(!toolFade.capture(tool,p(toolType==Tool::settings?23:ui::panelRadius))||!toolFade.show(1)){
        static bool reported;
        if(!std::exchange(reported,true))log(L"Tool transition image unavailable; drawing directly");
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
    toolFadeStart=0;toolFadeLength=0;toolFadePending=false;
    toolFade.reset();
}

void App::buildTool() {
    if(!tool)return;
    closeSettingChoices(true);
    const auto focused=GetFocus();
    const int focusId=IsChild(tool,focused)?GetDlgCtrlID(focused):0;
    // WM_SETREDRAW would clear WS_VISIBLE, and DWM would then show no window for a frame. Nothing
    // paints until the message loop runs, so the controls are replaced and then painted at once.
    const bool settings=toolType==Tool::settings&&IsWindowVisible(tool);
    if(settings)beginToolFade(0);
    settingsBuilding=settings;
    for(auto* pane:{&settingsBody,&settingsNav}){
        if(pane->window)DestroyWindow(pane->window);
        pane->window=nullptr;pane->sections.clear();pane->rules.clear();pane->dragOffset=-1;
        pane->scrollHover=false;
        pane->motion={};
    }
    settingsRows.clear();settingsLinks.clear();
    for(auto ctrl:toolChildren)if(IsWindow(ctrl))DestroyWindow(ctrl);
    gridButtons.clear();gridHeadings.fill(nullptr);
    gridViewport=gridScroll=gridTooltip=nullptr;gridBindingsDirty=true;
    stopGridScroll();
    toolChildren.clear();find=nullptr;toolList=nullptr;gameEdit=nullptr;ruleEdit=nullptr;cityEdit=nullptr;
    if(toolType==Tool::settings)releaseLauncherFonts();
    else updateLauncherFonts();
    galleryButtons.clear();
    RECT area{};GetClientRect(tool,&area);
    const int w=layoutUnits(width(area),dpi,cfg.uiScale);
    // The launcher has no close button: Esc and a click elsewhere close it.
    if(toolType==Tool::settings)toolChildren.push_back(button(tool,L"閉じる",setting+98,w-50,11,34,33));
    if(toolType==Tool::settings) {
        buildSettings();
        if(settingsBody.window){
            const auto order=GetDlgItem(settingsBody.window,setting+92);
            if(order&&!SetWindowSubclass(order,moduleOrderWheel,0,0))log(L"Could not set the module list scroll handler");
        }
        settingsBuilding=false;
        // RDW_FRAME and RDW_ERASE: the controls were moved without redrawing, list frames included.
        if(settings)RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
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
        buildSearchList();
        indexApps();
        fillResults();
    }
    if(!gridButtons.empty()&&focusId)SetFocus(find);
    InvalidateRect(tool,nullptr,FALSE);
}

void App::drawTool(HDC dc,RECT rect) {
    const auto& c=palette();
    if(toolType!=Tool::settings){drawLauncher(dc,rect);return;}
    ui::fill(dc,rect,c.base);
    const int sidebar=p(settingsSidebar);
    ui::fill(dc,{0,0,sidebar,rect.bottom},c.sidebar);
    ui::fill(dc,{sidebar,p(1),sidebar+1,rect.bottom-p(1)},c.line);
    ui::icon(dc,Glyph::settings,symbolAt(p(17),p(19),p(22)),c.accent);
    surfaceText(dc,L"設定",{p(49),p(10),sidebar-p(13),p(48)},heading,c.text);
    drawSettingsEdit(dc,find,c);
    surfaceText(dc,pages[page],{sidebar+p(23),p(19),rect.right-p(51),p(59)},hero,c.text);
    constexpr std::array<const wchar_t*,std::tuple_size_v<decltype(pageGlyphs)>> descriptions{
        L"設定を保存、復元、初期化します。",L"表面の素材と表示の密度を調整します。",L"カプセルに表示する情報を整理します。",
        L"表示方法とピン留めを管理します。",L"静止画・動画と再生ルールを選びます。",L"時計、天気、監視をデスクトップに配置します。",
        L"再生中の情報をカプセルで表示します。",L"アクセス許可と履歴を管理します。",L"予報を表示する場所を選びます。",
        L"システムの使用状況を表示します。",L"キーボードでの操作を確認します。",L"描画と再生の設定を確認します。",
        L"標準タスクバーの表示と復旧手順です。",L"このビルドの情報を表示します。",L"追加した機能の有効・無効を切り替えます。",L"アプリ一覧の表示、履歴、動きを調整します。",
        L"動き、部品、見た目を確かめる開発用の機能です。"};
    static_assert(descriptions.back()!=nullptr,"every settings page needs a description");
    surfaceText(dc,descriptions[page],{sidebar+p(23),p(61),rect.right-p(28),p(83)},smallFont,c.quiet);
    ui::fill(dc,{sidebar+p(23),p(91),rect.right-p(24),p(91)+1},c.line);
    ui::card(dc,rect,p(23),CLR_INVALID,c.line);
}

HFONT App::launcherFont(HFONT normal) const {
    const std::array faces{font,bold,smallFont,pluginIconFont};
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
        const std::array faces{font,bold,smallFont,pluginIconFont};
        for(size_t i=0;i<faces.size();++i){
            LOGFONTW description{};
            if(GetObjectW(faces[i],sizeof(description),&description)){
                description.lfHeight=MulDiv(description.lfHeight,launcherDpi,dpi);
                launcherFonts[i]=CreateFontIndirectW(&description);
            }
        }
    }
    if(find)SendMessageW(find,WM_SETFONT,reinterpret_cast<WPARAM>(launcherFont(font)),FALSE);
    for(const auto tile:gridButtons)
        SendMessageW(tile,WM_SETFONT,reinterpret_cast<WPARAM>(launcherFont(font)),FALSE);
    for(const auto face:previous)if(face)DeleteObject(face);
}

void App::launcherDpiChanged(UINT next,RECT bounds) {
    if(!next||next==launcherDpi)return;
    const auto prior=launcherDpi?launcherDpi:dpi;
    launcherDpi=next;
    // Before buildTool has created the children, the opening window still needs the suggested geometry.
    if(!find)return;
    endToolFade();
    stopGridScroll();
    updateLauncherFonts();
    gridOffset=MulDiv(gridOffset,next,prior);
    for(auto& level:gridFolders)level.parentOffset=MulDiv(level.parentOffset,next,prior);
    if(appSearch){
        const int wide=MulDiv(width(browserBounds),next,prior),tall=MulDiv(height(browserBounds),next,prior);
        const int center=bounds.left+width(bounds)/2;
        browserBounds={center-wide/2,bounds.top,center-wide/2+wide,bounds.top+tall};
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
        if(id==gridClearId)ui::fill(dc,paint.rect,c.card); // It lies on the search field.
        if(isHover||pressed||focused)ui::card(dc,cardBox,lp(9),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        const auto glyph=id==gridBackId?Glyph::back:id==gridClearId?Glyph::close:id==gridOptionsId?Glyph::controls:
            cfg.launcherList?Glyph::grid:Glyph::list;
        // The accent says that the list is narrowed or reordered.
        const bool active=id==gridOptionsId&&(gridFilter!=launcher::Filter::all||gridOrder!=launcher::Order::name);
        paint.centered(glyph,lp(id==gridClearId?14:17),active?c.accent:tint);return true;
    }
    if(id==setting+98){
        if(isHover||pressed||focused)ui::card(dc,cardBox,p(8),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        paint.centered(Glyph::close,p(17),tint);return true;
    }
    return false;
}
} // namespace dx
