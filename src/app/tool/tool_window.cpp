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

RECT App::toolPlacement(Tool type) const {
    const int w=std::min(p(type==Tool::search?668:type==Tool::settings?(settingsSize.cx?settingsSize.cx:805):cfg.launcherWidth),width(screen.rcWork)-p(24));
    int h=std::min(p(type==Tool::search?488:type==Tool::settings?(settingsSize.cy?settingsSize.cy:687):cfg.launcherHeight),height(screen.rcWork)-p(24));
    const int x=screen.rcWork.left+(width(screen.rcWork)-w)/2;
    int y=screen.rcWork.top+(type==Tool::search?(height(screen.rcWork)-h)/3:(height(screen.rcWork)-h)/2);
    if(type==Tool::apps&&cfg.launcherPosition!=1){
        // The bar and the Dock lie over the work area unless they reserve it.
        int top=screen.rcWork.top,bottom=screen.rcWork.bottom;
        RECT edge{};
        if(bar&&GetWindowRect(bar,&edge))top=std::max(top,static_cast<int>(edge.bottom));
        if(dock&&!IsRectEmpty(&dockRect))bottom=std::min(bottom,static_cast<int>(dockRect.top));
        // Too low between the two for a useful list: it stays in the middle.
        if(const int room=bottom-top-p(24);room>=std::min(h,p(365))){
            h=std::min(h,room);
            y=cfg.launcherPosition==0?top+p(12):bottom-p(12)-h;
        }
    }
    return {x,y,x+w,y+h};
}

// Where the bar and the Dock are is known only after the display change. The Dock coming and going does not
// move an open launcher.
void App::fitLauncher() {
    if(!tool||toolType!=Tool::apps||toolClosing)return;
    if(const auto wanted=toolPlacement(toolType);!EqualRect(&wanted,&toolFinal))buildTool();
}

void App::showTool(Tool type) {
    if(requestedPanel!=Panel::closed)setPanel(Panel::closed);
    if(tool&&toolType==Tool::apps&&type==Tool::apps&&toolClosing&&gridMotionEnabled()){
        toolClosing=false;startLauncherMotion();
        askGridSources(); // Closing cancelled the file search.
        // A click elsewhere may have closed it. Without the foreground it takes no typing and no outside click.
        SetForegroundWindow(tool);
        if(find)SetFocus(find);
        return;
    }
    const bool fresh=tool==nullptr;
    endToolFade(); // Its image belongs to what the window showed until now.
    toolType=type;
    if(!tool)tool=window(panelClass,L"Luardex",WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN,
        WS_EX_APPWINDOW|WS_EX_LAYERED,p(780),p(649));
    if(!tool)return;
    endPluginSearch();
    toolClosing=false;latestSearch.clear();searchSelectionExplicit=false;gridOffset=gridScrollTarget=0;
    gridFilter=launcher::Filter::all;gridOrder=static_cast<launcher::Order>(cfg.launcherOrder);gridFolders.clear();
    gridCategorized=false;gridFileQuery.clear();
    KillTimer(bar,searchTimer);
    SetWindowTextW(tool,type==Tool::settings?L"Luardex 設定":type==Tool::search?
        L"Luardex 検索":L"Luardex アプリ一覧");
    const auto style=GetWindowLongPtrW(tool,GWL_STYLE);
    SetWindowLongPtrW(tool,GWL_STYLE,type==Tool::settings?style|WS_THICKFRAME:style&~WS_THICKFRAME);
    const COLORREF border=DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(tool,DWMWA_BORDER_COLOR,&border,sizeof(border));
    const auto corners=DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(tool,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
    toolFinal=toolPlacement(type);
    const int w=width(toolFinal),h=height(toolFinal),x=toolFinal.left,y=toolFinal.top;
    crop(tool,w,h,p(type==Tool::apps?ui::panelRadius:23));
    BOOL animations=TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    launcherStarted.reset();launcherAlpha=launcherAlphaFrom=1.;
    // Windows works out what is visible again for every control added to a window on screen, which took
    // over 100 ms for the launcher. It stays hidden until its controls are in place.
    const bool launcher=fresh&&type==Tool::apps;
    if(launcher){
        toolStart=0;launcherAlpha=launcherAlphaFrom=0.;
        SetLayeredWindowAttributes(tool,0,0,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y+p(launcherRise),w,h,SWP_NOACTIVATE|SWP_FRAMECHANGED);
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
    endPluginSearch();
    // Nobody will see what is still being searched.
    if(!gridFileQuery.empty()){requestFiles({});gridFileQuery.clear();}
    endToolFade();
    endGridFade();
    BOOL animations=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(toolType==Tool::apps){
        if(!gridMotionEnabled()){DestroyWindow(tool);return;}
        toolClosing=true;startLauncherMotion();
        return;
    }
    if(toolType!=Tool::search||!animations||cfg.reduceMotion){DestroyWindow(tool);return;}
    toolClosing=true;toolStart=ticks();
    SetTimer(bar,toolTimer,10,nullptr);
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
    const double duration=(toolClosing?launcher::hideMs:launcher::showMs)*100./cfg.launcherSpeed;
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
    OffsetRect(&bounds,0,static_cast<int>((1-launcherAlpha)*p(toolClosing?6:launcherRise)));
    toolSurface.present(bounds,launcherOpacity());
    SetLayeredWindowAttributes(tool,0,launcherOpacity(),LWA_ALPHA);
    SetWindowPos(tool,nullptr,bounds.left,bounds.top,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
}

// Keeps the current look of the settings window above it while it changes underneath. A duration of
// 0 removes the image as soon as the new look is painted, so it appears in one frame, not in parts.
void App::beginToolFade(int duration) {
    if(!tool||toolType!=Tool::settings||!IsWindowVisible(tool)||toolStart||toolClosing||exiting)return;
    BOOL animations=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(!animations||cfg.reduceMotion)duration=0;
    if(toolFadePending){toolFadeLength=std::max(toolFadeLength,duration);return;}
    if(!toolFade.capture(tool,p(23))||!toolFade.show(1)){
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
    stopLauncherFades();
    toolChildren.clear();find=nullptr;toolList=nullptr;gameEdit=nullptr;ruleEdit=nullptr;cityEdit=nullptr;pluginFilterEdit=nullptr;
    galleryButtons.clear();
    // The scale or the display may have changed while the launcher stayed open: the window follows.
    if(toolType==Tool::apps&&!toolClosing)if(const auto wanted=toolPlacement(toolType);!EqualRect(&wanted,&toolFinal)){
        toolFinal=wanted;
        crop(tool,width(wanted),height(wanted),p(ui::panelRadius));
        SetWindowPos(tool,nullptr,wanted.left,wanted.top,width(wanted),height(wanted),SWP_NOZORDER|SWP_NOACTIVATE);
        syncSurface(tool);
    }
    RECT area{};GetClientRect(tool,&area);
    const int w=layoutUnits(width(area),dpi,cfg.uiScale),h=layoutUnits(height(area),dpi,cfg.uiScale);
    // The launcher has no close button: Esc and a click elsewhere close it.
    if(toolType!=Tool::apps)toolChildren.push_back(button(tool,L"閉じる",setting+98,w-50,11,34,33));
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
        find=child(tool,L"EDIT",L"",setting+90,62,27,w-126,32,WS_TABSTOP|ES_AUTOHSCROLL);
        SendMessageW(find,WM_SETFONT,reinterpret_cast<WPARAM>(heading),FALSE);
        SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"アプリ・ファイル・設定を検索"));
        SetWindowSubclass(find,searchInputSkin,2,reinterpret_cast<DWORD_PTR>(this));
        nameControl(find,L"検索");
        toolChildren.push_back(find);
        toolList=child(tool,L"LISTBOX",L"検索結果",setting+91,18,92,w-36,h-144,
            WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
        SetWindowSubclass(toolList,scrollSkin,0,0);
        nameControl(toolList,L"検索結果");
        SendMessageW(toolList,LB_SETITEMHEIGHT,0,p(52));
        toolChildren.push_back(toolList);
        indexApps();fillResults();
    }
    if(!gridButtons.empty()&&focusId)SetFocus(find);
    InvalidateRect(tool,nullptr,FALSE);
}

void App::drawTool(HDC dc,RECT rect) {
    const auto& c=palette();
    if(toolType==Tool::apps){drawLauncher(dc,rect);return;}
    ui::fill(dc,rect,c.base);
    if(toolType!=Tool::settings){
        const int fieldTop=p(13);
        ui::card(dc,{p(18),fieldTop,rect.right-p(56),fieldTop+p(51)},p(cardCorner()),c.card,c.line);
        ui::icon(dc,Glyph::search,symbolAt(p(32),fieldTop+p(15),p(21)),c.accent);
        const auto title=latestSearch.empty()?(recentApps.empty()?L"アプリケーション":L"最近使ったアプリ"):L"検索結果";
        surfaceText(dc,title,{p(23),p(69),rect.right-p(21),p(90)},smallFont,c.quiet);
        if(results.empty()){
            const int y=height(rect)/2-p(40);
            ui::icon(dc,Glyph::search,symbolAt((width(rect)-p(38))/2,y,p(38)),c.accent);
            const auto empty=!indexReady||filePending?L"検索しています…":L"一致する項目がありません";
            ui::label(dc,empty,{p(24),y+p(49),rect.right-p(24),y+p(78)},bold,c.text,DT_VCENTER|DT_SINGLELINE|DT_CENTER);
        }
        ui::fill(dc,{p(20),rect.bottom-p(42),rect.right-p(20),rect.bottom-p(41)},c.line);
        surfaceText(dc,fileUnavailable?L"Windows のファイル索引を利用できません":L"↑ ↓  選択     Enter  開く     Esc  閉じる",
            {p(23),rect.bottom-p(36),rect.right-p(24),rect.bottom-p(10)},smallFont,c.quiet);
        ui::card(dc,rect,p(23),CLR_INVALID,c.line);
        return;
    }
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

bool App::drawToolChromeButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& cardBox=paint.cardBox;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    if(toolType==Tool::apps&&(id==gridBackId||id==gridClearId||id==gridOptionsId||id==gridModeId)){
        if(id==gridClearId)ui::fill(dc,paint.rect,c.card); // It lies on the search field.
        const double level=launcherLevel(paint.window,isHover||pressed?launcher::hoverLevel:launcher::restLevel);
        const auto under=id==gridClearId?c.card:launcherBackground();
        if(level>0||focused)ui::card(dc,cardBox,p(9),level>0?launcherFace(under,level):CLR_INVALID,
            focused?c.focus:CLR_INVALID);
        const auto glyph=id==gridBackId?Glyph::back:id==gridClearId?Glyph::close:id==gridOptionsId?Glyph::controls:
            cfg.launcherList?Glyph::grid:Glyph::list;
        // The accent says that the list is narrowed or reordered.
        const bool active=id==gridOptionsId&&(gridFilter!=launcher::Filter::all||gridOrder!=launcher::Order::name);
        paint.centered(glyph,p(id==gridClearId?14:17),active?c.accent:tint);return true;
    }
    if(id==setting+98){
        if(isHover||pressed||focused)ui::card(dc,cardBox,p(8),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        paint.centered(Glyph::close,p(17),tint);return true;
    }
    return false;
}
} // namespace dx
