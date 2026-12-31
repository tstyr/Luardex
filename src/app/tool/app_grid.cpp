#include "app/app.h"
#include "app/tool/launcher_initials.h"
#include "app/tool/launcher_tiles.h"
#include <ctime>

namespace dx {
void noteLauncherIcons(HWND hwnd,size_t total,size_t missing);
namespace {
constexpr int listHeight=50, gridHeight=96, headingHeight=32, headingGap=8, letterHeight=24;
// An app is "often used" once it has been opened this many times.
constexpr std::uint32_t frequentUses=2;
constexpr std::array sectionNames{L"お気に入り", L"よく使うアプリ", L"最近使ったアプリ", L"すべてのアプリ"};
constexpr std::array filters{L"すべて", L"フォルダ", L"お気に入り", L"最近使用"};
constexpr const auto& orders=launcher::orderNames;
constexpr wchar_t backTip[]=L"上のフォルダーへ", clearTip[]=L"検索を消去", optionsTip[]=L"並べ替えと絞り込み";
constexpr wchar_t listTip[]=L"リスト表示に切り替え", gridTip[]=L"グリッド表示に切り替え";

bool sameTarget(const AppItem& item,std::wstring_view target) { return equal(item.target,target); }

bool sameChildBounds(HWND parent,HWND control,RECT wanted,bool show) {
    const bool shown=(GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;
    if(!show)return !shown;
    if(!shown)return false;
    RECT placed{};
    if(!GetWindowRect(control,&placed))return false;
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&placed),2);
    return EqualRect(&placed,&wanted)!=FALSE;
}

template<class List,class Predicate>
int rank(const List& items,Predicate match) {
    const auto found=std::find_if(items.begin(),items.end(),match);
    return found==items.end()?INT_MAX:static_cast<int>(found-items.begin());
}
}

// The launcher's scroll bar keeps the standard control for its range and accessibility, and draws
// and drags the thumb like the settings panes do.
LRESULT CALLBACK App::gridScrollSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    RECT area{};GetClientRect(hwnd,&area);
    const int inset=app.lp(4),track=std::max(0L,area.bottom-inset*2),minimum=app.lp(32);
    const auto thumb=app.gridLayout.thumb(track,minimum,app.gridOffset);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        const auto& c=app.palette();
        const auto background=app.launcherBackground();
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            ui::fill(output,area,background);
            if(app.gridBarLevel<=0)return;
            const int thickness=app.lp(app.gridScrollHover||app.gridThumbGrab>=0?8:6);
            const int left=(area.right-thickness)/2,top=inset+thumb.top;
            const auto face=app.gridThumbGrab>=0?c.accent:ui::mix(background,c.quiet,app.gridScrollHover?.82:.55);
            ui::card(output,{left,top,left+thickness,top+thumb.length},thickness/2,
                ui::mix(background,face,ui::ease(app.gridBarLevel)));
        });
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
        const int y=GET_Y_LPARAM(l)-inset;
        app.gridThumbGrab=y>=thumb.top&&y<thumb.top+thumb.length?y-thumb.top:thumb.length/2;
        SetCapture(hwnd);
        app.showGridBar();
        app.scrollGrid(app.gridLayout.offsetAt(y-app.gridThumbGrab,track,minimum),false);
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    }
    case WM_MOUSEMOVE:{
        if(app.gridThumbGrab>=0)
            app.scrollGrid(app.gridLayout.offsetAt(GET_Y_LPARAM(l)-inset-app.gridThumbGrab,track,minimum),false);
        else if(!app.gridScrollHover){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};TrackMouseEvent(&tracking);
            app.gridScrollHover=true;app.showGridBar();InvalidateRect(hwnd,nullptr,FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:app.gridScrollHover=false;app.showGridBar();InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_LBUTTONUP:case WM_CANCELMODE:
        if(GetCapture()==hwnd)ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:app.gridThumbGrab=-1;app.showGridBar();InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_NCDESTROY:RemoveWindowSubclass(hwnd,gridScrollSkin,key);break;
    }
    return DefSubclassProc(hwnd,msg,w,l);
}

// One colour for the whole picture behind the launcher, or that of the theme where there is none.
COLORREF App::launcherPictureTone() const {
    if(!launcherScreen()||!backdropPicture.pixels)return palette().base;
    constexpr int across=8,down=5;
    int r=0,g=0,b=0;
    for(int row=0;row<down;++row)for(int column=0;column<across;++column){
        const auto x=static_cast<size_t>(backdropPicture.size.cx)*(2*column+1)/(2*across);
        const auto y=static_cast<size_t>(backdropPicture.size.cy)*(2*row+1)/(2*down);
        const auto pixel=backdropPicture.pixels[y*static_cast<size_t>(backdropPicture.size.cx)+x];
        r+=pixel>>16&255;g+=pixel>>8&255;b+=pixel&255;
    }
    constexpr int count=across*down;
    return RGB(r/count,g/count,b/count);
}

// What the content lies on where it does not lie on the picture itself: the window, or a card on the picture.
COLORREF App::launcherBackground() const {
    const auto colors=palette();
    if(highContrast()||!launcherScreen()||!backdropPicture.pixels)return colors.base;
    const auto under=launcherPictureTone();
    return launcher::backdropReadable(backdropTone,lightTheme()?ui::mix(under,RGB(255,255,255),launcher::cardBaseLight):
        ui::mix(ui::mix(under,colors.base,launcher::cardBase),colors.text,launcher::cardTint));
}

// The tile that holds the small icons of a folder.
COLORREF App::launcherFolderFace() const {
    const auto colors=palette();
    if(highContrast())return colors.card;
    const bool onPicture=launcherScreen()&&gridFolders.empty()&&!searchVisible()&&backdropPicture.pixels;
    if(!onPicture)return ui::mix(launcherBackground(),colors.text,.07);
    const auto under=launcherPictureTone();
    return lightTheme()?ui::mix(under,RGB(255,255,255),.6):ui::mix(under,colors.text,.12);
}

// The edge of such a card or window, which only helps where the two sides are alike.
COLORREF App::launcherEdge() const {
    const auto colors=palette();
    return highContrast()?colors.line:ui::mix(launcherBackground(),colors.text,.08);
}

// Secondary text and signs on it.
COLORREF App::launcherQuiet() const {
    const auto colors=palette();
    return ui::readable(colors.quiet,colors.text,launcherBackground());
}

// The plate under the pointer (level 1) or under a press (level 2), on top of what lies beneath it. The
// theme's raised colour is close to the launcher's own surface, where a plate in it cannot be seen.
COLORREF App::launcherFace(COLORREF under,double level) const {
    const auto colors=palette();
    if(highContrast())return level<=launcher::hoverLevel?ui::mix(under,colors.raised,level):
        ui::mix(colors.raised,colors.hover,level-launcher::hoverLevel);
    return ui::mix(under,colors.text,level<=launcher::hoverLevel?.065*level:.065+.045*(level-launcher::hoverLevel));
}

bool App::gridMotionEnabled() const {
    return animationsEnabled()&&cfg.launcherMotion&&!safe&&!cfg.saver&&!remoteStill();
}

// The level of a control on the way to target. Without motion it is the target itself.
double App::launcherLevel(HWND control,double target) {
    if(!gridMotionEnabled()){launcherFades.erase(control);return target;}
    auto found=launcherFades.find(control);
    if(found==launcherFades.end()){
        if(target==launcher::restLevel)return target;
        found=launcherFades.emplace(control,ControlFade{}).first;
    }
    auto& fade=found->second;
    if(fade.target!=target){
        if(fade.level==fade.target)fade.last=std::chrono::steady_clock::now();
        fade.target=target;
        scheduleFrame();
        if(!frameArmed){launcherFades.erase(found);return target;}
    }
    return fade.level;
}

void App::repaintLauncherControl(HWND control) {
    if(control!=find){InvalidateRect(control,nullptr,FALSE);return;}
    const auto field=launcherChrome().field; // The window draws the surface around the edit control.
    InvalidateRect(tool,&field,FALSE);
}

// Keeps the list as it looks now on top of it, to fade out once the new one is painted. A second change
// while it fades keeps what is on screen, so nothing jumps back.
void App::beginGridFade() {
    // On the whole screen the content changes with pictures on the stage (launcher_screen.cpp).
    if(launcherScreen()){endGridFade();return;}
    if(!gridViewport||toolClosing||launcherStarted||!IsWindowVisible(gridViewport)||!gridMotionEnabled()){
        endGridFade();return;
    }
    if(!gridFade.capture(gridViewport,0)||!gridFade.show(1)){
        static bool reported;
        if(!std::exchange(reported,true))log(L"Launcher transition image unavailable; changing directly");
        endGridFade();return;
    }
    gridFadeStarted.reset();
    scheduleFrame();
    if(!frameArmed)endGridFade();
}

void App::endGridFade() {
    gridFade.reset();
    gridFadeStarted.reset();
}

void App::showGridBar() {
    if(!gridScroll)return;
    KillTimer(bar,gridBarTimer);
    // Where the timer cannot be set the bar stays, which is how it was before it learned to hide.
    if(!gridBarStays&&!gridScrollHover&&gridThumbGrab<0)SetTimer(bar,gridBarTimer,launcher::scrollBarHoldMs,nullptr);
    fadeGridBar(1);
}

void App::fadeGridBar(double target) {
    if(!gridScroll)return;
    if(gridBarLevel==gridBarTarget)gridBarFrame=std::chrono::steady_clock::now();
    gridBarTarget=target;
    if(gridBarLevel==target)return;
    if(gridMotionEnabled()){
        scheduleFrame();
        if(frameArmed)return;
    }
    gridBarLevel=target;
    InvalidateRect(gridScroll,nullptr,FALSE);
}

bool App::launcherFading() const {
    return screenMoving()||gridFade.active()||gridBarLevel!=gridBarTarget||
        std::any_of(launcherFades.begin(),launcherFades.end(),
            [](const auto& entry){return entry.second.level!=entry.second.target;});
}

void App::animateLauncherFades() {
    if(!tool||toolType==Tool::settings)return;
    animateScreenMotion();
    const auto now=std::chrono::steady_clock::now();
    const double speed=motionSpeed*cfg.launcherSpeed/100.;
    for(auto entry=launcherFades.begin();entry!=launcherFades.end();){
        auto& fade=entry->second;
        if(fade.level!=fade.target){
            const std::chrono::duration<double,std::milli> age=now-std::exchange(fade.last,now);
            fade.level=launcher::approach(fade.level,fade.target,age.count()*speed);
            repaintLauncherControl(entry->first);
        }
        if(fade.level==launcher::restLevel&&fade.target==launcher::restLevel)entry=launcherFades.erase(entry);
        else ++entry;
    }
    if(gridBarLevel!=gridBarTarget){
        const std::chrono::duration<double,std::milli> age=now-std::exchange(gridBarFrame,now);
        gridBarLevel=launcher::fadeBar(gridBarLevel,gridBarTarget,age.count()*speed);
        if(gridScroll)InvalidateRect(gridScroll,nullptr,FALSE);
    }
    if(!gridFade.active())return;
    if(!gridFadeStarted){
        // The new list is painted under the image before any of it shows through.
        RedrawWindow(gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        GdiFlush();
        gridFadeStarted=std::chrono::steady_clock::now();
        gridFadeOffset=gridOffset;
        return;
    }
    const std::chrono::duration<double,std::milli> age=now-*gridFadeStarted;
    const double progress=age.count()*speed/launcher::contentMs;
    // A list that scrolls on would move under a picture that stays.
    if(progress>=1||gridOffset!=gridFadeOffset||!gridFade.show(1-ui::ease(progress)))endGridFade();
}

// Where no further frame can be asked for, everything takes its final look at once.
void App::finishLauncherFades() {
    // This is also where every frame ends after which nothing moves any more. Pages that a hand holds need no
    // frame: they follow the mouse and stay. Stopped here, a drag lost its pictures as soon as anything else
    // in the app, the fade of a button under the pointer for one, had finished moving.
    if(screenPress.dragging){backdropFade.reset();backdropFadeStarted.reset();}
    else stopScreenMotion(true);
    for(auto& [control,fade]:launcherFades){
        if(fade.level==fade.target)continue;
        fade.level=fade.target;
        repaintLauncherControl(control);
    }
    if(gridBarLevel!=gridBarTarget){
        gridBarLevel=gridBarTarget;
        if(gridScroll)InvalidateRect(gridScroll,nullptr,FALSE);
    }
    endGridFade();
}

void App::stopLauncherFades() {
    stopScreenMotion(false);
    launcherFades.clear();
    endGridFade();
    KillTimer(bar,gridBarTimer);
    gridBarLevel=gridBarTarget=0;
}

void App::buildSearchField() {
    const auto add=[&](const wchar_t* name,int id,bool visible=true) {
        const auto control=visible?button(tool,name,id,0,0,0,0):
            child(tool,L"BUTTON",name,id,0,0,0,0,BS_OWNERDRAW|WS_TABSTOP|BS_NOTIFY,false);
        if(control){
            if(!visible)SetWindowSubclass(control,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
            toolChildren.push_back(control);
        }
        return control;
    };
    if(toolType==Tool::apps)add(backTip,gridBackId,!gridFolders.empty());
    find=child(tool,L"EDIT",L"",setting+90,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    if(find){
        toolChildren.push_back(find);
        const auto fieldFont=launcherFont(editFont);
        if(fieldFont!=editFont)SendMessageW(find,WM_SETFONT,reinterpret_cast<WPARAM>(fieldFont),FALSE);
        SetWindowSubclass(find,searchInputSkin,2,reinterpret_cast<DWORD_PTR>(this));
        SendMessageW(find,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
        if(!latestSearch.empty()){
            SetWindowTextW(find,latestSearch.c_str());
            // Setting the text is told like typing. The list is filled right after this in any case, and would be
            // filled and painted as a whole once more as soon as the window is there.
            KillTimer(bar,searchTimer);
            SendMessageW(find,EM_SETSEL,latestSearch.size(),latestSearch.size());
        }
        nameControl(find,L"検索");
    }
    add(clearTip,gridClearId,!latestSearch.empty());
    if(toolType==Tool::apps){
        add(optionsTip,gridOptionsId,!searchVisible()&&(!launcherScreen()||latestSearch.empty()));
        if(!launcherScreen())add(cfg.launcherList?gridTip:listTip,gridModeId,!searchVisible());
    }

    gridTooltip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,tool,nullptr,instance(),nullptr);
    if(gridTooltip){
        toolChildren.push_back(gridTooltip);
        SendMessageW(gridTooltip,TTM_SETMAXTIPWIDTH,0,lp(310));
        // The actions show an icon only, so each says what it does.
        const std::array<std::pair<int,const wchar_t*>,4> tips{{{gridBackId,backTip},{gridClearId,clearTip},
            {gridOptionsId,optionsTip},{gridModeId,cfg.launcherList?gridTip:listTip}}};
        for(const auto& [id,text]:tips){
            if(!GetDlgItem(tool,id))continue;
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            tip.hwnd=tool;tip.uId=reinterpret_cast<UINT_PTR>(GetDlgItem(tool,id));
            tip.lpszText=const_cast<wchar_t*>(text);
            SendMessageW(gridTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
}

void App::buildLauncher() {
    buildSearchField();
    gridViewport=CreateWindowExW(WS_EX_CONTROLPARENT,launcherViewportClass,L"アプリ一覧",
        WS_CHILD|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
    if(gridViewport)toolChildren.push_back(gridViewport);
    if(launcherScreen()){
        indexApps();
        fillResults();
        return;
    }
    // Headings come before the tiles in the viewport and stay until the launcher closes.
    for(const int kind:{launcher::sectionPinned,launcher::sectionRecent,launcher::sectionFrequent,launcher::sectionAll}){
        if(!gridViewport)break;
        const auto control=CreateWindowExW(0,L"BUTTON",sectionNames[kind],WS_CHILD|BS_OWNERDRAW|BS_NOTIFY|WS_TABSTOP,
            0,0,1,1,gridViewport,reinterpret_cast<HMENU>(static_cast<INT_PTR>(gridSectionId+kind)),instance(),nullptr);
        if(control)SetWindowSubclass(control,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
        gridHeadings[kind]=control;
    }
    gridScroll=child(tool,L"SCROLLBAR",L"アプリ一覧のスクロール",gridScrollId,0,0,1,1,SBS_VERT,false);
    gridThumbGrab=-1;gridScrollHover=false;
    if(gridScroll){
        toolChildren.push_back(gridScroll);
        SetWindowSubclass(gridScroll,gridScrollSkin,1,reinterpret_cast<DWORD_PTR>(this));
    }
    if(!toolList)buildSearchList();
    indexApps();
    fillResults();
    // "Always show scroll bars" in the accessibility settings of Windows.
    DWORD dynamic=1,size=sizeof(dynamic);
    RegGetValueW(HKEY_CURRENT_USER,L"Control Panel\\Accessibility",L"DynamicScrollbars",RRF_RT_REG_DWORD,
        nullptr,&dynamic,&size);
    gridBarStays=!dynamic||highContrast();
    // It shows when the launcher opens, so that a longer list can be seen to be longer.
    gridBarLevel=gridBarTarget=1;
    showGridBar();
}

std::wstring App::launcherCaption() const {
    std::wstring caption=!gridFolders.empty()?gridFolders.back().item.name:
        gridFilter!=launcher::Filter::all?filters[static_cast<size_t>(gridFilter)]:L"";
    if(gridOrder!=launcher::Order::name){
        if(!caption.empty())caption+=L"  ·  ";
        caption+=orders[static_cast<size_t>(gridOrder)];
    }
    return caption;
}

launcher::Chrome App::launcherChrome() const {
    if(launcherScreen())
        return launcher::measureScreen(launcherContent(),static_cast<int>(launcherScale()),!screenCaption().empty(),1).chrome;
    RECT area{};GetClientRect(tool,&area);
    return launcher::measureChrome(width(area),height(area),static_cast<int>(launcherScale()),
        !gridFolders.empty(),toolType==Tool::apps&&!launcherCaption().empty(),searchVisible(),toolType==Tool::search);
}

// The room for the scroll bar beside the list, and the width that is left for the columns.
int App::gridGutter() const { return std::max(lp(16),GetSystemMetricsForDpi(SM_CXVSCROLL,launcherDpi?launcherDpi:dpi)); }
int App::gridViewportWidth() const {
    RECT area{};GetClientRect(tool,&area);
    return std::max(1,width(area)-2*lp(launcher::inset)-gridGutter()-lp(4));
}

void App::positionLauncherHeader() {
    if(!find)return;
    const auto chrome=launcherChrome();
    const auto place=[&](HWND control,int x,int y,int width,int height,bool show=true) {
        if(!control)return;
        const int w=std::max(1,width),h=std::max(1,height);
        if(sameChildBounds(tool,control,{x,y,x+w,y+h},show))return;
        SetWindowPos(control,nullptr,x,y,w,h,
            SWP_NOZORDER|SWP_NOACTIVATE|(show?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    };
    const auto byId=[&](int id){return GetDlgItem(tool,id);};
    const auto placeIn=[&](int id,const RECT& box,bool show=true){
        place(byId(id),box.left,box.top,width(box),height(box),show);
    };
    if(!launcherScreen())placeIn(gridBackId,chrome.back,!gridFolders.empty());
    TEXTMETRICW text{};
    if(const auto dc=GetDC(find)){
        const auto old=SelectObject(dc,launcherFont(editFont));
        GetTextMetricsW(dc,&text);
        SelectObject(dc,old);
        ReleaseDC(find,dc);
    }
    const int editHeight=std::max(lp(18),static_cast<int>(text.tmHeight));
    place(find,chrome.editLeft,chrome.field.top+(height(chrome.field)-editHeight)/2,
        chrome.editRight-chrome.editLeft,editHeight);
    const auto scope=!gridFolders.empty()?gridFolders.back().item.name:
        gridFilter!=launcher::Filter::all?std::wstring(filters[static_cast<size_t>(gridFilter)]):std::wstring{};
    const auto cue=scope.empty()?std::wstring(L"アプリ・設定・ファイルを検索"):L"「"+scope+L"」内を検索";
    const bool plain=!searchVisible()&&(!launcherScreen()||latestSearch.empty()); // There both buttons share a place.
    const bool toolShown=tool&&IsWindowVisible(tool)!=FALSE;
    wchar_t shown[160]{};
    if(!SendMessageW(find,EM_GETCUEBANNER,reinterpret_cast<WPARAM>(shown),static_cast<LPARAM>(std::size(shown)))||cue!=shown){
        // The field would clear itself at once and stay empty until everything else has changed.
        if(toolShown)SendMessageW(find,WM_SETREDRAW,FALSE,0);
        SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(cue.c_str()));
        if(toolShown){
            SendMessageW(find,WM_SETREDRAW,TRUE,0);
            InvalidateRect(find,nullptr,TRUE);
        }
    }
    placeIn(gridClearId,chrome.clear,!latestSearch.empty());
    placeIn(gridOptionsId,chrome.options,plain);
    if(launcherScreen()){
        placeScreenHeader();
        return;
    }
    placeIn(gridModeId,chrome.mode,!searchVisible());
    placeIn(setting+98,chrome.mode);
    const auto mode=cfg.launcherList?gridTip:listTip;
    if(const auto button=byId(gridModeId);button&&windowText(button)!=mode){
        SetWindowTextW(button,mode);
        if(gridTooltip){
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND;tip.hwnd=tool;tip.uId=reinterpret_cast<UINT_PTR>(button);
            tip.lpszText=const_cast<wchar_t*>(mode);
            SendMessageW(gridTooltip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
}

void App::positionGrid() {
    if(!gridViewport||!find)return;
    if(launcherScreen()){positionScreen();return;}
    positionLauncherHeader();
    const auto chrome=launcherChrome();
    const int left=lp(launcher::inset);
    const auto place=[&](HWND control,int x,int y,int width,int height,bool show=true) {
        if(!control)return;
        const int w=std::max(1,width),h=std::max(1,height);
        if(sameChildBounds(tool,control,{x,y,x+w,y+h},show))return;
        SetWindowPos(control,nullptr,x,y,w,h,
            SWP_NOZORDER|SWP_NOACTIVATE|(show?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    };
    const int viewportTop=chrome.listTop;
    const int viewportHeight=chrome.listBottom-viewportTop;
    const int gutter=gridGutter();
    const int viewportWidth=gridViewportWidth();
    const int right=chrome.mode.right;
    const int rowHeight=lp(cfg.launcherList?std::max(listHeight,cfg.launcherIcon+14):std::max(gridHeight,cfg.launcherIcon+53));
    gridLayout=launcher::measure(viewportWidth,viewportHeight,lp(launcher::tileWidths[cfg.launcherDensity]),rowHeight,
        gridMatches.size(),cfg.launcherList);
    for(const auto& section:gridSections)
        gridLayout.sections.push_back({section.first,section.count,gridHeadingHeight(section),
            section.kind==launcher::sectionRecent&&!cfg.launcherList?gridRecentColumns():0,
            section.kind==launcher::sectionRecent&&!cfg.launcherList?lp(55):0});
    place(gridViewport,left,viewportTop,viewportWidth,viewportHeight);
    place(gridScroll,right-gutter,viewportTop,gutter,viewportHeight,gridLayout.maximum()>0);
    // A new tile starts with its name, in its place: showGridOffset() then has nothing left to change on it.
    const auto first=gridLayout.first(gridOffset),last=gridLayout.last(gridOffset);
    while(gridButtons.size()<gridLayout.poolSize()){
        const auto slot=gridButtons.size(), item=first+slot;
        const bool used=item<last;
        const auto bounds=used?gridLayout.bounds(item,gridOffset):RECT{0,0,1,1};
        const auto tile=CreateWindowExW(0,L"BUTTON",used?gridMatches[item].name.c_str():L"",
            WS_CHILD|BS_OWNERDRAW|WS_TABSTOP|(used?WS_VISIBLE:0),bounds.left,bounds.top,width(bounds),height(bounds),
            gridViewport,reinterpret_cast<HMENU>(static_cast<INT_PTR>(gridItemId+static_cast<int>(slot))),instance(),nullptr);
        if(!tile)break;
        SendMessageW(tile,WM_SETFONT,reinterpret_cast<WPARAM>(launcherFont(font)),FALSE);
        SetWindowSubclass(tile,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
        gridButtons.push_back(tile);
        if(gridTooltip){
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            tip.hwnd=gridViewport;tip.uId=reinterpret_cast<UINT_PTR>(tile);
            tip.lpszText=LPSTR_TEXTCALLBACKW;
            SendMessageW(gridTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
    scrollGrid(gridOffset,false);
    gridPictures.clear();
    // showGridOffset() repaints only the tiles whose item changed. Here their size may have changed as well.
    RedrawWindow(gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
    InvalidateRect(tool,nullptr,FALSE);
}

void App::filterGrid() {
    if(!gridViewport||!find||appSearch)return; // The search shows its results in its own list.
    collectGridMatches({});
    gridBindingsDirty=true;
    positionGrid();
}

// Puts the apps and folders of the folder and filter on screen into gridMatches: all of them, or those a query
// finds there and below.
void App::collectGridMatches(const std::wstring& query) {
    const auto folder=gridFolders.empty()?std::wstring{}:gridFolders.back().item.target;
    const auto prefix=folder+L"\\";
    const bool root=folder.empty(), global=root&&(gridFilter==launcher::Filter::favorites||gridFilter==launcher::Filter::recent);
    const bool sectioned=root&&query.empty()&&gridFilter==launcher::Filter::all&&gridOrder==launcher::Order::name;
    const bool needRecent=gridOrder==launcher::Order::recent||(root&&gridFilter==launcher::Filter::recent);
    const bool needFrequent=gridOrder==launcher::Order::frequent;
    const bool needUsage=needRecent||needFrequent||(sectioned&&!launcherScreen()&&(cfg.launcherRecent||cfg.launcherFrequent));
    if(needUsage&&!launcherUsesRead&&!safe){
        launcherUses=loadLauncherUsage(dataPath());
        launcherUsesRead=true;
    }
    const auto recents=needRecent?recentTargets():std::vector<std::wstring>{};
    const auto frequents=needFrequent?frequentTargets(launcherUses,1):std::vector<std::wstring>{};
    const auto recentRank=[&](const AppItem& item){
        return rank(recents,[&](const auto& target){return sameTarget(item,target);});
    };
    const auto frequentRank=[&](const AppItem& item){
        return rank(frequents,[&](const auto& target){return sameTarget(item,target);});
    };
    const auto favoriteRank=[&](const AppItem& item){
        return rank(cfg.launcherFavorites,[&](const auto& saved){return sameTarget(item,saved);});
    };
    gridMatches.clear();gridSections.clear();
    {
        std::lock_guard lock(index.mutex);
        indexReady=index.ready;
        for(const auto& item:index.menu){
            const bool inFolder=equal(item.group,folder);
            const bool inSubfolder=!query.empty()&&(root||
                (item.group.size()>=prefix.size()&&equal(item.group.substr(0,prefix.size()),prefix)));
            if(!(global||inFolder||inSubfolder)||!matchesSearch(item.name,query))continue;
            if(root){
                if(gridFilter==launcher::Filter::folders&&item.kind!=AppKind::folder)continue;
                if(gridFilter==launcher::Filter::recent&&(item.kind!=AppKind::application||recentRank(item)==INT_MAX))continue;
                if(gridFilter==launcher::Filter::favorites&&(item.kind!=AppKind::application||favoriteRank(item)==INT_MAX))continue;
            }
            gridMatches.push_back(item);
        }
        // A folder on the whole screen shows up to nine of its apps, three in a row.
        if(query.empty()||gridFolderIcons.empty())gridFolderIcons=folderIconTargets(index.menu,launcherScreen()?9:4);
        if(sectioned&&!gridMatches.empty()){
            if(launcherScreen())orderScreenPages();
            else buildGridSections(index.menu);
        }
    }
    // The catalog is already ordered by the user's Windows collation. Equal ranks preserve that order.
    if(gridOrder!=launcher::Order::name){
        std::stable_sort(gridMatches.begin(),gridMatches.end(),[&](const auto& a,const auto& b){
            return gridOrder==launcher::Order::recent?recentRank(a)<recentRank(b):
                gridOrder==launcher::Order::frequent?frequentRank(a)<frequentRank(b):favoriteRank(a)<favoriteRank(b);
        });
    }
}

int App::gridRecentColumns() const {
    return std::clamp(gridViewportWidth()/std::max(1,lp(205)),1,3);
}

std::vector<std::wstring> App::recentTargets() const {
    // The apps opened since the start, from here or from the search window, then those of earlier runs.
    std::vector<std::wstring> targets;
    for(const auto& app:recentApps)targets.push_back(app.target);
    for(auto& target:latestTargets(launcherUses))
        if(std::none_of(targets.begin(),targets.end(),[&](const auto& known){return equal(known,target);}))
            targets.push_back(std::move(target));
    return targets;
}

// Splits the list of the root, which gridMatches holds in name order, into its sections.
void App::buildGridSections(const std::vector<AppItem>& catalog) {
    auto all=std::move(gridMatches);
    gridMatches.clear();
    const auto folded=[&](int kind){return (cfg.launcherCollapsed>>kind&1)!=0;};
    // One row of the grid, a few lines of the list, for the sections that would otherwise grow without end.
    const auto row=cfg.launcherList?size_t{4}:static_cast<size_t>(launcher::measure(
        gridViewportWidth(),1,lp(launcher::tileWidths[cfg.launcherDensity]),1,0,false).columns);
    std::vector<std::wstring> placed; // Shown by a section further up.
    const auto add=[&](int kind,const std::vector<std::wstring>& targets,size_t most){
        std::vector<AppItem> found;
        for(const auto& target:targets){
            if(found.size()>=most)break;
            if(std::any_of(placed.begin(),placed.end(),[&](const auto& shown){return equal(shown,target);}))continue;
            const auto item=std::find_if(catalog.begin(),catalog.end(),[&](const AppItem& entry){
                return entry.kind==AppKind::application&&sameTarget(entry,target);
            });
            if(item==catalog.end())continue;
            found.push_back(*item);
            placed.push_back(target);
        }
        if(found.empty())return;
        gridSections.push_back({gridMatches.size(),folded(kind)?0:found.size(),kind,{}});
        if(!folded(kind))gridMatches.insert(gridMatches.end(),found.begin(),found.end());
    };
    if(cfg.launcherPinned)add(launcher::sectionPinned,cfg.launcherFavorites,SIZE_MAX);
    if(cfg.launcherRecent)add(launcher::sectionRecent,recentTargets(),cfg.launcherList?4:2*gridRecentColumns());
    if(cfg.launcherFrequent)add(launcher::sectionFrequent,frequentTargets(launcherUses,frequentUses),row);
    if(!cfg.launcherAll)return;
    if(folded(launcher::sectionAll)){
        gridSections.push_back({gridMatches.size(),0,launcher::sectionAll,{}});
        return;
    }
    // Names of one group need not be neighbours in the order of Windows.
    std::stable_sort(all.begin(),all.end(),[](const AppItem& a,const AppItem& b){
        return launcher::initialGroup(a.name)<launcher::initialGroup(b.name);
    });
    // Letter headings suit the list. In the grid most letters would leave a row with a single tile, so the
    // tiles follow one another in the same order.
    if(!cfg.launcherList){
        gridSections.push_back({gridMatches.size(),all.size(),launcher::sectionAll,{}});
        gridMatches.insert(gridMatches.end(),all.begin(),all.end());
        return;
    }
    int kind=launcher::sectionAll; // The heading stands above the first letter.
    for(size_t first=0;first<all.size();){
        const int group=launcher::initialGroup(all[first].name);
        size_t end=first+1;
        while(end<all.size()&&launcher::initialGroup(all[end].name)==group)++end;
        gridSections.push_back({gridMatches.size(),end-first,kind,launcher::initialTitle(group)});
        gridMatches.insert(gridMatches.end(),all.begin()+first,all.begin()+end);
        kind=-1;first=end;
    }
}

int App::gridHeadingHeight(const GridSection& section) const {
    // A heading below another section keeps a little away from it.
    const bool below=!gridSections.empty()&&&section!=gridSections.data();
    return (section.kind>=0?lp(headingHeight+(below?headingGap:0)):0)+(section.letter.empty()?0:lp(letterHeight));
}

// Where the button of a section's heading stands in the list: below the gap, above its letter.
int App::gridHeadingTop(size_t at) const {
    const auto& section=gridSections[at];
    return gridLayout.sectionTop(at)+gridHeadingHeight(section)-lp(headingHeight)
        -(section.letter.empty()?0:lp(letterHeight));
}

void App::placeGridHeadings() {
    for(int kind=0;kind<launcher::sectionKinds;++kind){
        const auto button=gridHeadings[kind];
        if(!button)continue;
        const auto section=std::find_if(gridSections.begin(),gridSections.end(),
            [kind](const GridSection& entry){return entry.kind==kind;});
        const bool shown=(GetWindowLongPtrW(button,GWL_STYLE)&WS_VISIBLE)!=0;
        if(section==gridSections.end()){
            if(shown)ShowWindow(button,SW_HIDE);
            continue;
        }
        // The name says that a section is folded, also to a screen reader.
        const auto name=std::wstring(sectionNames[kind])+((cfg.launcherCollapsed>>kind&1)?L"（折りたたみ中）":L"");
        if(windowText(button)!=name){SetWindowTextW(button,name.c_str());InvalidateRect(button,nullptr,FALSE);}
        const int top=gridHeadingTop(static_cast<size_t>(section-gridSections.begin()))-gridOffset;
        const RECT bounds{0,top,gridLayout.width,top+lp(headingHeight)};
        RECT placed{};
        if(shown&&GetWindowRect(button,&placed)){
            MapWindowPoints(nullptr,gridViewport,reinterpret_cast<POINT*>(&placed),2);
            if(EqualRect(&placed,&bounds))continue;
        }
        SetWindowPos(button,nullptr,bounds.left,bounds.top,width(bounds),height(bounds),
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
    }
}

// The letters of the list of all apps are painted by the viewport, so that they move with its picture.
void App::drawGridLetters(HDC dc,const RECT& dirty) {
    for(size_t i=0;i<gridSections.size()&&i<gridLayout.sections.size();++i){
        const auto& section=gridSections[i];
        if(section.letter.empty())continue;
        const int top=gridLayout.sectionTop(i)-gridOffset+gridHeadingHeight(section)-lp(letterHeight);
        const RECT line{lp(13),top,gridLayout.width-lp(8),top+lp(letterHeight)};
        if(line.bottom<=dirty.top||line.top>=dirty.bottom)continue;
        surfaceText(dc,section.letter,line,launcherFont(smallFont),palette().quiet);
    }
}

void App::drawGridHeading(const DRAWITEMSTRUCT& item) {
    if(!RectVisible(item.hDC,&item.rcItem))return;
    const auto kind=static_cast<int>(item.CtlID)-gridSectionId;
    if(kind<0||kind>=launcher::sectionKinds)return;
    bufferedPaint(item.hDC,item.rcItem,[&](HDC dc){
        const auto colors=palette();
        const auto bounds=item.rcItem;
        const double level=launcherLevel(item.hwndItem,
            GetPropW(item.hwndItem,buttonHover)?launcher::hoverLevel:launcher::restLevel);
        const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
        ui::fill(dc,bounds,launcherBackground());
        RECT face=bounds;InflateRect(&face,-lp(3),-lp(3));
        if(level>0||focus)ui::card(dc,face,lp(8),level>0?launcherFace(launcherBackground(),level):CLR_INVALID,
            focus?colors.focus:CLR_INVALID);
        SIZE text{};
        const auto old=SelectObject(dc,launcherFont(bold));
        const std::wstring_view name=sectionNames[kind];
        GetTextExtentPoint32W(dc,name.data(),static_cast<int>(name.size()),&text);
        SelectObject(dc,old);
        const int left=lp(13),right=std::min(static_cast<int>(bounds.right)-lp(32),left+static_cast<int>(text.cx)+lp(2));
        ui::label(dc,std::wstring(name),{left,bounds.top,right,bounds.bottom},launcherFont(bold),colors.text,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        const int size=lp(12);
        ui::icon(dc,(cfg.launcherCollapsed>>kind&1)?Glyph::chevron:Glyph::chevronDown,
            symbolAt(right+lp(6),(height(bounds)-size)/2+bounds.top,size),colors.quiet);
    });
}

void App::revealGridHeading(int kind) {
    const auto section=std::find_if(gridSections.begin(),gridSections.end(),
        [kind](const GridSection& entry){return entry.kind==kind;});
    if(section==gridSections.end())return;
    const int top=gridHeadingTop(static_cast<size_t>(section-gridSections.begin()));
    if(top<gridOffset)scrollGrid(top,false);
    else if(top+lp(headingHeight)>gridOffset+gridLayout.height)scrollGrid(top+lp(headingHeight)-gridLayout.height,false);
}

void App::toggleGridSection(int kind) {
    if(toolClosing||kind<0||kind>=launcher::sectionKinds)return;
    cfg.launcherCollapsed^=1<<kind;
    settingsChanged();
    stopGridScroll();
    beginGridFade();
    filterGrid();
}

void App::forgetLauncherUses() {
    launcherUses.clear();
    recentApps.clear();
    if(safe||dataPath().empty())return;
    std::error_code error;
    fs::remove(dataPath()/launcherUsageFile,error);
    if(error)log(L"Could not remove the record of opened apps.");
}

// Turns the ring of tiles so that each one stays with its item when the first visible item changes: the tiles
// of the rows that left take the rows that arrive. Control IDs and the Tab order follow the new places.
void App::turnGridTiles(size_t from) {
    const auto count=gridButtons.size();
    const bool down=gridFirst>from;
    const auto turned=down?gridFirst-from:from-gridFirst;
    if(!turned||turned>=count)return;
    const auto place=[&](HWND tile,HWND after){
        SetWindowPos(tile,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
    };
    if(down){
        std::rotate(gridButtons.begin(),gridButtons.begin()+turned,gridButtons.end());
        for(auto slot=count-turned;slot<count;++slot)place(gridButtons[slot],HWND_BOTTOM);
    }else{
        std::rotate(gridButtons.begin(),gridButtons.end()-turned,gridButtons.end());
        for(auto slot=turned;slot-->0;)place(gridButtons[slot],HWND_TOP);
    }
    for(size_t slot=0;slot<count;++slot)SetWindowLongPtrW(gridButtons[slot],GWLP_ID,gridItemId+static_cast<int>(slot));
}

void App::showGridOffset(int offset) {
    if(launcherScreen()){showGridPage(offset);return;}
    const auto priorFirst=gridFirst;
    const auto priorOffset=gridOffset;
    gridOffset=gridLayout.offset(offset);
    gridFirst=gridLayout.first(gridOffset);
    const auto last=gridLayout.last(gridOffset);
    const auto visible=std::min(last-gridFirst,gridButtons.size());
    // Windows moves the tiles that stay on screen together with their picture. Moving each of them on its own
    // painted nearly all of them again.
    const int moved=gridBindingsDirty?0:priorOffset-gridOffset;
    // Where this fails, the tiles are placed one by one below.
    if(moved&&std::abs(moved)<gridLayout.height)
        ScrollWindowEx(gridViewport,0,moved,nullptr,nullptr,nullptr,nullptr,SW_SCROLLCHILDREN|SW_INVALIDATE);
    if(gridBindingsDirty||priorFirst!=gridFirst||visibleGrid.size()!=visible){
        const auto shown=visibleGrid.size();
        if(!gridBindingsDirty)turnGridTiles(priorFirst);
        const auto kept=[&](size_t slot){
            const auto item=gridFirst+slot;
            return !gridBindingsDirty&&slot<visible&&item>=priorFirst&&item<priorFirst+shown;
        };
        const auto slotOf=[&](HWND control){
            return static_cast<size_t>(std::find(gridButtons.begin(),gridButtons.end(),control)-gridButtons.begin());
        };
        if(const auto capture=GetCapture();capture&&GetParent(capture)==gridViewport&&slotOf(capture)<gridButtons.size()&&
            !kept(slotOf(capture)))
            SendMessageW(capture,WM_CANCELMODE,0,0);
        const auto focus=slotOf(GetFocus());
        const bool leaveRow=focus<gridButtons.size()&&!kept(focus); // Asked before visibleGrid changes.
        if(gridTooltip)SendMessageW(gridTooltip,TTM_POP,0,0);
        visibleGrid.assign(gridMatches.begin()+gridFirst,gridMatches.begin()+gridFirst+visible);
        for(size_t slot=0;slot<visible;++slot){
            if(kept(slot))continue;
            const auto tile=gridButtons[slot];
            gridPictures.erase(tile);
            launcherFades.erase(tile);
            if(windowText(tile)!=visibleGrid[slot].name)SetWindowTextW(tile,visibleGrid[slot].name.c_str());
            InvalidateRect(tile,nullptr,FALSE);
        }
        if(leaveRow)SetFocus(find);
        gridBindingsDirty=false;
        queueGridImages();
    }
    if(!launcher::positionTiles(gridButtons,visible,gridViewport,
        [&](size_t slot){return gridLayout.bounds(gridFirst+slot,gridOffset);}))
        log(L"Launcher tile placement failed");
    placeGridHeadings();
    // Where the picture was not moved as a whole, the letters still stand at their old places.
    if(!gridSections.empty()&&priorOffset!=gridOffset&&(!moved||std::abs(moved)>=gridLayout.height))
        InvalidateRect(gridViewport,nullptr,FALSE);
    if(gridScroll){
        SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,std::max(0,gridLayout.totalHeight()-1),
            static_cast<UINT>(gridLayout.height),gridOffset};
        // The control would draw its own face at once, so it is only told to repaint.
        SetScrollInfo(gridScroll,SB_CTL,&info,FALSE);
        InvalidateRect(gridScroll,nullptr,FALSE);
    }
    // The rows that arrive are painted in the same frame, not after the messages that wait.
    if(priorOffset!=gridOffset)showGridBar();
    if(moved){
        RedrawWindow(gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        if(gridScroll)UpdateWindow(gridScroll);
    }
}

void App::queueGridImages() {
    // On the whole screen the icons are kept at the size of the tiles (launcherShelf). One that is there large
    // enough is not asked for; one that is still in the store of the app moves over.
    const bool shelf=launcherScreen();
    const int tileSide=shelf?shelfTileSide():0,smallSide=shelf?shelfSmallSide():0;
    std::vector<std::wstring> move,touchVisible;
    gridImagesAsked.clear();
    std::unique_lock lock(index.mutex);
    index.pending.clear();
    const auto queue=[&](const std::wstring& target,int side,bool visible){
        if(shelf&&launcherShelf.side(target)>=side){
            // Never decompress packed icons while holding index.mutex, and leave adjacent pages packed
            // until warmScreenTiles() or a page turn actually draws them.
            if(visible&&std::find(touchVisible.begin(),touchVisible.end(),target)==touchVisible.end())
                touchVisible.push_back(target);
            return;
        }
        if(const auto found=index.images.find(target);found!=index.images.end()){
            if(shelf&&visible){
                if(std::find(move.begin(),move.end(),target)==move.end())move.push_back(target);
                return;
            }
            std::erase(index.cachedOrder,target);
            index.cachedOrder.push_back(target);
        }else if(index.pending.size()<96&&std::find(index.pending.begin(),index.pending.end(),target)==index.pending.end()){
            index.pending.push_back(target);
            if(shelf)gridImagesAsked.insert(target);
        }
    };
    const auto add=[&](const AppItem& item,bool visible){
        if(item.kind==AppKind::settings||item.kind==AppKind::plugin)return; // They are drawn as symbols.
        if(item.kind!=AppKind::folder)queue(item.target,tileSide,visible);
        else if(const auto group=gridFolderIcons.find(item.target);group!=gridFolderIcons.end())
            for(const auto& target:group->second)queue(target,smallSide,visible);
    };
    for(const auto& item:visibleGrid)add(item,true);
    // The row before and after, or the pages beside the one on screen, whose pictures slide in.
    const auto reach=launcherScreen()?gridPages.perPage():static_cast<size_t>(gridLayout.columns);
    const auto first=gridFirst>reach?gridFirst-reach:0;
    const auto visibleEnd=std::min(gridMatches.size(),gridFirst+visibleGrid.size());
    const auto last=std::min(gridMatches.size(),visibleEnd+reach);
    for(auto at=first;at<gridFirst;++at)add(gridMatches[at],false);
    for(auto at=visibleEnd;at<last;++at)add(gridMatches[at],false);
    dockImages.prioritize(index.pending,dockItems); // Replacing the grid queue must not lose Dock requests.
    index.work.notify_all();
    lock.unlock();
    if(!move.empty()){
        // Keep already-shelved icons of the visible page fresh before shelving new ones.
        for(const auto& target:touchVisible)launcherShelf.find(target);
        shelveLauncherIcons(move);
    }
}

// Icons have arrived from the loaders. On the whole screen they move to the icons of the pages first, also
// while the results of a search cover the pages: their tiles are painted again then, or they would show the
// sign for a missing icon until the launcher closes.
void App::takeGridImages(const std::vector<std::wstring>& arrived) {
    if(!tool||toolType==Tool::settings)return;
    const bool whole=launcherScreen();
    if(whole)shelveLauncherIcons(arrived);
    if(searchVisible()&&toolList){
        InvalidateRect(toolList,nullptr,FALSE);
        if(whole)forgetScreenTiles(arrived);
    }else if(toolType==Tool::apps)showGridImages(arrived);
    if(whole){
        askGridImagesLeft();
        if(dataProfile()==DataProfile::development&&!appSearch&&gridFolders.empty()&&gridOffset==0&&!visibleGrid.empty()){
            const auto wants=shelfWants(gridFirst,gridFirst+visibleGrid.size());
            size_t missing{};
            for(const auto& want:wants)if(launcherShelf.side(want.target)<want.side)++missing;
            noteLauncherIcons(tool,wants.size(),missing);
        }
    }
}

// Icons arrive one after another. Repainting every tile for each of them kept this thread busy for
// hundreds of milliseconds, so only the tiles that show one of them are painted again.
void App::showGridImages(const std::vector<std::wstring>& arrived) {
    if(launcherScreen())forgetScreenTiles(arrived);
    const auto has=[&](const std::wstring& target){return std::find(arrived.begin(),arrived.end(),target)!=arrived.end();};
    const auto shows=[&](const AppItem& item){
        if(item.kind!=AppKind::folder)return has(item.target);
        const auto group=gridFolderIcons.find(item.target);
        return group!=gridFolderIcons.end()&&std::any_of(group->second.begin(),group->second.end(),has);
    };
    for(size_t at=0;at<visibleGrid.size();++at){
        if(!shows(visibleGrid[at]))continue;
        gridPictures.erase(gridButtons[at]);
        InvalidateRect(gridButtons[at],nullptr,FALSE);
    }
}

void App::scrollGrid(int offset,bool animate) {
    if(appSearch)return; // The hidden list keeps its place, and gridMatches holds what the search found.
    if(launcherScreen()){turnGridPage(offset,animate);return;}
    gridScrollTarget=gridLayout.offset(offset);
    if(animate&&cfg.launcherSmooth&&(gridScrollMotion.active||gridScrollTarget!=gridOffset)&&gridMotionEnabled()){
        if(!gridScrollMotion.active)gridScrollFrame=std::chrono::steady_clock::now();
        gridScrollMotion.start(gridOffset);
        scheduleFrame();
        if(frameArmed)return;
    }
    stopGridScroll();
    showGridOffset(gridScrollTarget);
}

void App::animateGridScroll() {
    if(!gridScrollMotion.active||!gridViewport)return;
    const auto now=std::chrono::steady_clock::now();
    const std::chrono::duration<double,std::milli> elapsed=now-std::exchange(gridScrollFrame,now);
    const auto position=gridScrollMotion.advance(gridScrollTarget,elapsed.count()*motionSpeed*cfg.launcherSpeed/100.);
    if(position!=gridOffset)showGridOffset(position);
    if(!gridScrollMotion.active)gridPictures.clear();
}

void App::showGridLocation(int offset,std::wstring query) {
    gridOffset=offset;
    if(windowText(find)!=query){
        SetWindowTextW(find,query.c_str());
        SendMessageW(find,EM_SETSEL,query.size(),query.size()); // Typing goes on after the text, not before it.
    }
    KillTimer(bar,searchTimer);
    fillResults();
    SetFocus(find);
}

void App::openGridItem(size_t at) {
    if(toolClosing||at>=visibleGrid.size())return;
    const auto item=visibleGrid[at];
    if(item.kind==AppKind::folder)openGridFolder(item);
    else launchGridApp(item);
}

void App::openGridFolder(const AppItem& item) {
    const auto current=gridFolders.empty()?std::wstring{}:gridFolders.back().item.target;
    std::vector<GridFolder> opened{{item}};
    auto parent=item.group;
    if(!equal(parent,current)){
        std::lock_guard lock(index.mutex);
        while(!parent.empty()&&!equal(parent,current)){
            const auto found=std::find_if(index.menu.begin(),index.menu.end(),[&](const AppItem& entry){
                return entry.kind==AppKind::folder&&equal(entry.target,parent);
            });
            if(found==index.menu.end())break;
            opened.push_back({*found});
            parent=found->group;
        }
    }
    opened.back().parentOffset=gridOffset;
    opened.back().parentQuery=latestSearch;
    // The card of the folder grows from its tile; a folder that a search found, from the middle.
    std::optional<POINT> from;
    for(size_t slot=0;slot<visibleGrid.size()&&slot<gridButtons.size()&&!appSearch;++slot){
        RECT tile{};
        if(!equal(visibleGrid[slot].target,item.target)||!GetWindowRect(gridButtons[slot],&tile))continue;
        from=POINT{(tile.left+tile.right)/2,(tile.top+tile.bottom)/2};
        ScreenToClient(tool,&*from);
    }
    const bool swap=leaveScreenContent();
    beginGridFade();
    for(auto next=opened.rbegin();next!=opened.rend();++next)gridFolders.push_back(std::move(*next));
    showGridLocation(0,{});
    if(swap)enterScreenContent(1,ui::motion::folderScale,from,ui::motion::stage);
}

void App::launchGridApp(AppItem item) {
    if(toolClosing)return;
    if(item.kind==AppKind::plugin){
        // Only the plugin that offered the row is told its id. The app launches nothing for it.
        const auto* row=searchRow(item.target);
        if(row&&row->quickAction){
            // Copied: running it may rebuild the rows. The launcher stays, so that the row can say how it went.
            const auto plugin=row->plugin,action=row->id;
            runPluginQuickAction(plugin,action);
            refreshPluginSearch();
        }else if(row&&plugins&&plugins->activateSearch(row->plugin,row->id,row->generation))closeTool();
        return;
    }
    if(!launchTarget(item.target))return;
    if(item.kind==AppKind::settings||item.kind==AppKind::file){closeTool();return;}
    if(!launcherUsesRead&&!safe){
        launcherUses=loadLauncherUsage(dataPath());
        launcherUsesRead=true;
    }
    if(item.kind==AppKind::application&&!safe&&reviewAssets.empty()){
        recordLauncherUse(launcherUses,item.target,static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count()));
        if(!saveLauncherUsage(dataPath(),launcherUses))log(L"Could not save the record of opened apps.");
    }
    if(item.kind==AppKind::application){
        std::erase_if(recentApps,[&](const auto& prior){return sameTarget(prior,item.target);});
        recentApps.insert(recentApps.begin(),std::move(item));
        if(recentApps.size()>8)recentApps.pop_back();
    }
    closeTool();
}

void App::leaveGridFolder() {
    if(gridFolders.empty())return;
    const auto offset=gridFolders.back().parentOffset;
    auto query=std::move(gridFolders.back().parentQuery);
    const auto left=gridFolders.back().item.target;
    const bool swap=leaveScreenContent();
    beginGridFade();
    gridFolders.pop_back();
    showGridLocation(offset,std::move(query));
    if(!swap)return;
    // The card goes back to the tile that it came from.
    std::optional<POINT> to;
    for(size_t slot=0;slot<visibleGrid.size()&&slot<gridButtons.size()&&!appSearch;++slot){
        RECT tile{};
        if(!equal(visibleGrid[slot].target,left)||!GetWindowRect(gridButtons[slot],&tile))continue;
        to=POINT{(tile.left+tile.right)/2,(tile.top+tile.bottom)/2};
        ScreenToClient(tool,&*to);
    }
    enterScreenContent(ui::motion::folderScale,1,to,ui::motion::stageOut);
}

void App::launcherCommand(int id) {
    if(toolClosing)return;
    if(id==gridBackId){leaveGridFolder();return;}
    if(id==gridClearId){
        SetFocus(find);
        SetWindowTextW(find,L"");
        KillTimer(bar,searchTimer);
        fillResults();
        return;
    }
    if(id==gridModeId){
        cfg.launcherList=!cfg.launcherList;
        settingsChanged();
        beginGridFade();
        gridOffset=0;filterGrid();return;
    }
    if(id!=gridOptionsId)return;
    SurfaceMenu menu(palette().card);
    if(!menu)return;
    // One menu holds the order and what to show. The second does not apply inside a folder.
    constexpr UINT orderId=1,filterId=11;
    menu.heading(L"並び順");
    for(size_t i=0;i<orders.size();++i)
        menu.option(orderId+static_cast<UINT>(i),orders[i],i==static_cast<size_t>(gridOrder));
    if(gridFolders.empty()){
        menu.rule();
        menu.heading(L"表示する項目");
        for(size_t i=0;i<filters.size();++i)
            menu.option(filterId+static_cast<UINT>(i),filters[i],i==static_cast<size_t>(gridFilter));
    }
    RECT anchor{};GetWindowRect(GetDlgItem(tool,id),&anchor);
    gridMenuOpen=true;
    const auto command=static_cast<UINT>(TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTALIGN,
        anchor.right,anchor.bottom+lp(6),0,tool,nullptr));
    gridMenuOpen=false;
    if(!command||!tool||toolType!=Tool::apps)return;
    if(command>=filterId)gridFilter=static_cast<launcher::Filter>(command-filterId);
    else gridOrder=static_cast<launcher::Order>(command-orderId);
    const bool swap=leaveScreenContent();
    beginGridFade();
    gridOffset=0;
    filterGrid();
    if(swap)enterScreenContent(1,1,std::nullopt,ui::motion::change);
    InvalidateRect(GetDlgItem(tool,gridOptionsId),nullptr,FALSE);
}

void App::paintGridTile(const DRAWITEMSTRUCT& item) {
    // A button draws itself at once when it is renamed, also where the list has scrolled it out of sight.
    if(!RectVisible(item.hDC,&item.rcItem))return;
    const double level=launcherLevel(item.hwndItem,(item.itemState&ODS_SELECTED)?launcher::pressLevel:
        GetPropW(item.hwndItem,buttonHover)?launcher::hoverLevel:launcher::restLevel);
    auto frame=item;
    if(gridScrollMotion.active)if(const auto source=CreateCompatibleDC(item.hDC)){
        auto& picture=gridPictures[item.hwndItem];
        const bool fresh=!picture.bitmap;
        if(fresh)picture.bitmap=CreateCompatibleBitmap(item.hDC,width(item.rcItem),height(item.rcItem));
        const auto old=picture.bitmap?SelectObject(source,picture.bitmap):nullptr;
        if(old){
            if(fresh||picture.state!=item.itemState||picture.level!=level){
                frame.hDC=source;
                drawGridItem(frame,level);
                picture.state=item.itemState;picture.level=level;
            }
            BitBlt(item.hDC,0,0,width(item.rcItem),height(item.rcItem),source,0,0,SRCCOPY);
            SelectObject(source,old);
        }
        DeleteDC(source);
        if(old)return;
        gridPictures.erase(item.hwndItem);
    }
    bufferedPaint(item.hDC,item.rcItem,[&](HDC output){
        frame.hDC=output;
        drawGridItem(frame,level);
    });
}

void App::drawGridItem(const DRAWITEMSTRUCT& item,double level) {
    const auto colors=palette();
    const auto bounds=item.rcItem;
    const auto dc=item.hDC;
    const int id=static_cast<int>(item.CtlID);
    const auto slot=static_cast<size_t>(id-gridItemId);
    if(launcherScreen()){drawScreenItem(item,level);return;}
    ui::fill(dc,bounds,launcherBackground());
    if(slot>=visibleGrid.size())return;
    const auto& entry=visibleGrid[slot];
    const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    if(level>0||focus){
        RECT fill=bounds;InflateRect(&fill,-lp(3),-lp(2));
        ui::card(dc,fill,lp(12),level>0?launcherFace(launcherBackground(),level):CLR_INVALID,
            focus?colors.focus:CLR_INVALID);
    }
    const auto at=gridLayout.sectionOf(gridFirst+slot);
    const bool recent=at<gridSections.size()&&gridSections[at].kind==launcher::sectionRecent;
    const bool line=cfg.launcherList||recent;
    const int size=lp(recent?std::min(cfg.launcherIcon,30):cfg.launcherIcon);
    const int iconX=line?lp(13):(width(bounds)-size)/2;
    const int iconY=line?(height(bounds)-size)/2:lp(11);
    const auto iconArea=symbolAt(iconX,iconY,size);
    drawLauncherIcon(dc,entry,iconArea);
    if(line){
        RECT title{iconArea.right+lp(10),bounds.top,bounds.right-lp(10),bounds.bottom};
        const auto used=recent?std::find_if(launcherUses.begin(),launcherUses.end(),
            [&](const LauncherUse& use){return sameTarget(entry,use.target);}):launcherUses.end();
        wchar_t date[64]{};
        if(used!=launcherUses.end()&&used->last<=static_cast<std::uint64_t>(INT64_MAX)){
            const auto stamp=static_cast<std::time_t>(used->last);
            std::tm local{};
            if(localtime_s(&local,&stamp)==0){
                const SYSTEMTIME day{static_cast<WORD>(local.tm_year+1900),static_cast<WORD>(local.tm_mon+1),0,
                    static_cast<WORD>(local.tm_mday)};
                GetDateFormatEx(LOCALE_NAME_USER_DEFAULT,DATE_SHORTDATE,&day,nullptr,date,static_cast<int>(std::size(date)),nullptr);
            }
        }
        if(date[0])title.bottom=bounds.top+height(bounds)/2+lp(3);
        surfaceText(dc,entry.name,title,launcherFont(font),colors.text);
        if(date[0])surfaceText(dc,date,{title.left,title.bottom-lp(2),title.right,bounds.bottom-lp(4)},launcherFont(smallFont),launcherQuiet());
    }else{
        const int labelTop=iconArea.bottom+lp(6);
        ui::label(dc,entry.name,{lp(6),labelTop,bounds.right-lp(6),std::min(bounds.bottom-lp(2),static_cast<LONG>(labelTop+lp(36)))},
            launcherFont(smallFont),colors.text,DT_CENTER|DT_WORDBREAK|DT_END_ELLIPSIS|DT_EDITCONTROL|DT_NOPREFIX);
    }
}

void App::drawLauncherIcon(HDC dc, const AppItem& entry, RECT iconArea) {
    const auto colors=palette();
    const int size=width(iconArea),iconX=iconArea.left,iconY=iconArea.top;
    const auto paintIcon=[&](const std::wstring& target,RECT area){
        std::shared_ptr<const DockImages::Image> image;
        // The icons of the pages come first where the launcher covers the screen, in the search window too: the
        // store of the app has given them up.
        const auto* shelved=cfg.launcherStyle==launcher::styleScreen?launcherShelf.find(target):nullptr;
        if(!shelved)image=heldIcons.find(target,[&]()->std::shared_ptr<const DockImages::Image>{
            std::lock_guard lock(index.mutex);
            if(const auto found=index.images.find(target);found!=index.images.end())return found->second;
            if(searchVisible()&&index.pending.size()<96&&
                std::find(index.pending.begin(),index.pending.end(),target)==index.pending.end()){
                index.pending.push_back(target);
                index.work.notify_one();
            }
            return nullptr;
        });
        // An icon that was asked for and could not be loaded is there without pixels, and is not asked for again.
        const auto* picture=shelved?shelved:image.get();
        if(!picture||!DockImages::draw(dc,area,*picture)){
            InflateRect(&area,-width(area)/7,-height(area)/7);
            ui::icon(dc,entry.kind==AppKind::file?Glyph::folder:Glyph::apps,area,colors.quiet);
        }
    };
    if(entry.kind==AppKind::folder){
        // In the window four small icons; on the whole screen up to nine on a rounded tile of the size of an icon.
        const bool wide=launcherScreen();
        const int across=wide?3:2;
        ui::card(dc,iconArea,wide?size*2/9:lp(10),launcherFolderFace());
        const auto children=gridFolderIcons.find(entry.target);
        if(children==gridFolderIcons.end()||children->second.empty()){
            auto glyph=iconArea;InflateRect(&glyph,-size/5,-size/5);
            ui::icon(dc,Glyph::folder,glyph,colors.accent);
        }else{
            const int inset=wide?size/9:lp(4), gap=wide?size/18:lp(2), cell=std::max(1,(size-2*inset-(across-1)*gap)/across);
            for(size_t i=0;i<children->second.size()&&i<static_cast<size_t>(across*across);++i){
                const int x=iconX+inset+static_cast<int>(i%across)*(cell+gap);
                const int y=iconY+inset+static_cast<int>(i/across)*(cell+gap);
                paintIcon(children->second[i],symbolAt(x,y,cell));
            }
        }
    }else paintIcon(entry.target,iconArea);
}

// The colour of the search field and of everything in it. It is one tone of what lies behind the field, so that
// the text box in it, which can only have a plain colour, has no edges of its own.
COLORREF App::launcherFieldColor() const {
    const auto colors=palette();
    if(highContrast())return colors.card;
    const auto plain=ui::mix(colors.base,colors.text,launcher::fieldTint);
    if(!launcherScreen()||!backdropPicture.pixels)return plain;
    const auto field=launcherChrome().field;
    constexpr int across=7,down=3;
    int r=0,g=0,b=0;
    for(int row=0;row<down;++row)for(int column=0;column<across;++column){
        const int x=field.left+width(field)*(2*column+1)/(2*across),y=field.top+height(field)*(2*row+1)/(2*down);
        if(x<0||y<0||x>=backdropPicture.size.cx||y>=backdropPicture.size.cy)return plain;
        const auto pixel=backdropPicture.pixels[static_cast<size_t>(y)*backdropPicture.size.cx+x];
        r+=pixel>>16&255;g+=pixel>>8&255;b+=pixel&255;
    }
    constexpr int count=across*down;
    const COLORREF under=RGB(r/count,g/count,b/count);
    return launcher::backdropReadable(backdropTone,lightTheme()?ui::mix(under,RGB(255,255,255),launcher::fieldTintLight):
        ui::mix(under,colors.text,launcher::fieldTint));
}

// The field is a part of the surface behind it, a little brighter, and has no frame. origin: where the drawing
// starts in the window, for the buttons that stand in the field and draw the piece of it that they cover.
void App::drawLauncherField(HDC dc,POINT origin) {
    const auto colors=palette();
    auto field=launcherChrome().field;
    OffsetRect(&field,-origin.x,-origin.y);
    const bool focused=GetFocus()==find;
    const double glow=find?launcherLevel(find,focused?launcher::hoverLevel:launcher::restLevel):0;
    const auto face=launcherFieldColor();
    // High contrast always has a frame. Elsewhere the caret shows where the text goes, and the edge only helps.
    ui::card(dc,field,height(field)/2,face,highContrast()?focused?colors.focus:colors.line:
        ui::mix(face,colors.text,.05+.09*glow));
}

void App::drawLauncher(HDC dc,RECT area) {
    if(launcherScreen()){drawLauncherScreen(dc,area);return;}
    const auto colors=palette();
    ui::fill(dc,area,launcherBackground());
    const auto chrome=launcherChrome();
    const int left=lp(launcher::inset),right=area.right-left;
    drawLauncherField(dc,{});
    ui::icon(dc,Glyph::search,chrome.icon,ui::readable(colors.quiet,colors.text,launcherFieldColor()));
    if(const auto caption=launcherCaption();toolType==Tool::apps&&!caption.empty())
        surfaceText(dc,caption,{left+lp(4),chrome.captionTop,right,chrome.captionBottom},launcherFont(bold),colors.text);
    if(searchVisible()){
        const RECT line{left+lp(13),chrome.listBottom-lp(22),right,chrome.listBottom+lp(3)};
        if(results.empty()){
            const auto message=!indexReady||searchWaiting()?L"検索しています…":latestSearch.empty()?L"表示できるアプリがありません":
                L"一致する項目がありません";
            surfaceText(dc,message,{left+lp(13),chrome.listTop,right,chrome.listTop+lp(launcher::searchRowHeight)},launcherFont(font),colors.text);
        }
        if(const auto* told=searchStatus())surfaceText(dc,told,line,launcherFont(smallFont),launcherQuiet());
    }
    ui::card(dc,area,lp(ui::panelRadius),CLR_INVALID,launcherEdge());
}
}
