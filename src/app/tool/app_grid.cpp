#include "app/app.h"
#include "app/tool/app_grid_shared.h"
#include "app/tool/launcher_tiles.h"
#include "app/tool/launcher_trace.h"

// The list of the launcher: how it is built, placed and scrolled, and the icons that it asks for. The rest is
// beside it, in app_grid_sections.cpp, _draw.cpp and _fades.cpp; what a choice does is in launcher_actions.cpp.
namespace dx {
namespace {
constexpr int listHeight=50, gridHeight=96;
constexpr wchar_t backTip[]=L"上のフォルダーへ", clearTip[]=L"検索を消去", optionsTip[]=L"並べ替えと絞り込み";
constexpr wchar_t listTip[]=L"リスト表示に切り替え", gridTip[]=L"グリッド表示に切り替え";

bool sameChildBounds(HWND parent,HWND control,RECT wanted,bool show) {
    const bool shown=(GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;
    if(!show)return !shown;
    if(!shown)return false;
    RECT placed{};
    if(!GetWindowRect(control,&placed))return false;
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&placed),2);
    return EqualRect(&placed,&wanted)!=FALSE;
}
}

// The launcher's scroll bar keeps the standard control for its range and accessibility, and draws
// and drags the thumb like the settings panes do.
LRESULT CALLBACK App::gridScrollSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    RECT area{};GetClientRect(hwnd,&area);
    const int inset=app.lp(4),track=std::max(0L,area.bottom-inset*2),minimum=app.lp(32);
    const auto thumb=app.launcherUi.gridLayout.thumb(track,minimum,app.launcherUi.gridOffset);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        const auto& c=app.palette();
        const auto background=app.launcherBackground();
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            ui::fill(output,area,background);
            if(app.launcherUi.gridBarLevel<=0)return;
            const int thickness=app.lp(app.launcherUi.gridScrollHover||app.launcherUi.gridThumbGrab>=0?8:6);
            const int left=(area.right-thickness)/2,top=inset+thumb.top;
            const auto face=app.launcherUi.gridThumbGrab>=0?c.accent:ui::mix(background,c.quiet,app.launcherUi.gridScrollHover?.82:.55);
            ui::card(output,{left,top,left+thickness,top+thumb.length},thickness/2,
                ui::mix(background,face,ui::ease(app.launcherUi.gridBarLevel)));
        });
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
        const int y=GET_Y_LPARAM(l)-inset;
        app.launcherUi.gridThumbGrab=y>=thumb.top&&y<thumb.top+thumb.length?y-thumb.top:thumb.length/2;
        SetCapture(hwnd);
        app.showGridBar();
        app.scrollGrid(app.launcherUi.gridLayout.offsetAt(y-app.launcherUi.gridThumbGrab,track,minimum),false);
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    }
    case WM_MOUSEMOVE:{
        if(app.launcherUi.gridThumbGrab>=0)
            app.scrollGrid(app.launcherUi.gridLayout.offsetAt(GET_Y_LPARAM(l)-inset-app.launcherUi.gridThumbGrab,track,minimum),false);
        else if(!app.launcherUi.gridScrollHover){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};TrackMouseEvent(&tracking);
            app.launcherUi.gridScrollHover=true;app.showGridBar();InvalidateRect(hwnd,nullptr,FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:app.launcherUi.gridScrollHover=false;app.showGridBar();InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_LBUTTONUP:case WM_CANCELMODE:
        if(GetCapture()==hwnd)ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:app.launcherUi.gridThumbGrab=-1;app.showGridBar();InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_NCDESTROY:RemoveWindowSubclass(hwnd,gridScrollSkin,key);break;
    }
    return DefSubclassProc(hwnd,msg,w,l);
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
    if(toolType==Tool::apps)add(backTip,gridBackId,!launcherUi.gridFolders.empty());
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

    launcherUi.gridTooltip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,tool,nullptr,instance(),nullptr);
    if(launcherUi.gridTooltip){
        toolChildren.push_back(launcherUi.gridTooltip);
        SendMessageW(launcherUi.gridTooltip,TTM_SETMAXTIPWIDTH,0,lp(310));
        // The actions show an icon only, so each says what it does.
        const std::array<std::pair<int,const wchar_t*>,4> tips{{{gridBackId,backTip},{gridClearId,clearTip},
            {gridOptionsId,optionsTip},{gridModeId,cfg.launcherList?gridTip:listTip}}};
        for(const auto& [id,text]:tips){
            if(!GetDlgItem(tool,id))continue;
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            tip.hwnd=tool;tip.uId=reinterpret_cast<UINT_PTR>(GetDlgItem(tool,id));
            tip.lpszText=const_cast<wchar_t*>(text);
            SendMessageW(launcherUi.gridTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
}

void App::buildLauncher() {
    buildSearchField();
    launcherUi.gridViewport=CreateWindowExW(WS_EX_CONTROLPARENT,launcherViewportClass,L"アプリ一覧",
        WS_CHILD|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
    if(launcherUi.gridViewport)toolChildren.push_back(launcherUi.gridViewport);
    if(launcherScreen()){
        indexApps();
        fillResults();
        return;
    }
    // Headings come before the tiles in the viewport and stay until the launcher closes.
    for(const int kind:{launcher::sectionPinned,launcher::sectionRecent,launcher::sectionFrequent,launcher::sectionAll}){
        if(!launcherUi.gridViewport)break;
        const auto control=CreateWindowExW(0,L"BUTTON",sectionNames[kind],WS_CHILD|BS_OWNERDRAW|BS_NOTIFY|WS_TABSTOP,
            0,0,1,1,launcherUi.gridViewport,reinterpret_cast<HMENU>(static_cast<INT_PTR>(gridSectionId+kind)),instance(),nullptr);
        if(control)SetWindowSubclass(control,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
        launcherUi.gridHeadings[kind]=control;
    }
    launcherUi.gridScroll=child(tool,L"SCROLLBAR",L"アプリ一覧のスクロール",gridScrollId,0,0,1,1,SBS_VERT,false);
    launcherUi.gridThumbGrab=-1;launcherUi.gridScrollHover=false;
    if(launcherUi.gridScroll){
        toolChildren.push_back(launcherUi.gridScroll);
        SetWindowSubclass(launcherUi.gridScroll,gridScrollSkin,1,reinterpret_cast<DWORD_PTR>(this));
    }
    if(!toolList)buildSearchList();
    indexApps();
    fillResults();
    // "Always show scroll bars" in the accessibility settings of Windows.
    DWORD dynamic=1,size=sizeof(dynamic);
    RegGetValueW(HKEY_CURRENT_USER,L"Control Panel\\Accessibility",L"DynamicScrollbars",RRF_RT_REG_DWORD,
        nullptr,&dynamic,&size);
    launcherUi.gridBarStays=!dynamic||highContrast();
    // It shows when the launcher opens, so that a longer list can be seen to be longer.
    launcherUi.gridBarLevel=launcherUi.gridBarTarget=1;
    showGridBar();
}

std::wstring App::launcherCaption() const {
    std::wstring caption=!launcherUi.gridFolders.empty()?launcherUi.gridFolders.back().item.name:
        launcherUi.gridFilter!=launcher::Filter::all?filters[static_cast<size_t>(launcherUi.gridFilter)]:L"";
    if(launcherUi.gridOrder!=launcher::Order::name){
        if(!caption.empty())caption+=L"  ·  ";
        caption+=orders[static_cast<size_t>(launcherUi.gridOrder)];
    }
    return caption;
}

launcher::Chrome App::launcherChrome() const {
    if(launcherScreen())
        return launcher::measureScreen(launcherContent(),static_cast<int>(launcherScale()),!screenCaption().empty(),1).chrome;
    RECT area{};GetClientRect(tool,&area);
    return launcher::measureChrome(width(area),height(area),static_cast<int>(launcherScale()),
        !launcherUi.gridFolders.empty(),toolType==Tool::apps&&!launcherCaption().empty(),searchVisible(),toolType==Tool::search);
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
    if(!launcherScreen())placeIn(gridBackId,chrome.back,!launcherUi.gridFolders.empty());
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
    const auto scope=!launcherUi.gridFolders.empty()?launcherUi.gridFolders.back().item.name:
        launcherUi.gridFilter!=launcher::Filter::all?std::wstring(filters[static_cast<size_t>(launcherUi.gridFilter)]):std::wstring{};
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
        if(launcherUi.gridTooltip){
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND;tip.hwnd=tool;tip.uId=reinterpret_cast<UINT_PTR>(button);
            tip.lpszText=const_cast<wchar_t*>(mode);
            SendMessageW(launcherUi.gridTooltip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
}

void App::positionGrid() {
    if(!launcherUi.gridViewport||!find)return;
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
    launcherUi.gridLayout=launcher::measure(viewportWidth,viewportHeight,lp(launcher::tileWidths[cfg.launcherDensity]),rowHeight,
        launcherUi.gridMatches.size(),cfg.launcherList);
    for(const auto& section:launcherUi.gridSections)
        launcherUi.gridLayout.sections.push_back({section.first,section.count,gridHeadingHeight(section),
            section.kind==launcher::sectionRecent&&!cfg.launcherList?gridRecentColumns():0,
            section.kind==launcher::sectionRecent&&!cfg.launcherList?lp(55):0});
    place(launcherUi.gridViewport,left,viewportTop,viewportWidth,viewportHeight);
    place(launcherUi.gridScroll,right-gutter,viewportTop,gutter,viewportHeight,launcherUi.gridLayout.maximum()>0);
    // A new tile starts with its name, in its place: showGridOffset() then has nothing left to change on it.
    const auto first=launcherUi.gridLayout.first(launcherUi.gridOffset),last=launcherUi.gridLayout.last(launcherUi.gridOffset);
    while(launcherUi.gridButtons.size()<launcherUi.gridLayout.poolSize()){
        const auto slot=launcherUi.gridButtons.size(), item=first+slot;
        const bool used=item<last;
        const auto bounds=used?launcherUi.gridLayout.bounds(item,launcherUi.gridOffset):RECT{0,0,1,1};
        const auto tile=CreateWindowExW(0,L"BUTTON",used?launcherUi.gridMatches[item].name.c_str():L"",
            WS_CHILD|BS_OWNERDRAW|WS_TABSTOP|(used?WS_VISIBLE:0),bounds.left,bounds.top,width(bounds),height(bounds),
            launcherUi.gridViewport,reinterpret_cast<HMENU>(static_cast<INT_PTR>(gridItemId+static_cast<int>(slot))),instance(),nullptr);
        if(!tile)break;
        SendMessageW(tile,WM_SETFONT,reinterpret_cast<WPARAM>(launcherFont(font)),FALSE);
        SetWindowSubclass(tile,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
        launcherUi.gridButtons.push_back(tile);
        if(launcherUi.gridTooltip){
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            tip.hwnd=launcherUi.gridViewport;tip.uId=reinterpret_cast<UINT_PTR>(tile);
            tip.lpszText=LPSTR_TEXTCALLBACKW;
            SendMessageW(launcherUi.gridTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
    scrollGrid(launcherUi.gridOffset,false);
    launcherUi.gridPictures.clear();
    // showGridOffset() repaints only the tiles whose item changed. Here their size may have changed as well.
    RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
    InvalidateRect(tool,nullptr,FALSE);
}

void App::filterGrid() {
    if(!launcherUi.gridViewport||!find||appSearch)return; // The search shows its results in its own list.
    collectGridMatches({});
    launcherUi.gridBindingsDirty=true;
    positionGrid();
}

// Turns the ring of tiles so that each one stays with its item when the first visible item changes: the tiles
// of the rows that left take the rows that arrive. Control IDs and the Tab order follow the new places.
void App::turnGridTiles(size_t from) {
    const auto count=launcherUi.gridButtons.size();
    const bool down=launcherUi.gridFirst>from;
    const auto turned=down?launcherUi.gridFirst-from:from-launcherUi.gridFirst;
    if(!turned||turned>=count)return;
    const auto place=[&](HWND tile,HWND after){
        SetWindowPos(tile,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
    };
    if(down){
        std::rotate(launcherUi.gridButtons.begin(),launcherUi.gridButtons.begin()+turned,launcherUi.gridButtons.end());
        for(auto slot=count-turned;slot<count;++slot)place(launcherUi.gridButtons[slot],HWND_BOTTOM);
    }else{
        std::rotate(launcherUi.gridButtons.begin(),launcherUi.gridButtons.end()-turned,launcherUi.gridButtons.end());
        for(auto slot=turned;slot-->0;)place(launcherUi.gridButtons[slot],HWND_TOP);
    }
    for(size_t slot=0;slot<count;++slot)SetWindowLongPtrW(launcherUi.gridButtons[slot],GWLP_ID,gridItemId+static_cast<int>(slot));
}

void App::showGridOffset(int offset) {
    if(launcherScreen()){showGridPage(offset);return;}
    const auto priorFirst=launcherUi.gridFirst;
    const auto priorOffset=launcherUi.gridOffset;
    launcherUi.gridOffset=launcherUi.gridLayout.offset(offset);
    launcherUi.gridFirst=launcherUi.gridLayout.first(launcherUi.gridOffset);
    const auto last=launcherUi.gridLayout.last(launcherUi.gridOffset);
    const auto visible=std::min(last-launcherUi.gridFirst,launcherUi.gridButtons.size());
    // Windows moves the tiles that stay on screen together with their picture. Moving each of them on its own
    // painted nearly all of them again.
    const int moved=launcherUi.gridBindingsDirty?0:priorOffset-launcherUi.gridOffset;
    // Where this fails, the tiles are placed one by one below.
    if(moved&&std::abs(moved)<launcherUi.gridLayout.height)
        ScrollWindowEx(launcherUi.gridViewport,0,moved,nullptr,nullptr,nullptr,nullptr,SW_SCROLLCHILDREN|SW_INVALIDATE);
    if(launcherUi.gridBindingsDirty||priorFirst!=launcherUi.gridFirst||launcherUi.visibleGrid.size()!=visible){
        const auto shown=launcherUi.visibleGrid.size();
        if(!launcherUi.gridBindingsDirty)turnGridTiles(priorFirst);
        const auto kept=[&](size_t slot){
            const auto item=launcherUi.gridFirst+slot;
            return !launcherUi.gridBindingsDirty&&slot<visible&&item>=priorFirst&&item<priorFirst+shown;
        };
        const auto slotOf=[&](HWND control){
            return static_cast<size_t>(std::find(launcherUi.gridButtons.begin(),launcherUi.gridButtons.end(),control)-launcherUi.gridButtons.begin());
        };
        if(const auto capture=GetCapture();capture&&GetParent(capture)==launcherUi.gridViewport&&slotOf(capture)<launcherUi.gridButtons.size()&&
            !kept(slotOf(capture)))
            SendMessageW(capture,WM_CANCELMODE,0,0);
        const auto focus=slotOf(GetFocus());
        const bool leaveRow=focus<launcherUi.gridButtons.size()&&!kept(focus); // Asked before visibleGrid changes.
        if(launcherUi.gridTooltip)SendMessageW(launcherUi.gridTooltip,TTM_POP,0,0);
        launcherUi.visibleGrid.assign(launcherUi.gridMatches.begin()+launcherUi.gridFirst,launcherUi.gridMatches.begin()+launcherUi.gridFirst+visible);
        for(size_t slot=0;slot<visible;++slot){
            if(kept(slot))continue;
            const auto tile=launcherUi.gridButtons[slot];
            launcherUi.gridPictures.erase(tile);
            launcherUi.fades.erase(tile);
            if(windowText(tile)!=launcherUi.visibleGrid[slot].name)SetWindowTextW(tile,launcherUi.visibleGrid[slot].name.c_str());
            InvalidateRect(tile,nullptr,FALSE);
        }
        if(leaveRow)SetFocus(find);
        launcherUi.gridBindingsDirty=false;
        queueGridImages();
    }
    if(!launcher::positionTiles(launcherUi.gridButtons,visible,launcherUi.gridViewport,
        [&](size_t slot){return launcherUi.gridLayout.bounds(launcherUi.gridFirst+slot,launcherUi.gridOffset);}))
        log(L"Launcher tile placement failed");
    placeGridHeadings();
    // Where the picture was not moved as a whole, the letters still stand at their old places.
    if(!launcherUi.gridSections.empty()&&priorOffset!=launcherUi.gridOffset&&(!moved||std::abs(moved)>=launcherUi.gridLayout.height))
        InvalidateRect(launcherUi.gridViewport,nullptr,FALSE);
    if(launcherUi.gridScroll){
        SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,std::max(0,launcherUi.gridLayout.totalHeight()-1),
            static_cast<UINT>(launcherUi.gridLayout.height),launcherUi.gridOffset};
        // The control would draw its own face at once, so it is only told to repaint.
        SetScrollInfo(launcherUi.gridScroll,SB_CTL,&info,FALSE);
        InvalidateRect(launcherUi.gridScroll,nullptr,FALSE);
    }
    // The rows that arrive are painted in the same frame, not after the messages that wait.
    if(priorOffset!=launcherUi.gridOffset)showGridBar();
    if(moved){
        RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        if(launcherUi.gridScroll)UpdateWindow(launcherUi.gridScroll);
    }
}

void App::queueGridImages() {
    // On the whole screen the icons are kept at the size of the tiles (launcherUi.shelf). One that is there large
    // enough is not asked for; one that is still in the store of the app moves over.
    const bool shelf=launcherScreen();
    const int tileSide=shelf?shelfTileSide():0,smallSide=shelf?shelfSmallSide():0;
    std::vector<std::wstring> move,touchVisible;
    launcherUi.gridImagesAsked.clear();
    std::unique_lock lock(index.mutex);
    index.pending.clear();
    const auto queue=[&](const std::wstring& target,int side,bool visible){
        if(shelf&&launcherUi.shelf.side(target)>=side){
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
            if(shelf)launcherUi.gridImagesAsked.insert(target);
        }
    };
    const auto add=[&](const AppItem& item,bool visible){
        if(item.kind==AppKind::settings||item.kind==AppKind::plugin)return; // They are drawn as symbols.
        if(item.kind!=AppKind::folder)queue(item.target,tileSide,visible);
        else if(const auto group=launcherUi.gridFolderIcons.find(item.target);group!=launcherUi.gridFolderIcons.end())
            for(const auto& target:group->second)queue(target,smallSide,visible);
    };
    for(const auto& item:launcherUi.visibleGrid)add(item,true);
    // The row before and after, or the pages beside the one on screen, whose pictures slide in.
    const auto reach=launcherScreen()?launcherUi.gridPages.perPage():static_cast<size_t>(launcherUi.gridLayout.columns);
    const auto first=launcherUi.gridFirst>reach?launcherUi.gridFirst-reach:0;
    const auto visibleEnd=std::min(launcherUi.gridMatches.size(),launcherUi.gridFirst+launcherUi.visibleGrid.size());
    const auto last=std::min(launcherUi.gridMatches.size(),visibleEnd+reach);
    for(auto at=first;at<launcherUi.gridFirst;++at)add(launcherUi.gridMatches[at],false);
    for(auto at=visibleEnd;at<last;++at)add(launcherUi.gridMatches[at],false);
    dockImages.prioritize(index.pending,dockItems); // Replacing the grid queue must not lose Dock requests.
    index.work.notify_all();
    lock.unlock();
    if(!move.empty()){
        // Keep already-shelved icons of the visible page fresh before shelving new ones.
        for(const auto& target:touchVisible)launcherUi.shelf.find(target);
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
        if(dataProfile()==DataProfile::development&&!appSearch&&launcherUi.gridFolders.empty()&&launcherUi.gridOffset==0&&!launcherUi.visibleGrid.empty()){
            const auto wants=shelfWants(launcherUi.gridFirst,launcherUi.gridFirst+launcherUi.visibleGrid.size());
            size_t missing{};
            for(const auto& want:wants)if(launcherUi.shelf.side(want.target)<want.side)++missing;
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
        const auto group=launcherUi.gridFolderIcons.find(item.target);
        return group!=launcherUi.gridFolderIcons.end()&&std::any_of(group->second.begin(),group->second.end(),has);
    };
    for(size_t at=0;at<launcherUi.visibleGrid.size();++at){
        if(!shows(launcherUi.visibleGrid[at]))continue;
        launcherUi.gridPictures.erase(launcherUi.gridButtons[at]);
        InvalidateRect(launcherUi.gridButtons[at],nullptr,FALSE);
    }
}

void App::scrollGrid(int offset,bool animate) {
    if(appSearch)return; // The hidden list keeps its place, and gridMatches holds what the search found.
    if(launcherScreen()){turnGridPage(offset,animate);return;}
    launcherUi.gridScrollTarget=launcherUi.gridLayout.offset(offset);
    if(animate&&cfg.launcherSmooth&&(launcherUi.gridScrollMotion.active||launcherUi.gridScrollTarget!=launcherUi.gridOffset)&&gridMotionEnabled()){
        if(!launcherUi.gridScrollMotion.active)launcherUi.gridScrollFrame=std::chrono::steady_clock::now();
        launcherUi.gridScrollMotion.start(launcherUi.gridOffset);
        scheduleFrame();
        if(frameArmed)return;
    }
    stopGridScroll();
    showGridOffset(launcherUi.gridScrollTarget);
}

void App::animateGridScroll() {
    if(!launcherUi.gridScrollMotion.active||!launcherUi.gridViewport)return;
    const auto now=std::chrono::steady_clock::now();
    const std::chrono::duration<double,std::milli> elapsed=now-std::exchange(launcherUi.gridScrollFrame,now);
    const auto position=launcherUi.gridScrollMotion.advance(launcherUi.gridScrollTarget,elapsed.count()*motionSpeed*cfg.launcherSpeed/100.);
    if(position!=launcherUi.gridOffset)showGridOffset(position);
    if(!launcherUi.gridScrollMotion.active)launcherUi.gridPictures.clear();
}

void App::showGridLocation(int offset,std::wstring query) {
    launcherUi.gridOffset=offset;
    if(windowText(find)!=query){
        SetWindowTextW(find,query.c_str());
        SendMessageW(find,EM_SETSEL,query.size(),query.size()); // Typing goes on after the text, not before it.
    }
    KillTimer(bar,searchTimer);
    fillResults();
    SetFocus(find);
}
}
