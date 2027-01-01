// The window of the plugin store: the published plugins and the packages of a repository that the user names. It is
// one of its own beside the settings, whose page of the installed plugins stays usable meanwhile. Its rows are made
// and placed by settings_pane.cpp, what they do is in plugin_gallery_page.cpp and plugin_packages.cpp.
#include "app/app.h"
#include "app/redraw_hold.h"
#include "app/tool/settings_paint.h"

namespace dx {
namespace {
namespace frame=ui::settingsFrame;
constexpr int closeInset=40,closeTop=12; // Of the button that closes it, as in the settings.
}

bool App::storeOpen() const { return storeWindow&&!storeClosing&&IsWindowVisible(storeWindow); }

BYTE App::storeAlpha() const {
    BYTE alpha=255;DWORD flags=0;
    return GetLayeredWindowAttributes(storeWindow,nullptr,&alpha,&flags)&&(flags&LWA_ALPHA)?alpha:BYTE{255};
}

RECT App::storePlacement() const {
    const auto room=settingsRoom(nullptr);
    const auto size=ui::settingsWindowSize({storeSize.cx,storeSize.cy},{width(room),height(room)},
        [this](int value){return p(value);},{ui::storeFrame::minWidth,ui::storeFrame::minHeight});
    int x=room.left+(width(room)-size.width)/2,y=room.top+(height(room)-size.height)/2;
    // Settings in the same place would be hidden behind it.
    if(RECT settings{};settingsOpen()&&GetWindowRect(tool,&settings)&&settings.left==x&&settings.top==y){
        x=std::max(static_cast<int>(room.left),std::min(x+p(28),static_cast<int>(room.right)-size.width));
        y=std::max(static_cast<int>(room.top),std::min(y+p(28),static_cast<int>(room.bottom)-size.height));
    }
    return {x,y,x+size.width,y+size.height};
}

// As fitSettings().
void App::fitStore() {
    RECT bounds{};
    if(!storeWindow||storeClosing||storeResizing||IsIconic(storeWindow)||!GetWindowRect(storeWindow,&bounds))return;
    const auto room=settingsRoom(storeWindow);
    const auto size=ui::settingsWindowSize({storeSize.cx,storeSize.cy},{width(room),height(room)},
        [this](int value){return p(value);},{ui::storeFrame::minWidth,ui::storeFrame::minHeight});
    const auto x=std::clamp(bounds.left,room.left,std::max(room.left,room.right-size.width));
    const auto y=std::clamp(bounds.top,room.top,std::max(room.top,room.bottom-size.height));
    const RECT wanted{x,y,x+size.width,y+size.height};
    if(!EqualRect(&bounds,&wanted))
        SetWindowPos(storeWindow,nullptr,x,y,size.width,size.height,SWP_NOZORDER|SWP_NOACTIVATE);
}

// A page of the settings, for a button in another window. What is being typed on that page already stays.
void App::openSettingsPage(int target) {
    if(!settingsOpen()||setupStep>=0){
        page=target;
        showTool(Tool::settings);
        return;
    }
    if(!IsWindowEnabled(tool)){ // Under a question: the page is not changed below it.
        const HWND owner=IsWindow(pluginAskOwner)?pluginAskOwner:tool;
        SetForegroundWindow(GetLastActivePopup(owner));
        return;
    }
    if(page!=target){
        page=target;
        buildTool();
    }
    if(IsIconic(tool))ShowWindow(tool,SW_RESTORE);
    SetForegroundWindow(tool);
    if(find)SetFocus(find);
}

void App::showPluginStore() {
    if(exiting)return;
    if(!galleryOffered()){ // Safe mode, or a build without a list.
        openSettingsPage(pluginsPage);
        return;
    }
    if(requestedPanel!=Panel::closed)setPanel(Panel::closed);
    if(tool&&toolType!=Tool::settings)dropTool(); // The launcher does not stay in front of it.
    if(storeWindow&&storeClosing&&!(storeStart&&settingsMotion()))DestroyWindow(storeWindow);
    if(storeWindow){
        // Asked for again while it leaves, it comes back from where it is. What it showed was given up with it.
        const bool returning=std::exchange(storeClosing,false);
        if(returning){
            syncStoreTab();
            storeBody.scroll=0;
            if(storeSearchEdit)SetWindowTextW(storeSearchEdit,L"");
            rebuildStore();
            storeAlphaFrom=storeAlpha();
            storeStart=ticks();
        }
        if(IsIconic(storeWindow))ShowWindow(storeWindow,SW_RESTORE);
        const HWND owner=!IsWindowEnabled(storeWindow)&&IsWindow(pluginAskOwner)?pluginAskOwner:storeWindow;
        SetForegroundWindow(IsWindowEnabled(storeWindow)?storeWindow:GetLastActivePopup(owner));
        if(returning)keepStoreFocus(storeSearchEdit?galleryQueryField:pluginViewGallery);
        return;
    }
    storeWindow=window(storeClass,uiText(L"Luardex プラグインストア").c_str(),
        WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN|WS_THICKFRAME,WS_EX_APPWINDOW|WS_EX_LAYERED,p(frame::width),p(frame::height));
    if(!storeWindow){
        log(L"Plugin store window unavailable: "+std::to_wstring(GetLastError()));
        return;
    }
    const COLORREF border=DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(storeWindow,DWMWA_BORDER_COLOR,&border,sizeof(border));
    const auto corners=DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(storeWindow,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
    // Made while it is hidden and painted while it is transparent, so that it is seen only as a whole.
    SetLayeredWindowAttributes(storeWindow,0,0,LWA_ALPHA);
    const auto place=storePlacement();
    ui::clipSurface(storeWindow,width(place),height(place),p(ui::panelRadius),false);
    SetWindowPos(storeWindow,HWND_TOP,place.left,place.top,width(place),height(place),SWP_NOACTIVATE|SWP_FRAMECHANGED);
    if(!buildStore()){
        log(L"Plugin store controls unavailable");
        DestroyWindow(storeWindow);
        return;
    }
    // A ring around the focus is for the keyboard, as in a dialog.
    SendMessageW(storeWindow,WM_CHANGEUISTATE,MAKEWPARAM(UIS_INITIALIZE,0),0);
    SetWindowPos(storeWindow,HWND_TOP,0,0,0,0,SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE);
    SetForegroundWindow(storeWindow);
    keepStoreFocus(storeSearchEdit?galleryQueryField:pluginViewGallery);
    RedrawWindow(storeWindow,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    GdiFlush();
    if(settingsMotion()){
        storeAlphaFrom=0;
        storeStart=ticks();
        if(SetTimer(bar,storeTimer,10,nullptr))return;
        storeStart=0;
    }
    SetLayeredWindowAttributes(storeWindow,0,255,LWA_ALPHA);
    storeSurface.present(place,255);
}

void App::closeStore() {
    if(!storeWindow||storeClosing)return;
    storeClosing=true;
    leaveStore(); // Now, not once the window has faded out.
    if(!IsWindowVisible(storeWindow)||!settingsMotion()||exiting){DestroyWindow(storeWindow);return;}
    storeAlphaFrom=storeAlpha(); // A window that is still arriving leaves from where it is.
    storeStart=ticks();
    if(!SetTimer(bar,storeTimer,10,nullptr))DestroyWindow(storeWindow);
}

void App::storeDestroyed() {
    KillTimer(bar,storeTimer);
    storeSurface.hide();storeSurface.reset();
    storeWindow=storeManage=storeClose=storeSearchEdit=nullptr;
    storeBody={};storeRows.clear();
    storeStart=0;storeAlphaFrom=0;
    storeResizing=storeBuilding=storeHeaderRule=false;
    if(!std::exchange(storeClosing,false))leaveStore(); // Not closed by closeStore(), which has done it.
}

// As animateTool().
void App::animateStore() {
    const FrameScope probe{*this};
    if(!storeWindow||!storeStart){KillTimer(bar,storeTimer);return;}
    const int duration=storeClosing?ui::motion::close:ui::motion::open;
    const double progress=std::min(1.0,motionSince(storeStart)/static_cast<double>(duration));
    const auto alpha=static_cast<BYTE>(std::lround(std::lerp(storeAlphaFrom,storeClosing?0.:255.,ui::ease(progress))));
    SetLayeredWindowAttributes(storeWindow,0,alpha,LWA_ALPHA);
    if(RECT bounds{};GetWindowRect(storeWindow,&bounds))storeSurface.present(bounds,alpha);
    if(progress<1)return;
    storeStart=0;KillTimer(bar,storeTimer);
    if(storeClosing)DestroyWindow(storeWindow);
}

bool App::buildStore() {
    storeManage=button(storeWindow,uiText(L"プラグイン設定").c_str(),setting+storeManageId,0,0,1);
    storeClose=button(storeWindow,uiText(L"閉じる").c_str(),setting+storeCloseId,0,0,1,1);
    storeBody.window=CreateWindowExW(WS_EX_CONTROLPARENT,settingsPaneClass,uiText(L"ストアの内容").c_str(),
        WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,0,0,1,1,storeWindow,nullptr,instance(),this);
    if(!storeManage||!storeClose||!storeBody.window)return false;
    storeBuilding=true;
    syncStoreTab();
    storeStale=false;
    buildStorePage();
    layoutStoreWindow();
    storeBuilding=false;
    SetWindowPos(storeBody.window,nullptr,0,0,0,0,
        SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    return true;
}

// The page made again around its box, which is not touched: a list can arrive while words are typed or composed in
// it, and the user may have left the box without searching.
void App::rebuildStore(int slideFrom,bool keepScroll) {
    if(!storeWindow||storeClosing||!storeBody.window)return;
    const HWND box=storeSearchEdit;
    const HWND focused=GetFocus();
    const int focusId=IsChild(storeBody.window,focused)?GetDlgCtrlID(focused):0;
    const int scrollBefore=storeBody.scroll;
    storeBuilding=true;
    RedrawHold hold(storeBody.window);
    for(HWND control=GetWindow(storeBody.window,GW_CHILD);control;){
        const HWND next=GetWindow(control,GW_HWNDNEXT);
        if(control!=box)DestroyWindow(control);
        control=next;
    }
    storeBody.motion={};
    storeRows.clear();
    storeStale=false;
    buildStorePage();
    if(keepScroll)storeBody.scroll=scrollBefore;
    layoutStoreWindow();
    storeBuilding=false;
    hold.release();
    // The new track starts with the selection where it was in the old one.
    const auto chosen=GetDlgItem(storeBody.window,setting+(storeTab==StoreTab::direct?pluginViewDirect:pluginViewGallery));
    if(const auto row=slideFrom>=0&&chosen?static_cast<HWND>(GetPropW(chosen,segmentRow)):nullptr){
        SetPropW(row,segmentChosen,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(slideFrom)+1));
        selectSegment(chosen);
    }
    RedrawWindow(storeBody.window,nullptr,nullptr,
        RDW_INVALIDATE|RDW_FRAME|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    if(!focusId||(focused==box&&storeSearchEdit==box))return;
    if(const auto control=GetDlgItem(storeBody.window,focusId);control&&IsWindowEnabled(control)){
        // Keep the scroll position across background refreshes by skipping BN_SETFOCUS auto-scroll.
        if(keepScroll){
            storeBuilding=true;
            SetFocus(control);
            storeBuilding=false;
        }else{
            SetFocus(control);
            ensureSettingVisible(control);
        }
    }else SetFocus(storeWindow); // The caller may choose a neighbour.
}

// For a change that comes by itself: a new list, a fetched package or changed files.
void App::refreshStoreWindow() {
    if(!storeStale||exiting)return;
    if(!storeOpen()){ // Built afresh when it is opened.
        storeStale=false;
        return;
    }
    // Which plugins are installed is read from their folders, and one that is open cannot be moved.
    if(!pluginPage.packageChanging.empty()&&packageWork.busy())return;
    const HWND box=storeSearchEdit;
    const auto how=pluginPageRefresh(true,box!=nullptr,box&&GetFocus()==box,false,box&&composingLauncherText(box));
    if(how==PluginPageRefresh::status)showGalleryNotice(); // Still stale: the tick comes back to it.
    else if(!GetCapture())rebuildStore(-1,true);
}

// The fonts of what stays are deleted by whoever has made new ones.
void App::remakeStore() {
    if(!storeWindow||storeClosing)return;
    SetWindowTextW(storeWindow,uiText(L"Luardex プラグインストア").c_str());
    if(!storeBody.window)return;
    SetWindowTextW(storeManage,uiText(L"プラグイン設定").c_str());
    SetWindowTextW(storeClose,uiText(L"閉じる").c_str());
    SetWindowTextW(storeBody.window,uiText(L"ストアの内容").c_str());
    for(const auto control:{storeManage,storeClose})SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    if(storeSearchEdit)SendMessageW(storeSearchEdit,WM_SETFONT,reinterpret_cast<WPARAM>(editFont),FALSE);
    rebuildStore();
    RedrawWindow(storeWindow,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
}

void App::syncStoreTab() {
    const bool open=storeWindow&&!storeClosing;
    pluginPage.gallery.shown=open&&storeTab==StoreTab::catalog;
    pluginPage.gallery.direct=open&&storeTab==StoreTab::direct;
}

void App::showStoreTab(StoreTab tab) {
    if(!storeWindow||storeClosing||storeTab==tab)return;
    const int before=static_cast<int>(storeTab);
    storeTab=tab;
    syncStoreTab();
    pluginPage.gallery.checkWaiting=false;
    pluginPage.gallery.detail.clear();
    storeBody.scroll=0;
    rebuildStore(before);
    keepStoreFocus(tab==StoreTab::direct?pluginViewDirect:pluginViewGallery);
}

// As keepPluginFocus().
void App::keepStoreFocus(int fallback) {
    if(!storeWindow||storeClosing||!storeBody.window||IsChild(storeWindow,GetFocus()))return;
    if(const auto control=GetDlgItem(storeBody.window,setting+fallback);control&&IsWindowEnabled(control)){
        SetFocus(control);
        ensureSettingVisible(control);
    }
}

void App::layoutStoreWindow() {
    if(!storeWindow||!storeBody.window||settingsLayout)return;
    settingsLayout=true;
    RECT area{};GetClientRect(storeWindow,&area);
    // Nothing is drawn on the way: the window is redrawn as a whole below.
    ControlMoves moves(storeWindow);
    const int right=area.right-p(closeInset),pill=ui::textWidth(windowText(storeManage),font)+p(28);
    moves.add(storeClose,right,p(closeTop),p(frame::close),p(frame::close));
    moves.add(storeManage,right-p(ui::space::s)-pill,p(closeTop),pill,p(ui::controlHeight));
    // The native resize grips stay outside the clipped viewport.
    const int grip=p(7),header=p(frame::header);
    moves.add(storeBody.window,grip,header,area.right-2*grip,area.bottom-header-p(10));
    moves.apply();
    RECT view{};GetClientRect(storeBody.window,&view);
    const auto column=ui::settingsColumn(0,area.right,p(frame::margin),p(frame::contentWidest));
    layoutPaneRows(storeBody,storeRows,column.left-grip,column.width,view);
    settingsLayout=false;
    updateStoreHeaderRule();
    if(!storeBuilding)RedrawWindow(storeWindow,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|RDW_UPDATENOW);
}

// The line under the header is there only while something of the page is above it.
void App::updateStoreHeaderRule() {
    const bool wanted=storeBody.scroll>0;
    if(wanted==storeHeaderRule)return;
    storeHeaderRule=wanted;
    const RECT line{0,p(frame::header)-1,32767,p(frame::header)};
    InvalidateRect(storeWindow,&line,FALSE);
}

void App::drawStoreWindow(HDC dc,RECT rect) {
    const auto& c=palette();
    const auto ground=settingsGround();
    ui::fill(dc,rect,ground);
    // The title and its sign stand in the column of the cards below them.
    const auto column=ui::settingsColumn(0,rect.right,p(frame::margin),p(frame::contentWidest));
    const int tile=p(frame::titleTile),right=column.left+column.width,header=p(frame::header);
    drawSettingsHeaderIcon(dc,symbolAt(column.left,p(24),tile),Glyph::store);
    const int left=column.left+tile+p(ui::space::m);
    int end=right; // In a narrow window the button beside the title is over the column.
    if(RECT manage{};storeManage&&GetWindowRect(storeManage,&manage)){
        MapWindowPoints(HWND_DESKTOP,storeWindow,reinterpret_cast<POINT*>(&manage),2);
        end=std::min(end,static_cast<int>(manage.left)-p(ui::space::s));
    }
    surfaceText(dc,uiText(L"プラグインストア"),{left,p(19),end,p(53)},hero,c.text);
    surfaceText(dc,uiText(L"公開プラグインの検索と GitHub リポジトリからの導入"),{left,p(53),right,p(73)},smallFont,c.quiet);
    if(storeBody.scroll>0)ui::fill(dc,{0,header-1,rect.right,header},highContrast()?c.line:ui::mix(ground,c.text,.1));
    ui::card(dc,rect,p(ui::panelRadius),CLR_INVALID,highContrast()?c.line:ui::mix(ground,c.text,.12));
}

void App::drawStoreChromeButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    if(paint.id==setting+storeCloseId){
        if(paint.pressed||paint.focused)ui::card(paint.dc,paint.cardBox,height(paint.cardBox)/2,
            paint.pressed?c.hover:CLR_INVALID,paint.focused?c.focus:CLR_INVALID);
        paint.centered(Glyph::close,p(17),paint.tint);
        return;
    }
    const auto face=highContrast()?paint.pressed?c.hover:c.card:settingsInset(settingsGround(),paint.pressed?2.4:1.25);
    ui::card(paint.dc,paint.rect,height(paint.rect)/2,face,paint.focused?c.focus:highContrast()?c.line:CLR_INVALID);
    ui::label(paint.dc,paint.caption,{paint.rect.left+p(8),paint.rect.top,paint.rect.right-p(8),paint.rect.bottom},font,
        ui::readable(paint.tint,c.text,face),DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}

void App::storeCommand(int id,int event) {
    if(event==EN_CHANGE&&storeSearchEdit&&(id==galleryQueryField||id==githubField)){
        // Windows has just drawn its own pale hint into a field that became empty; the one of the app goes over it.
        if(!GetWindowTextLengthW(storeSearchEdit))InvalidateRect(storeSearchEdit,nullptr,FALSE);
        if(id==githubField)pluginPage.gallery.repository=windowText(storeSearchEdit);
        return;
    }
    if(!buttonPressed(event))return;
    if(id==storeCloseId)closeStore();
    else if(id==storeManageId)openSettingsPage(pluginsPage);
    else if(id==29)launchTarget(dataPath().wstring()); // Where the reasons are written, as in the settings.
    else handlePluginGallery(id);
}

bool App::handleStoreInput(const MSG& msg) {
    if(!storeWindow||(msg.hwnd!=storeWindow&&!IsChild(storeWindow,msg.hwnd)))return false;
    if(msg.message==WM_MOUSEWHEEL){
        // The page scrolls where the pointer is, whatever has the focus.
        const auto under=WindowFromPoint({GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)});
        if(!under||(under!=storeBody.window&&!IsChild(storeBody.window,under)))return false;
        SendMessageW(storeBody.window,msg.message,msg.wParam,msg.lParam);
        return true;
    }
    if(msg.message!=WM_KEYDOWN||(msg.wParam!=VK_RETURN&&msg.wParam!=VK_ESCAPE))return false;
    const bool inBox=msg.hwnd==storeSearchEdit;
    if(inBox&&composingLauncherText(msg.hwnd))return false; // Left to the input method.
    if(msg.wParam==VK_ESCAPE){
        closeStore();
        return true;
    }
    if(!inBox)return false;
    // As the button beside the box, but not again for a held key. A release that is asked for while the list is read
    // waits for it.
    if(!(msg.lParam&(1LL<<30))&&!storeClosing)
        storeCommand(storeTab==StoreTab::direct?githubCheck:galleryQueryApply,BN_CLICKED);
    return true;
}

std::optional<LRESULT> App::storeMessage(UINT msg,WPARAM w,LPARAM l) {
    switch(msg){
    case WM_NCCALCSIZE:case WM_NCPAINT:return 0;
    case WM_NCACTIVATE:return DefWindowProcW(storeWindow,msg,w,-1);
    case WM_GETMINMAXINFO:{
        const auto room=settingsRoom(storeWindow);
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={std::min(p(ui::storeFrame::minWidth),width(room)),
            std::min(p(ui::storeFrame::minHeight),height(room))};
        return 0;
    }
    case WM_SIZE:
        if(w==SIZE_MINIMIZED)return std::nullopt;
        // Not redrawn for the new shape alone: the layout does that once everything is in its place.
        ui::clipSurface(storeWindow,LOWORD(l),HIWORD(l),p(ui::panelRadius),false);
        layoutStoreWindow();
        return 0;
    case WM_SIZING:storeResizing=true;return std::nullopt;
    case WM_EXITSIZEMOVE:{
        RECT client{};
        if(std::exchange(storeResizing,false)&&GetClientRect(storeWindow,&client)){
            const int unit=std::max(1,p(96));
            storeSize={MulDiv(width(client),96,unit),MulDiv(height(client),96,unit)};
        }
        return std::nullopt;
    }
    case WM_WINDOWPOSCHANGED:syncSurface(storeWindow);return std::nullopt; // WM_SIZE comes from the default.
    case WM_COMMAND:{
        if(storeClosing)return 0; // Only its picture is still there.
        const int event=HIWORD(w);
        if((event==EN_SETFOCUS||event==EN_KILLFOCUS)&&l){
            const auto edit=reinterpret_cast<HWND>(l);
            const auto around=settingsEditFrame(edit);
            InvalidateRect(GetParent(edit),&around,FALSE);
        }
        storeCommand(LOWORD(w)-setting,event);
        return 0;
    }
    case WM_CTLCOLOREDIT:{
        const auto dc=reinterpret_cast<HDC>(w);
        const auto face=settingsInset(palette().card);
        SetTextColor(dc,palette().text);SetBkColor(dc,face);SetDCBrushColor(dc,face);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_CLOSE:closeStore();return 0;
    case WM_DESTROY:storeDestroyed();return 0;
    default:return std::nullopt;
    }
}
} // namespace dx
