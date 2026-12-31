#include "app/app.h"
#include "app/accessibility.h"
#include "app/tool/launcher_initials.h"
#include "app/tool/launcher_tiles.h"

// The launcher that covers the screen (Config::launcherStyle 0). It shares the window, the search and the
// items with the launcher in a window (app_grid.cpp); here are its layout, its drawing and its movement.
namespace dx {
namespace {
constexpr double slideWithin=.0004; // Of a page: under a pixel on any screen.
constexpr UINT launcherRestStep=30; // Between the parts of what is then done, launcherRestPart icons each.
constexpr size_t launcherRestPart=24;
constexpr UINT launcherRestDelay=6000; // Milliseconds after closing until the icons of the pages are packed.
constexpr int launcherRestMost=10; // Tries, this far apart, while icons are still on their way.
constexpr UINT launcherAheadStep=150; // Milliseconds between two looks while icons are loaded ahead,
constexpr size_t launcherAheadMost=2; // and how many loaders read them: one stays free for the Dock (iconLoaders).
constexpr size_t shelfRoom=160;       // Icons at the size of a tile that the shelf has room for.
// Between two rounds of painting tiles ahead, in milliseconds. A page is ready about a third of a second
// after the launcher has opened; a longer pause left the first turn waiting for its tiles.
constexpr int screenWarmPause=16;

bool sameTone(const launcher::BackdropTone& a,const launcher::BackdropTone& b) { return a.base==b.base&&a.text==b.text; }

bool sameChildBounds(HWND parent,HWND control,RECT wanted,bool show) {
    const bool shown=(GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;
    if(!show)return !shown;
    if(!shown)return false;
    RECT placed{};
    if(!GetWindowRect(control,&placed))return false;
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&placed),2);
    return EqualRect(&placed,&wanted)!=FALSE;
}

// Tracks full-screen tile tooltip registrations so first-open skips 35 synchronous TTM_ADDTOOLW calls
// while hover and idle warm ticks register each HWND at most once and unregister cleanly on destroy.
struct ScreenTileTooltips {
    HWND tooltip{};
    HWND viewport{};
    std::unordered_set<HWND> registered;
    size_t nextSlot{};
    bool settled{};

    void sync(HWND nextTooltip,HWND nextViewport) {
        if(tooltip==nextTooltip&&viewport==nextViewport)return;
        reset(nextTooltip,nextViewport);
    }
    void reset(HWND nextTooltip=nullptr,HWND nextViewport=nullptr) {
        registered.clear();
        tooltip=nextTooltip;
        viewport=nextViewport;
        nextSlot=0;
        settled=false;
    }
    void noteGrown() { settled=false; }
    bool has(HWND tile) const { return registered.contains(tile); }
    bool pending(size_t buttonCount) const {
        return tooltip&&viewport&&!settled&&nextSlot<buttonCount;
    }
    bool registerTile(HWND targetTooltip,HWND targetViewport,HWND tile) {
        if(!targetTooltip||!targetViewport||!tile)return false;
        sync(targetTooltip,targetViewport);
        if(registered.contains(tile))return true;
        if(!IsWindow(targetTooltip)||!IsWindow(tile)||GetParent(tile)!=targetViewport)return false;
        TTTOOLINFOW tip{sizeof(tip)};
        tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
        tip.hwnd=targetViewport;
        tip.uId=reinterpret_cast<UINT_PTR>(tile);
        tip.lpszText=LPSTR_TEXTCALLBACKW;
        if(!SendMessageW(targetTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip)))return false;
        registered.insert(tile);
        return true;
    }
    void clearAndUnregister(HWND targetTooltip,HWND targetViewport) {
        if(targetTooltip&&targetViewport&&targetTooltip==tooltip&&targetViewport==viewport&&
            IsWindow(targetTooltip)&&IsWindow(targetViewport)){
            for(const auto tile:registered){
                if(!IsWindow(tile)||GetParent(tile)!=targetViewport)continue;
                TTTOOLINFOW tip{sizeof(tip)};
                tip.uFlags=TTF_IDISHWND;
                tip.hwnd=targetViewport;
                tip.uId=reinterpret_cast<UINT_PTR>(tile);
                SendMessageW(targetTooltip,TTM_DELTOOLW,0,reinterpret_cast<LPARAM>(&tip));
            }
        }
        reset();
    }
} screenTileTooltips;

struct ScreenBindState {
    bool fromPosition{};
    size_t freshFrom{SIZE_MAX};
    int sheet{-1};
} screenBind;

struct ScreenBindScope {
    ScreenBindState previous;
    ScreenBindScope(bool fromPosition,size_t freshFrom,int sheet)
        : previous(std::exchange(screenBind,{fromPosition,freshFrom,sheet})) {}
    ~ScreenBindScope() { screenBind=previous; }
    ScreenBindScope(const ScreenBindScope&)=delete;
    ScreenBindScope& operator=(const ScreenBindScope&)=delete;
};

// Numeric-only milestone trace for a single full-screen launcher opening in the development profile.
// Never records app names, search queries, file paths, or user-specific strings.
struct LauncherTrace {
    std::uint64_t trial{};
    HWND window{};
    std::chrono::steady_clock::time_point started{};
    bool active{},cold{};
    bool layoutLogged{},readyLayoutLogged{},backdropLogged{},backdropTimedOut{};
    bool searchReadyLogged{},catalogReadyLogged{},firstPaintLogged{},stageLogged{};
    bool selectableLogged{},settledLogged{},iconsReadyLogged{};
    size_t lastMissingIcons{};

    long long elapsedMs() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
    }
    bool matches(HWND hwnd) const { return active&&hwnd&&window==hwnd; }
    std::wstring prefix(const wchar_t* event) const {
        return L"Launcher trace trial="+std::to_wstring(trial)+L" event="+event+L" ms="+std::to_wstring(elapsedMs());
    }
} launcherTrace;

void traceOpen(HWND hwnd) {
    if(dataProfile()!=DataProfile::development||!hwnd||launcherTrace.matches(hwnd))return;
    const auto next=launcherTrace.trial+1;
    launcherTrace={};
    launcherTrace.trial=next;
    launcherTrace.window=hwnd;
    launcherTrace.started=std::chrono::steady_clock::now();
    launcherTrace.active=true;
    launcherTrace.cold=next==1;
    log(L"Launcher trace trial="+std::to_wstring(launcherTrace.trial)+L" event=open cold="+
        std::to_wstring(launcherTrace.cold?1:0));
}

void traceLayout(HWND hwnd,size_t items,size_t visible,size_t buttons,int dots,int sheets,bool indexReady,
    bool toolVisible,bool veiled,long long layoutMs) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd))return;
    const bool first=!launcherTrace.layoutLogged;
    const bool becameReady=launcherTrace.layoutLogged&&!launcherTrace.readyLayoutLogged&&items>0;
    if(!first&&!becameReady)return;
    if(first)launcherTrace.layoutLogged=true;
    if(items>0)launcherTrace.readyLayoutLogged=true;
    log(launcherTrace.prefix(first?L"layout":L"layout_ready")+L" layout_ms="+std::to_wstring(layoutMs)+
        L" items="+std::to_wstring(items)+L" visible="+std::to_wstring(visible)+L" buttons="+std::to_wstring(buttons)+
        L" dots="+std::to_wstring(dots)+L" pages="+std::to_wstring(sheets)+
        L" index_ready="+std::to_wstring(indexReady?1:0));
    if(toolVisible&&indexReady&&!launcherTrace.catalogReadyLogged){
        launcherTrace.searchReadyLogged=launcherTrace.catalogReadyLogged=true;
        log(launcherTrace.prefix(L"search_ready")+L" index_ready=1");
    }
    if(toolVisible&&!veiled&&visible>0&&!launcherTrace.selectableLogged){
        launcherTrace.selectableLogged=true;
        log(launcherTrace.prefix(L"selectable")+L" visible="+std::to_wstring(visible)+L" veiled=0");
    }
}

void traceBackdropTimeout(HWND hwnd) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.backdropTimedOut)return;
    launcherTrace.backdropTimedOut=true;
    log(launcherTrace.prefix(L"backdrop_wait")+L" state=timeout");
}

void traceBackdropResult(HWND hwnd,const wchar_t* state,long long workerMs,bool read,bool late,int code) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.backdropLogged)return;
    launcherTrace.backdropLogged=true;
    log(launcherTrace.prefix(L"backdrop")+L" state="+state+L" worker_ms="+std::to_wstring(workerMs)+
        L" read="+std::to_wstring(read?1:0)+L" late="+std::to_wstring(late?1:0)+L" code="+std::to_wstring(code));
}

void traceFirstPaint(HWND hwnd,bool hasFind,bool indexReady,size_t visible,bool hasBackdrop,bool motionEnabled,bool veiled) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd))return;
    if(!launcherTrace.firstPaintLogged){
        launcherTrace.firstPaintLogged=true;
        log(launcherTrace.prefix(L"first_paint")+L" visible="+std::to_wstring(visible)+
            L" backdrop="+std::to_wstring(hasBackdrop?1:0));
    }
    if(hasFind&&(!launcherTrace.searchReadyLogged||(indexReady&&!launcherTrace.catalogReadyLogged))){
        launcherTrace.searchReadyLogged=true;
        if(indexReady)launcherTrace.catalogReadyLogged=true;
        log(launcherTrace.prefix(L"search_ready")+L" index_ready="+std::to_wstring(indexReady?1:0));
    }
    if(!motionEnabled&&!veiled&&visible>0&&!launcherTrace.selectableLogged){
        launcherTrace.selectableLogged=true;
        log(launcherTrace.prefix(L"selectable")+L" visible="+std::to_wstring(visible)+L" veiled=0");
    }
}

void traceStage(HWND hwnd,size_t rows,size_t visible,bool veiled,long long stageMs) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.stageLogged)return;
    launcherTrace.stageLogged=true;
    log(launcherTrace.prefix(L"stage")+L" stage_ms="+std::to_wstring(stageMs)+L" rows="+std::to_wstring(rows)+
        L" veiled="+std::to_wstring(veiled?1:0));
    if(visible>0&&!launcherTrace.selectableLogged){
        launcherTrace.selectableLogged=true;
        log(launcherTrace.prefix(L"selectable")+L" visible="+std::to_wstring(visible)+
            L" veiled="+std::to_wstring(veiled?1:0));
    }
}

void traceSettled(HWND hwnd,size_t visible) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.settledLogged)return;
    launcherTrace.settledLogged=true;
    log(launcherTrace.prefix(L"settled")+L" visible="+std::to_wstring(visible));
}

void traceClose(HWND hwnd) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd))return;
    log(launcherTrace.prefix(L"close")+L" selectable="+std::to_wstring(launcherTrace.selectableLogged?1:0)+
        L" icons_ready="+std::to_wstring(launcherTrace.iconsReadyLogged?1:0)+
        L" missing="+std::to_wstring(launcherTrace.lastMissingIcons));
    launcherTrace.active=false;
    launcherTrace.window=nullptr;
}
}

void noteLauncherIcons(HWND hwnd,size_t total,size_t missing) {
    if(dataProfile()!=DataProfile::development||!launcherTrace.matches(hwnd)||launcherTrace.iconsReadyLogged)return;
    launcherTrace.lastMissingIcons=missing;
    if(missing!=0)return;
    launcherTrace.iconsReadyLogged=true;
    log(launcherTrace.prefix(L"icons_ready")+L" total="+std::to_wstring(total)+L" missing=0");
}

// What the bar and the Dock leave free, in the coordinates of the window. Both lie in front of the launcher.
RECT App::launcherContent() const {
    RECT room=screen.rcWork,edge{};
    if(bar&&GetWindowRect(bar,&edge)&&edge.bottom>room.top&&edge.bottom<room.bottom)room.top=edge.bottom;
    if(dock&&!IsRectEmpty(&dockRect)&&dockRect.top>room.top)room.bottom=std::min(room.bottom,dockRect.top);
    IntersectRect(&room,&room,&screen.rcMonitor);
    if(IsRectEmpty(&room))room=screen.rcMonitor;
    OffsetRect(&room,-screen.rcMonitor.left,-screen.rcMonitor.top);
    return room;
}

// The line below the field. The name of an open folder stands on its card, so here it is said only while a
// search has put the card away.
std::wstring App::screenCaption() const {
    if(appSearch||launcherUi.gridFolders.empty())return launcherCaption();
    return launcherUi.gridOrder==launcher::Order::name?std::wstring{}:std::wstring(launcher::orderNames[static_cast<size_t>(launcherUi.gridOrder)]);
}

// The card with the results of a search: as high as its rows, and never below the Dock.
RECT App::screenResults(int statusHeight) const {
    const auto layout=launcher::measureScreen(launcherContent(),static_cast<int>(launcherScale()),!screenCaption().empty(),1);
    RECT card=layout.results;
    const int pad=lp(8),row=lp(launcher::searchRowHeight);
    const int fit=std::max(1,(height(card)-2*pad-statusHeight)/std::max(1,row));
    const int rows=std::min(fit,static_cast<int>(std::clamp(results.size(),size_t{1},size_t{launcher::searchRows})));
    card.bottom=card.top+2*pad+rows*row+statusHeight;
    return card;
}

// Favourites first, then everything else in the order of the list of all apps. There are no headings on the
// pages; what was used often or lately is reached through the order and the filter.
void App::orderScreenPages() {
    auto all=std::move(launcherUi.gridMatches);
    launcherUi.gridMatches.clear();
    const auto favorite=[&](const AppItem& item){
        return item.kind==AppKind::application&&std::any_of(cfg.launcherFavorites.begin(),cfg.launcherFavorites.end(),
            [&](const auto& saved){return equal(item.target,saved);});
    };
    if(cfg.launcherPinned)for(const auto& saved:cfg.launcherFavorites){
        const auto found=std::find_if(all.begin(),all.end(),[&](const AppItem& item){
            return item.kind==AppKind::application&&equal(item.target,saved);});
        if(found!=all.end())launcherUi.gridMatches.push_back(*found);
    }
    if(!cfg.launcherAll)return;
    // Names of one group need not be neighbours in the order of Windows.
    std::stable_sort(all.begin(),all.end(),[](const AppItem& a,const AppItem& b){
        return launcher::initialGroup(a.name)<launcher::initialGroup(b.name);
    });
    for(auto& item:all)if(!cfg.launcherPinned||!favorite(item))launcherUi.gridMatches.push_back(std::move(item));
}

void App::placeScreenHeader() {
    const bool folder=!launcherUi.gridFolders.empty()&&!appSearch;
    if(const auto back=GetDlgItem(tool,gridBackId)){
        const auto& box=launcherUi.screenFolder.back;
        const int w=std::max(1,static_cast<int>(width(box))),h=std::max(1,static_cast<int>(height(box)));
        if(!sameChildBounds(tool,back,{box.left,box.top,box.left+w,box.top+h},folder))
            SetWindowPos(back,nullptr,box.left,box.top,w,h,
                SWP_NOZORDER|SWP_NOACTIVATE|(folder?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    }
    if(appSearch)updateGridDots(); // When there is a page, showGridPage places the dots with its tiles.
}

// The pages of the apps and folders in gridMatches, between the bar and the Dock.
launcher::Pages App::measureRootPages(const RECT& content) const {
    const int scale=static_cast<int>(launcherScale());
    return launcher::measurePages(launcher::measureScreen(content,scale,!screenCaption().empty(),1).area,scale,
        launcher::screenIcon(cfg.launcherIcon),launcherUi.gridMatches.size());
}

void App::positionScreen() {
    if(!launcherUi.gridViewport||!find)return;
    const bool tracing=dataProfile()==DataProfile::development&&tool&&!toolClosing;
    if(tracing)traceOpen(tool);
    const auto layoutStart=tracing?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
    const int scale=static_cast<int>(launcherScale()),icon=launcher::screenIcon(cfg.launcherIcon);
    const auto content=launcherContent();
    launcherUi.screenContent=content;
    const auto layout=launcher::measureScreen(content,scale,!screenCaption().empty(),1);
    if(launcherUi.gridFolders.empty()){
        launcherUi.gridPages=measureRootPages(content);
        launcherUi.screenDots=launcher::measureScreen(content,scale,false,launcherUi.gridPages.pages()).dots;
        launcherUi.screenFolder={};
    }else{
        launcherUi.screenFolder=launcher::measureFolder({content.left,layout.chrome.listTop,content.right,content.bottom},scale,icon,
            std::max<size_t>(1,launcherUi.gridMatches.size()));
        launcherUi.screenFolder.pages.count=launcherUi.gridMatches.size();
        launcherUi.gridPages=launcherUi.screenFolder.pages;
        launcherUi.screenDots=launcherUi.screenFolder.dots;
    }
    if(launcherUi.screenKeep!=SIZE_MAX){
        if(!launcherUi.gridMatches.empty())launcherUi.gridOffset=launcherUi.gridPages.pageOf(std::min(launcherUi.screenKeep,launcherUi.gridMatches.size()-1));
        launcherUi.screenKeep=SIZE_MAX;
    }
    launcherUi.gridOffset=launcherUi.gridPages.page(launcherUi.gridOffset);
    launcherUi.gridLayout={}; // Of the window. Nothing here reads it.
    positionLauncherHeader();
    // Windows would take along what the list and its tiles show, and that would be seen in the wrong places until
    // the new content is painted. Without it the screen stays as it is until everything changes at once, below.
    const int viewportW=std::max(1,static_cast<int>(width(launcherUi.gridPages.grid)));
    const int viewportH=std::max(1,static_cast<int>(height(launcherUi.gridPages.grid)));
    const auto first=launcherUi.gridPages.first(launcherUi.gridOffset),last=launcherUi.gridPages.last(launcherUi.gridOffset);
    const size_t previousButtons=launcherUi.gridButtons.size();
    if(previousButtons==0)screenTileTooltips.reset(launcherUi.gridTooltip,launcherUi.gridViewport);
    const auto targetButtons=std::min<size_t>(launcherUi.gridPages.last(0),gridMaxItems);
    const auto tileFont=launcherFont(font);
    launcherUi.gridButtons.reserve(targetButtons);
    while(launcherUi.gridButtons.size()<targetButtons){
        const auto slot=launcherUi.gridButtons.size();
        const auto item=first+slot;
        const bool used=item<last;
        // Start with the accessible name, bounds and visibility already in place inside the viewport before
        // it is shown, so binding skips caption readbacks, placement and WM_SETREDRAW toggles.
        const auto name=used?launcherUi.gridMatches[item].name.c_str():L"";
        const auto box=used?launcherUi.gridPages.bounds(item):RECT{0,0,1,1};
        const DWORD style=WS_CHILD|BS_OWNERDRAW|WS_TABSTOP|(used?WS_VISIBLE:0);
        const auto tile=CreateWindowExW(0,L"BUTTON",name,style,box.left,box.top,width(box),height(box),launcherUi.gridViewport,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(gridItemId+static_cast<int>(slot))),instance(),nullptr);
        if(!tile)break;
        SendMessageW(tile,WM_SETFONT,reinterpret_cast<WPARAM>(tileFont),FALSE);
        SetWindowSubclass(tile,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
        launcherUi.gridButtons.push_back(tile);
    }
    if(launcherUi.gridButtons.size()>previousButtons)screenTileTooltips.noteGrown();
    if(!sameChildBounds(tool,launcherUi.gridViewport,{launcherUi.gridPages.grid.left,launcherUi.gridPages.grid.top,
        launcherUi.gridPages.grid.left+viewportW,launcherUi.gridPages.grid.top+viewportH},true))
        SetWindowPos(launcherUi.gridViewport,nullptr,launcherUi.gridPages.grid.left,launcherUi.gridPages.grid.top,viewportW,viewportH,
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOREDRAW);
    launcherUi.gridBindingsDirty=true;
    {
        ScreenBindScope bind(true,previousButtons,launcherUi.gridOffset);
        showGridPage(launcherUi.gridOffset);
    }
    if(tracing&&launcherUi.gridFolders.empty()&&!appSearch){
        const auto layoutMs=std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now()-layoutStart).count();
        traceLayout(tool,launcherUi.gridMatches.size(),launcherUi.visibleGrid.size(),launcherUi.gridButtons.size(),launcherUi.screenDots.boxes(),launcherUi.gridPages.pages(),
            indexReady,IsWindowVisible(tool)!=FALSE,launcherUi.screenVeil,layoutMs);
    }
    if(tool&&IsWindowVisible(tool))
        RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
}

// Puts the items of a page on the tiles. The tiles keep their windows, their order for Tab and their numbers.
void App::showGridPage(int sheet) {
    launcherUi.gridOffset=launcherUi.gridPages.page(sheet);
    launcherUi.gridFirst=launcherUi.gridPages.first(launcherUi.gridOffset);
    const auto visible=std::min(launcherUi.gridPages.last(launcherUi.gridOffset)-launcherUi.gridFirst,launcherUi.gridButtons.size());
    const bool toolShown=tool&&IsWindowVisible(tool)!=FALSE;
    const bool freshPosition=screenBind.fromPosition&&screenBind.sheet==launcherUi.gridOffset;
    const bool freshAll=freshPosition&&screenBind.freshFrom==0;
    const auto slotOf=[&](HWND control){
        return static_cast<size_t>(std::find(launcherUi.gridButtons.begin(),launcherUi.gridButtons.end(),control)-launcherUi.gridButtons.begin());
    };
    // A press on a tile ends here: the tile is about to stand for another app.
    if(!freshAll)if(const auto capture=GetCapture();capture&&slotOf(capture)<launcherUi.gridButtons.size())SendMessageW(capture,WM_CANCELMODE,0,0);
    const auto focus=freshAll?launcherUi.gridButtons.size():slotOf(GetFocus());
    if(launcherUi.gridTooltip&&toolShown)SendMessageW(launcherUi.gridTooltip,TTM_POP,0,0);
    launcherUi.visibleGrid.assign(launcherUi.gridMatches.begin()+launcherUi.gridFirst,launcherUi.gridMatches.begin()+launcherUi.gridFirst+visible);
    for(size_t slot=0;slot<visible;++slot){
        const auto tile=launcherUi.gridButtons[slot];
        if(!launcherUi.fades.empty())launcherUi.fades.erase(tile);
        if(freshPosition&&slot>=screenBind.freshFrom)continue;
        if(windowText(tile)!=launcherUi.visibleGrid[slot].name){
            // A button paints itself as soon as its text changes. Paint the page together below.
            if(toolShown)SendMessageW(tile,WM_SETREDRAW,FALSE,0);
            SetWindowTextW(tile,launcherUi.visibleGrid[slot].name.c_str());
            if(toolShown)SendMessageW(tile,WM_SETREDRAW,TRUE,0);
        }
    }
    if(!freshAll&&!launcher::positionTiles(launcherUi.gridButtons,visible,nullptr,
        [&](size_t slot){return launcherUi.gridPages.bounds(launcherUi.gridFirst+slot);}))
        log(L"Launcher page placement failed");
    // The focus stays on a tile that can be seen, or goes back to the field.
    if(focus<launcherUi.gridButtons.size()&&focus>=visible){
        // A button paints itself as soon as it gets the focus, here before the rest of its page.
        const auto next=visible?launcherUi.gridButtons[visible-1]:nullptr;
        if(next&&toolShown)SendMessageW(next,WM_SETREDRAW,FALSE,0);
        SetFocus(next?next:find);
        if(next&&toolShown)SendMessageW(next,WM_SETREDRAW,TRUE,0);
    }
    launcherUi.gridBindingsDirty=false;
    // What the launcher shows first when it opens is the last to go when it has closed (restLauncherIcons).
    if(launcherUi.gridFolders.empty()&&!appSearch&&launcherUi.gridOffset==0)
        launcherUi.shelfRest={shelfWants(0,launcherUi.gridPages.perPage()),shelfTileSide(),shelfBudget()};
    queueGridImages();
    if(dataProfile()==DataProfile::development&&launcherUi.gridFolders.empty()&&!appSearch&&launcherUi.gridOffset==0&&!launcherUi.visibleGrid.empty()){
        const auto wants=launcherUi.visibleGrid.size()==launcherUi.gridPages.last(0)?launcherUi.shelfRest.first:shelfWants(launcherUi.gridFirst,launcherUi.gridFirst+launcherUi.visibleGrid.size());
        size_t missing{};
        for(const auto& want:wants)if(launcherUi.shelf.side(want.target)<want.side)++missing;
        noteLauncherIcons(tool,wants.size(),missing);
    }
    updateGridDots();
    SetTimer(bar,screenWarmTimer,screenWarmPause,nullptr);
    if(!screenBind.fromPosition&&toolShown)
        RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
}

void App::turnGridPage(int sheet,bool animate) {
    sheet=launcherUi.gridPages.page(sheet);
    if(sheet==launcherUi.gridOffset&&!launcherUi.gridBindingsDirty)return;
    const bool slid=animate&&!launcherUi.gridBindingsDirty&&slideGridPages(sheet);
    if(!slid)endPageSlide();
    showGridPage(sheet);
    // The empty tiles are there before the pictures above them move on.
    if(slid)RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    else paintGridPage();
}

// Paints the page on screen as one picture. Its tiles are windows, and Windows paints them one after the other:
// a page that did not slide in was seen to fill up, over two or three frames. Where the picture cannot be made,
// the tiles paint themselves as before.
void App::paintGridPage() {
    RECT area{};
    if(!launcherUi.gridViewport||launcherUi.gridBlank||launcherUi.screenVeil||!IsWindowVisible(launcherUi.gridViewport)||!GetClientRect(launcherUi.gridViewport,&area)||IsRectEmpty(&area))return;
    // Without the style of the window, whose own drawing leaves its tiles out.
    const auto dc=GetDCEx(launcherUi.gridViewport,nullptr,DCX_CACHE|DCX_CLIPSIBLINGS);
    if(!dc)return;
    const auto memory=CreateCompatibleDC(dc);
    const auto bitmap=memory?CreateCompatibleBitmap(dc,width(area),height(area)):nullptr;
    bool painted=false;
    if(bitmap){
        const auto old=SelectObject(memory,bitmap);
        paintLauncherUnder(memory,launcherUi.gridViewport,area);
        const bool cues=!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
        const auto focus=GetFocus(),capture=GetCapture();
        const auto tileDc=CreateCompatibleDC(memory);
        const auto colors=palette();
        for(size_t slot=0;slot<launcherUi.visibleGrid.size()&&slot<launcherUi.gridButtons.size();++slot){
            const auto tile=launcherUi.gridButtons[slot];
            const bool pressed=(tile==focus||tile==capture)&&(SendMessageW(tile,BM_GETSTATE,0,0)&BST_PUSHED);
            const auto target=pressed?launcher::pressLevel:
                GetPropW(tile,buttonHover)?launcher::hoverLevel:launcher::restLevel;
            const double level=launcherLevel(tile,target);
            const auto bounds=launcherUi.gridPages.bounds(launcherUi.gridFirst+slot);
            const auto& entry=launcherUi.visibleGrid[slot];
            if(tileDc&&level<=launcher::hoverLevel&&width(bounds)==launcherUi.gridPages.tileWidth&&height(bounds)==launcherUi.gridPages.tileHeight){
                if(level>0||(cues&&tile==focus)){
                    RECT plate=bounds;InflateRect(&plate,-lp(2),-lp(2));
                    ui::card(memory,plate,lp(ui::cardRadius),
                        level>0?launcherFace(launcherUnderColor(tile),level):CLR_INVALID,
                        cues&&tile==focus?colors.focus:CLR_INVALID);
                }
                const auto* cached=screenTile(entry);
                bool drawn=false;
                if(cached){
                    const auto oldTile=SelectObject(tileDc,cached->bitmap);
                    drawn=AlphaBlend(memory,bounds.left,bounds.top,width(bounds),height(bounds),tileDc,0,0,
                        width(bounds),height(bounds),{AC_SRC_OVER,0,255,AC_SRC_ALPHA})!=FALSE;
                    SelectObject(tileDc,oldTile);
                }
                if(!drawn)drawScreenContent(memory,entry,bounds,0);
            }else{
                drawScreenTile(memory,entry,bounds,level>0?launcherUnderColor(tile):launcherBackground(),
                    level,cues&&tile==focus);
            }
        }
        if(tileDc)DeleteDC(tileDc);
        painted=BitBlt(dc,0,0,width(area),height(area),memory,0,0,SRCCOPY)!=FALSE;
        SelectObject(memory,old);
        DeleteObject(bitmap);
    }
    if(memory)DeleteDC(memory);
    ReleaseDC(launcherUi.gridViewport,dc);
    if(painted)RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_VALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
}

// One button for each page, or a single one that names the page when there are too many for dots.
void App::updateGridDots() {
    const int wanted=launcherScreen()&&!appSearch&&launcherUi.gridViewport?launcherUi.screenDots.boxes():0;
    const int sheets=launcherUi.gridPages.pages();
    const int previous=static_cast<int>(launcherUi.gridDots.size());
    const bool toolShown=tool&&IsWindowVisible(tool)!=FALSE;
    while(static_cast<int>(launcherUi.gridDots.size())<wanted){
        const int at=static_cast<int>(launcherUi.gridDots.size());
        const int sheet=launcherUi.screenDots.text?launcherUi.gridOffset:at;
        const auto name=launcher::pageName(sheet,sheets);
        const auto box=launcherUi.screenDots.box(at);
        const DWORD style=WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|BS_NOTIFY|(sheet==launcherUi.gridOffset?WS_TABSTOP:0);
        const auto dot=CreateWindowExW(0,L"BUTTON",name.c_str(),style,box.left,box.top,width(box),height(box),tool,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(gridDotId+at)),instance(),nullptr);
        if(!dot)break;
        SetWindowSubclass(dot,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
        toolChildren.push_back(dot);
        launcherUi.gridDots.push_back(dot);
    }
    for(int at=0;at<previous;++at){
        const auto dot=launcherUi.gridDots[at];
        if(at>=wanted){
            if(GetWindowLongPtrW(dot,GWL_STYLE)&WS_VISIBLE)ShowWindow(dot,SW_HIDE);
            continue;
        }
        const int sheet=launcherUi.screenDots.text?launcherUi.gridOffset:at;
        const auto name=launcher::pageName(sheet,sheets);
        const bool textChanged=windowText(dot)!=name;
        if(textChanged)SetWindowTextW(dot,name.c_str());
        // Tab stops at the dot of the page on screen; the arrow keys go on from there.
        const auto style=GetWindowLongPtrW(dot,GWL_STYLE);
        const auto next=sheet==launcherUi.gridOffset?style|WS_TABSTOP:style&~WS_TABSTOP;
        const bool styleChanged=next!=style;
        if(styleChanged)SetWindowLongPtrW(dot,GWL_STYLE,next);
        const auto box=launcherUi.screenDots.box(at);
        const bool moved=!sameChildBounds(tool,dot,box,true);
        if(moved)SetWindowPos(dot,nullptr,box.left,box.top,width(box),height(box),
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_SHOWWINDOW);
        if(toolShown&&(moved||textChanged||styleChanged))InvalidateRect(dot,nullptr,FALSE);
    }
}

// Whether a control stands on the card of the open folder and not on the picture.
bool App::onLauncherCard(HWND control) const {
    if(launcherUi.gridFolders.empty()||appSearch||launcherUi.screenVeil||!control)return false;
    if(control==launcherUi.gridViewport||GetParent(control)==launcherUi.gridViewport)return true;
    const int id=GetDlgCtrlID(control);
    return GetParent(control)==tool&&(id==gridBackId||(id>=gridDotId&&id<gridDotId+launcher::dotLimit));
}

// The colour under a control, for the plate that is mixed from it. The picture is blurred until nothing in it
// has an edge, so that its colour in the middle of a control stands for all of it.
COLORREF App::launcherUnderColor(HWND control) const {
    if(!launcherScreen()||!launcherUi.backdropPicture.pixels||onLauncherCard(control))return launcherBackground();
    RECT area{};
    if(!control||!GetClientRect(control,&area))return launcherBackground();
    POINT middle{width(area)/2,height(area)/2};
    MapWindowPoints(control,tool,&middle,1);
    if(middle.x<0||middle.y<0||middle.x>=launcherUi.backdropPicture.size.cx||middle.y>=launcherUi.backdropPicture.size.cy)return launcherBackground();
    const auto pixel=launcherUi.backdropPicture.pixels[static_cast<size_t>(middle.y)*launcherUi.backdropPicture.size.cx+middle.x];
    return RGB(pixel>>16&255,pixel>>8&255,pixel&255);
}

// Paints what lies under a control into its own drawing: the picture, the card, or the colour of the theme.
void App::paintLauncherUnder(HDC dc,HWND control,const RECT& area) const {
    if(!launcherScreen()||!launcherUi.backdropDc||onLauncherCard(control)){ui::fill(dc,area,launcherBackground());return;}
    POINT origin{};
    if(control!=tool)MapWindowPoints(control,tool,&origin,1);
    if(!BitBlt(dc,area.left,area.top,width(area),height(area),launcherUi.backdropDc,origin.x+area.left,origin.y+area.top,SRCCOPY))
        ui::fill(dc,area,launcherBackground());
}

void App::drawLauncherScreen(HDC dc,RECT area) {
    if(dataProfile()==DataProfile::development&&tool&&!toolClosing&&IsWindowVisible(tool))
        traceFirstPaint(tool,find!=nullptr,indexReady,launcherUi.visibleGrid.size(),launcherUi.backdropPicture.bitmap!=nullptr,
            gridMotionEnabled(),launcherUi.screenVeil);
    const auto colors=palette();
    paintLauncherUnder(dc,tool,area);
    const auto chrome=launcherChrome();
    drawLauncherField(dc,{});
    ui::icon(dc,Glyph::search,chrome.icon,ui::readable(colors.quiet,colors.text,launcherFieldColor()));
    if(const auto caption=screenCaption();!caption.empty())
        ui::label(dc,caption,{launcherUi.screenContent.left+lp(16),chrome.captionTop,launcherUi.screenContent.right-lp(16),chrome.captionBottom},
            launcherFont(bold),colors.text,DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    if(searchVisible()){
        const auto* told=searchStatus();
        const int pad=lp(8),note=told?lp(launcher::searchStatusHeight):0;
        const auto card=screenResults(note);
        ui::card(dc,card,lp(ui::cardRadius+4),launcherBackground(),launcherEdge());
        if(results.empty()){
            const auto message=!indexReady||searchWaiting()?L"検索しています…":latestSearch.empty()?L"表示できるアプリがありません":
                L"一致する項目がありません";
            surfaceText(dc,message,{card.left+pad+lp(13),card.top+pad,card.right-pad,card.top+pad+lp(launcher::searchRowHeight)},
                launcherFont(font),colors.text);
        }
        if(told)surfaceText(dc,told,{card.left+pad+lp(13),card.bottom-pad-note,card.right-pad,card.bottom-pad},
            launcherFont(smallFont),launcherQuiet());
    }else if(!launcherUi.gridFolders.empty()&&!launcherUi.screenVeil){
        ui::card(dc,launcherUi.screenFolder.card,lp(ui::panelRadius),launcherBackground(),launcherEdge());
        ui::label(dc,launcherUi.gridFolders.back().item.name,launcherUi.screenFolder.title,launcherFont(bold),colors.text,
            DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
}

HFONT App::screenLabelFont() {
    const auto source=launcherFont(font);
    const int size=lp(13);
    if(launcherUi.screenLabel.face&&launcherUi.screenLabel.from==source&&launcherUi.screenLabel.size==size)return launcherUi.screenLabel.face;
    if(launcherUi.screenLabel.face)DeleteObject(launcherUi.screenLabel.face);
    launcherUi.screenLabel={};
    LOGFONTW description{};
    if(GetObjectW(source,sizeof(description),&description)){
        description.lfHeight=-size;
        launcherUi.screenLabel={CreateFontIndirectW(&description),source,size};
    }
    return launcherUi.screenLabel.face?launcherUi.screenLabel.face:source; // The normal text where the font cannot be made.
}

// The icon and the name of a tile. pressed: by how many pixels the icon gives way.
void App::drawScreenContent(HDC dc,const AppItem& entry,RECT bounds,int pressed) {
    const int size=launcherUi.gridPages.icon;
    const int left=bounds.left+(width(bounds)-size)/2,top=bounds.top+lp(launcher::tilePadTop);
    drawLauncherIcon(dc,entry,symbolAt(left+pressed/2,top+pressed/2,size-pressed));
    const int labelTop=top+size+lp(launcher::tileLabelGap);
    ui::label(dc,entry.name,{bounds.left+lp(6),labelTop,bounds.right-lp(6),std::min(static_cast<int>(bounds.bottom),labelTop+lp(launcher::tileLabel))},
        screenLabelFont(),palette().text,DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}

bool App::paintScreenIcons(DWORD* pixels,int wide,int tall,const std::function<void(HDC,COLORREF)>& draw) {
    const launcher::HeldIcons::Hold hold(launcherUi.heldIcons);
    return ui::paintTransparent(pixels,wide,tall,draw);
}

// One tile: the plate under the pointer or the focus, then the icon and the name in one line.
void App::drawScreenTile(HDC dc,const AppItem& entry,RECT bounds,COLORREF under,double level,bool focus) {
    const auto colors=palette();
    if(level>0||focus){
        RECT plate=bounds;InflateRect(&plate,-lp(2),-lp(2));
        ui::card(dc,plate,lp(ui::cardRadius),level>0?launcherFace(under,level):CLR_INVALID,focus?colors.focus:CLR_INVALID);
    }
    // A press makes the icon a little smaller, as something that gives way.
    const int size=launcherUi.gridPages.icon,pressed=level>launcher::hoverLevel?
        static_cast<int>(std::lround(size*.04*(level-launcher::hoverLevel)/(launcher::pressLevel-launcher::hoverLevel))):0;
    const auto* tile=pressed||width(bounds)!=launcherUi.gridPages.tileWidth||height(bounds)!=launcherUi.gridPages.tileHeight?nullptr:screenTile(entry);
    if(const auto memory=tile?CreateCompatibleDC(dc):nullptr){
        const auto old=SelectObject(memory,tile->bitmap);
        const bool drawn=AlphaBlend(dc,bounds.left,bounds.top,width(bounds),height(bounds),memory,0,0,width(bounds),height(bounds),
            {AC_SRC_OVER,0,255,AC_SRC_ALPHA})!=FALSE;
        SelectObject(memory,old);
        DeleteDC(memory);
        if(drawn)return;
    }
    drawScreenContent(dc,entry,bounds,pressed);
}

void App::drawScreenItem(const DRAWITEMSTRUCT& item,double level) {
    paintLauncherUnder(item.hDC,item.hwndItem,item.rcItem);
    const auto slot=static_cast<size_t>(static_cast<int>(item.CtlID)-gridItemId);
    // While pictures of the pages move above them, the tiles show nothing of their own.
    if(slot>=launcherUi.visibleGrid.size()||launcherUi.gridBlank||launcherUi.screenVeil)return;
    const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    drawScreenTile(item.hDC,launcherUi.visibleGrid[slot],item.rcItem,launcherUnderColor(item.hwndItem),level,focus);
}

void App::drawGridDot(const DRAWITEMSTRUCT& item) {
    bufferedPaint(item.hDC,item.rcItem,[&](HDC dc){
        const auto colors=palette();
        const auto bounds=item.rcItem;
        paintLauncherUnder(dc,item.hwndItem,bounds);
        // They stay while the pages come and go above them; those of a folder are in the picture of its card.
        if(launcherUi.screenVeil&&!(launcherUi.screenSwap.lift&&launcherUi.gridFolders.empty()))return;
        const auto under=launcherUnderColor(item.hwndItem);
        const int at=static_cast<int>(item.CtlID)-gridDotId;
        const bool current=launcherUi.screenDots.text||at==launcherUi.gridOffset;
        const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
        const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
        if(focus||(launcherUi.screenDots.text&&hover)){
            RECT plate=bounds;InflateRect(&plate,launcherUi.screenDots.text?0:-lp(1),-lp(3));
            ui::card(dc,plate,lp(ui::controlRadius),launcherUi.screenDots.text&&hover?launcherFace(under,launcher::hoverLevel):CLR_INVALID,
                focus?colors.focus:CLR_INVALID);
        }
        if(launcherUi.screenDots.text){
            ui::label(dc,launcher::pageText(launcherUi.gridOffset,launcherUi.gridPages.pages()),bounds,launcherFont(smallFont),colors.text,
                DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            return;
        }
        const int size=lp(launcher::dotSize);
        const RECT dot{bounds.left+(width(bounds)-size)/2,bounds.top+(height(bounds)-size)/2,
            bounds.left+(width(bounds)-size)/2+size,bounds.top+(height(bounds)-size)/2+size};
        // The page on screen in the colour of the text; the others stand back, but never so far that they
        // cannot be told from the ground (launcher::dotContrast).
        ui::card(dc,dot,size/2,current?colors.text:launcher::backdropDot(under,colors.text,highContrast()?.7:hover?.62:.4));
    });
}

bool App::handleScreenKey(const MSG& msg,size_t item) {
    const auto key=msg.wParam;
    if(launcherUi.gridMatches.empty())return false;
    const bool dot=std::find(launcherUi.gridDots.begin(),launcherUi.gridDots.end(),msg.hwnd)!=launcherUi.gridDots.end();
    if(item==SIZE_MAX){
        if(key==VK_PRIOR||key==VK_NEXT){turnGridPage(launcherUi.gridOffset+(key==VK_NEXT?1:-1),true);return true;}
        if(dot&&(key==VK_LEFT||key==VK_RIGHT)){
            turnGridPage(launcherUi.gridOffset+(key==VK_RIGHT?1:-1),true);
            // The dot of the new page takes the focus, so that the keys go on from it.
            if(!launcherUi.screenDots.text&&launcherUi.gridOffset<static_cast<int>(launcherUi.gridDots.size()))SetFocus(launcherUi.gridDots[launcherUi.gridOffset]);
            return true;
        }
        if(dot&&(key==VK_HOME||key==VK_END)){
            turnGridPage(key==VK_HOME?0:launcherUi.gridPages.pages()-1,true);
            if(!launcherUi.screenDots.text&&launcherUi.gridOffset<static_cast<int>(launcherUi.gridDots.size()))SetFocus(launcherUi.gridDots[launcherUi.gridOffset]);
            return true;
        }
        if(key==VK_DOWN&&msg.hwnd==find){focusGridItem(launcherUi.gridFirst);return true;}
        if(key==VK_UP&&dot&&!launcherUi.visibleGrid.empty()){focusGridItem(launcherUi.gridFirst+launcherUi.visibleGrid.size()-1);return true;}
        return false; // Home, End and the arrows belong to the text of the field.
    }
    if(key!=VK_LEFT&&key!=VK_RIGHT&&key!=VK_UP&&key!=VK_DOWN&&key!=VK_HOME&&key!=VK_END&&key!=VK_PRIOR&&key!=VK_NEXT)return false;
    if(const auto next=launcherUi.gridPages.move(item,key))focusGridItem(*next);
    else if(key==VK_UP)SetFocus(find);
    return true;
}

// The press is over. It is forgotten before the capture is given up: the window hears of that as well
// (WM_CAPTURECHANGED), and must then find nothing left to end.
ScreenPress App::takeScreenPress() {
    const auto press=std::exchange(launcherUi.screenPress,{});
    if(press.held&&GetCapture()==tool)ReleaseCapture();
    return press;
}

// Ends a press that has no button going up: the capture was taken away, the button was let go where the
// window does not hear of it, or what was pressed is about to change. Pages that a hand held must not stay
// where it left them. settle: they come to rest on the nearest page, as if let go without a push; otherwise
// the page is there at once, because the window closes or is built anew.
void App::endScreenPress(bool settle) {
    const auto press=takeScreenPress();
    if(!press.dragging||!launcherUi.pageSlide.active)return;
    if(settle&&tool&&!toolClosing&&launcherUi.gridViewport&&gridMotionEnabled())releaseGridPages(0,0);
    else endPageSlide();
}

// A press arrives while pictures move. They come to rest, and the press goes on to what it met: the field, the
// dots and the buttons stand where they are seen. On the pages (`onPages`: a tile, or the ground between them)
// the tiles are already those of the page that is on its way, so the press would act on something that is not
// seen there. True then: the press is dropped. A page that has all but arrived takes the press
// (launcher::pressMeetsPicture).
bool App::settleScreenForPress(const MSG& msg,bool onPages) {
    if(!launcherUi.pageSlide.active&&!launcherUi.screenSwap.active)return false;
    bool meets=!onPages;
    if(onPages&&!launcherUi.screenSwap.active&&!launcherUi.screenPress.dragging&&!launcherUi.pageSlide.strip.empty()&&launcherUi.gridViewport){
        const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(launcherUi.gridPages.grid);
        POINT at=msg.pt;
        ScreenToClient(launcherUi.gridViewport,&at);
        meets=launcher::pressMeetsPicture(launcherUi.gridPages,launcherUi.gridOffset,at,(launcherUi.pageSlide.strip.target-launcherUi.pageSlide.strip.at.position)*pitch,
            static_cast<int>(launcherScale()));
    }
    stopScreenMotion(true);
    return !meets;
}

// Clicks on empty ground, and a hand that drags the pages. Tiles are buttons that take the mouse for themselves,
// so all of this is seen before the message reaches its window.
bool App::handleScreenMouse(const MSG& msg) {
    if(!launcherScreen()||!tool||toolClosing||launcherUi.gridMenuOpen)return false;
    const bool right=msg.message==WM_RBUTTONDOWN||msg.message==WM_RBUTTONDBLCLK;
    if(msg.message!=WM_LBUTTONDOWN&&msg.message!=WM_LBUTTONUP&&msg.message!=WM_MOUSEMOVE&&msg.message!=WM_LBUTTONDBLCLK&&
        !right&&msg.message!=WM_RBUTTONUP)return false;
    if(msg.hwnd!=tool&&!IsChild(tool,msg.hwnd))return false;
    POINT at=msg.pt;
    ScreenToClient(tool,&at);
    const bool tile=std::find(launcherUi.gridButtons.begin(),launcherUi.gridButtons.end(),msg.hwnd)!=launcherUi.gridButtons.end();
    const bool ground=msg.hwnd==tool||msg.hwnd==launcherUi.gridViewport;
    // The rim of the search field and its glass are the window itself. They stand still like the field.
    const auto field=launcherChrome().field;
    const bool onField=ground&&PtInRect(&field,at),onPages=(tile||ground)&&!onField;
    // The menu of a tile belongs to the app that is seen there. Windows opens it when the button goes up, by
    // which time nothing moves any more: the press that was dropped is remembered until then.
    if(right){launcherUi.screenMenuDropped=settleScreenForPress(msg,onPages);return launcherUi.screenMenuDropped;}
    if(msg.message==WM_RBUTTONUP)return std::exchange(launcherUi.screenMenuDropped,false);
    if(msg.message==WM_LBUTTONDOWN||msg.message==WM_LBUTTONDBLCLK){
        endScreenPress();
        const bool again=std::exchange(launcherUi.screenPressDropped,false);
        if(settleScreenForPress(msg,onPages)){launcherUi.screenPressDropped=true;return true;}
        // Windows counts the press after a dropped one as the second of a double click, of which a button only
        // tells its parent. The tile is pressed as by any first press. A double click that was not dropped stays
        // one, so that two quick presses do not open an app twice.
        if(tile&&again&&msg.message==WM_LBUTTONDBLCLK){
            launcherUi.screenPress.held=true;launcherUi.screenPress.from=msg.hwnd;
            launcherUi.screenPress.start=launcherUi.screenPress.last=msg.pt;launcherUi.screenPress.lastTime=msg.time;
            SendMessageW(msg.hwnd,WM_LBUTTONDOWN,msg.wParam,msg.lParam);
            return true;
        }
        if(!tile&&!ground)return false;
        if(onField)return false; // The window gives the field the focus.
        bool inert=false;
        if(ground&&appSearch){
            const auto card=screenResults(searchStatus()?lp(launcher::searchStatusHeight):0);
            if(PtInRect(&card,at))return true;
        }else if(ground&&!launcherUi.gridFolders.empty())inert=PtInRect(&launcherUi.screenFolder.card,at)!=FALSE;
        launcherUi.screenPress.held=true;launcherUi.screenPress.inert=inert;launcherUi.screenPress.from=tile?msg.hwnd:nullptr;
        launcherUi.screenPress.start=launcherUi.screenPress.last=msg.pt;launcherUi.screenPress.lastTime=msg.time;
        if(tile)return false; // The button presses itself.
        SetCapture(tool);
        return true;
    }
    if(!launcherUi.screenPress.held){
        if(msg.message==WM_MOUSEMOVE&&tile&&launcherUi.gridTooltip&&launcherUi.gridViewport&&
            (screenTileTooltips.pending(launcherUi.gridButtons.size())||
             screenTileTooltips.tooltip!=launcherUi.gridTooltip||
             screenTileTooltips.viewport!=launcherUi.gridViewport))
            screenTileTooltips.registerTile(launcherUi.gridTooltip,launcherUi.gridViewport,msg.hwnd);
        return false;
    }
    const bool across=!appSearch&&!launcherUi.gridMatches.empty();
    if(msg.message==WM_MOUSEMOVE){
        if(!(msg.wParam&MK_LBUTTON)){endScreenPress(true);return false;} // Let go where no message told of it.
        const int moved=msg.pt.x-launcherUi.screenPress.start.x,risen=msg.pt.y-launcherUi.screenPress.start.y;
        if(!launcherUi.screenPress.dragging){
            if(!across||std::abs(moved)<lp(10)||std::abs(moved)<=std::abs(risen))return false;
            // From here on the hand holds the pages, and the tile under it is no longer pressed.
            if(launcherUi.screenPress.from)SendMessageW(launcherUi.screenPress.from,WM_CANCELMODE,0,0);
            SetCapture(tool);
            launcherUi.screenPress.dragging=true;
            launcherUi.screenPress.origin=launcherUi.gridOffset;
            launcherUi.screenPress.start=msg.pt; // No jump by the way that it took to tell a drag from a click.
            holdGridPages();
            return true;
        }
        if(const auto elapsed=msg.time-launcherUi.screenPress.lastTime;elapsed>0){
            const double speed=static_cast<double>(msg.pt.x-launcherUi.screenPress.last.x)/elapsed;
            launcherUi.screenPress.speed=launcherUi.screenPress.speed*.4+speed*.6;
            launcherUi.screenPress.last=msg.pt;launcherUi.screenPress.lastTime=msg.time;
        }
        dragGridPages(moved);
        return true;
    }
    // The button goes up.
    const auto press=takeScreenPress();
    if(press.dragging){
        const int moved=msg.pt.x-press.start.x;
        // A hand that stood still before it let go gives no push.
        releaseGridPages(moved,msg.time-press.lastTime>90?0:press.speed);
        return true;
    }
    if(press.from)return false; // A click on a tile: the button reports it.
    if(press.inert)return true;
    // Empty ground: out of the folder, or out of the launcher.
    if(!launcherUi.gridFolders.empty()&&!appSearch)leaveGridFolder();
    else closeTool();
    return true;
}

// ---- The picture behind the launcher ----

bool App::backdropWanted() const {
    return launcherScreen()&&cfg.glass&&!opaque&&!safe&&!highContrast();
}

void App::dropBackdropPicture() {
    launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();
    if(launcherUi.backdropDc){
        if(launcherUi.backdropOld)SelectObject(launcherUi.backdropDc,launcherUi.backdropOld);
        DeleteDC(launcherUi.backdropDc);
    }
    if(launcherUi.backdropPicture.bitmap)DeleteObject(launcherUi.backdropPicture.bitmap);
    launcherUi.backdropDc=nullptr;launcherUi.backdropOld=nullptr;launcherUi.backdropPicture={};
}

void App::releaseBackdrop() {
    launcherUi.backdropLoader.cancel();
    launcherUi.backdropAsked=0;
    dropBackdropPicture();
}

// Asks for the picture in the colours of the theme as it is now. Until it is there, and where there is none,
// the launcher has the plain colour of the theme.
void App::requestBackdrop() {
    if(tool&&launcherScreen()&&!toolClosing)traceOpen(tool);
    const launcher::BackdropTone tone{palette().base,palette().text};
    // Where even the plain colour would not carry the text, a picture toned towards it would not either.
    if(!tool||!backdropWanted()||launcher::backdropContrastOn(tone,tone.base)<launcher::backdropContrast){
        const bool shown=launcherUi.backdropPicture.bitmap!=nullptr;
        releaseBackdrop();
        if(tool&&launcherScreen()&&!toolClosing)traceBackdropResult(tool,L"plain",0,false,false,0);
        if(shown&&tool)RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
        return;
    }
    const SIZE size{width(toolFinal),height(toolFinal)};
    const bool fits=launcherUi.backdropPicture.bitmap&&launcherUi.backdropPicture.size.cx==size.cx&&launcherUi.backdropPicture.size.cy==size.cy&&sameTone(tone,launcherUi.backdropTone);
    if(!fits&&launcherUi.backdropPicture.bitmap){
        // A picture for other colours or another size would show text that cannot be read.
        dropBackdropPicture();
        RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
    }
    launcherUi.backdropTone=tone;
    launcherUi.backdropLoader.attach(bar,backdropReady);
    // Opening asks twice: before the window is built, so that the picture is there in time, and while it is built.
    const auto number=launcherUi.backdropLoader.request({cfg.video,cfg.image,size,tone},launcherUi.backdropAsked);
    if(std::exchange(launcherUi.backdropAsked,number)!=number)
        launcherUi.backdropAskedAt=std::chrono::steady_clock::now();
    static bool reported;
    if(!launcherUi.backdropAsked){
        if(tool&&launcherScreen()&&!toolClosing)traceBackdropResult(tool,L"failed",0,false,false,0);
        if(!std::exchange(reported,true))log(L"Launcher backdrop could not be requested; keeping the plain colour");
    }
}

void App::showBackdrop(unsigned number,launcher::BackdropTrouble trouble) {
    // Each reason once: the launcher opens often, and the log names no file.
    static bool reported[5];
    const auto report=[&](launcher::BackdropTrouble why){
        const auto at=static_cast<size_t>(why);
        if(at>=std::size(reported)||std::exchange(reported[at],true))return;
        switch(why){
        case launcher::BackdropTrouble::unreadable:log(L"Launcher backdrop: the wallpaper could not be read; keeping the plain colour");break;
        case launcher::BackdropTrouble::noBitmap:log(L"Launcher backdrop: no bitmap for the picture; keeping the plain colour");break;
        case launcher::BackdropTrouble::failed:log(L"Launcher backdrop: making the picture failed; keeping the plain colour");break;
        default:break; // Windows shows a plain colour itself.
        }
    };
    report(trouble);
    if(!number||number!=launcherUi.backdropAsked)return; // Asked again since, or closed.
    auto picture=launcherUi.backdropLoader.take(number);
    if(!picture.bitmap){
        if(tool&&launcherScreen()&&!toolClosing)
            traceBackdropResult(tool,L"trouble",0,false,false,static_cast<int>(trouble));
        return;
    }
    launcherUi.backdropPatience.came(picture.took,picture.read);
    const bool fits=tool&&!toolClosing&&backdropWanted()&&picture.size.cx==width(toolFinal)&&picture.size.cy==height(toolFinal);
    const auto dc=fits?CreateCompatibleDC(nullptr):nullptr;
    if(!dc){
        if(fits){
            report(launcher::BackdropTrouble::noBitmap);
            traceBackdropResult(tool,L"trouble",picture.took.count(),picture.read,false,
                static_cast<int>(launcher::BackdropTrouble::noBitmap));
        }
        else launcherUi.backdropAsked=0; // It came for a launcher that is closing, which asks again if it turns round.
        DeleteObject(picture.bitmap);
        return;
    }
    // A launcher that is already there keeps its look above the new one for a moment, and lets it through.
    const bool late=!launcherUi.started&&launcherUi.alpha>=1.&&IsWindowVisible(tool)&&gridMotionEnabled()&&
        !launcherUi.pageSlide.active&&!launcherUi.screenSwap.active;
    traceBackdropResult(tool,L"ready",picture.took.count(),picture.read,late,0);
    dropBackdropPicture();
    const bool fade=late&&launcherUi.backdropFade.capture(tool,0)&&launcherUi.backdropFade.show(1);
    if(late&&!fade)launcherUi.backdropFade.reset();
    launcherUi.backdropPicture=picture;
    launcherUi.backdropDc=dc;
    launcherUi.backdropOld=SelectObject(dc,picture.bitmap);
    if(IsWindowVisible(tool)){
        if(find)InvalidateRect(find,nullptr,TRUE); // The field takes its colour from the picture.
        recolorScreenRows();
        RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|(fade?RDW_UPDATENOW:0));
    }
    if(!fade)return;
    GdiFlush();
    launcherUi.backdropFadeStarted=std::chrono::steady_clock::now();
    scheduleFrame();
    if(!frameArmed){launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();}
}

// Before the launcher is painted for the first time. The message that tells of the picture is only read after
// that: the launcher was painted on the plain colour, shown, and at once painted again as a whole, every time
// that it opened. A picture that does not come in time fades in as before.
void App::awaitBackdrop() {
    if(!launcherUi.backdropAsked||launcherUi.backdropPicture.bitmap)return;
    const auto passed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-launcherUi.backdropAskedAt);
    if(const auto told=launcherUi.backdropLoader.wait(launcherUi.backdropAsked,launcherUi.backdropPatience.wait(passed)))showBackdrop(launcherUi.backdropAsked,*told);
    else{
        launcherUi.backdropPatience.missed();
        traceBackdropTimeout(tool);
    }
}

// ---- Movement ----

// The picture of a tile: its icon and its name, with nothing behind them. Painted when it is first asked for
// and copied from then on, onto the tile itself and into the pictures of the pages that slide: drawing a page
// of icons and names took tens of milliseconds, which was felt as a wait before every page turn.
// Null where the picture cannot be made; the caller then draws the tile itself.
const ScreenTile* App::screenTile(const AppItem& entry) {
    const auto colors=palette();
    const ScreenTileStamp stamp{launcherUi.gridPages.tileWidth,launcherUi.gridPages.tileHeight,launcherUi.gridPages.icon,colors.text,colors.card,colors.accent,
        colors.quiet,screenLabelFont()};
    if(!(stamp==launcherUi.screenTileStamp)){clearScreenTiles();launcherUi.screenTileStamp=stamp;}
    launcherUi.screenTileReach=std::max(launcherUi.screenTileReach,launcherUi.gridPages.perPage());
    auto found=launcherUi.screenTiles.find(entry.target);
    const auto face=entry.kind==AppKind::folder?launcherFolderFace():CLR_INVALID;
    if(found!=launcherUi.screenTiles.end()&&(found->second.item.name!=entry.name||found->second.item.kind!=entry.kind||found->second.face!=face)){
        DeleteObject(found->second.bitmap);
        launcherUi.screenTiles.erase(found);
        found=launcherUi.screenTiles.end();
    }
    if(found!=launcherUi.screenTiles.end()){found->second.used=++launcherUi.screenTileUse;return &found->second;}
    if(stamp.width<=0||stamp.height<=0)return nullptr;
    // No more than the pages around the one on screen are kept. The count goes by the largest page, that of
    // the launcher itself: with the smaller page of a folder, opening one threw away the page behind it.
    if(const size_t most=3*launcherUi.screenTileReach+24;launcherUi.screenTiles.size()>=most)trimScreenTiles(most-most/4);
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=stamp.width;info.bmiHeader.biHeight=-stamp.height;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits{};
    const auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    const bool painted=bitmap&&bits&&paintScreenIcons(static_cast<DWORD*>(bits),stamp.width,stamp.height,[&](HDC canvas,COLORREF){
        drawScreenContent(canvas,entry,{0,0,stamp.width,stamp.height},0);
    });
    if(!painted){
        if(bitmap)DeleteObject(bitmap);
        return nullptr;
    }
    const bool sharp=launcherUi.shelf.side(entry.target)>=launcher::SharpIcons::sideFor(stamp.icon);
    found=launcherUi.screenTiles.emplace(entry.target,ScreenTile{bitmap,static_cast<DWORD*>(bits),entry,++launcherUi.screenTileUse,face}).first;
    // The icons that are kept are too small for this size: a larger one replaces the picture when it is there.
    if(!sharp&&stamp.icon>DockImages::keptSide&&entry.kind==AppKind::application&&launcherUi.sharpAsked.insert(entry.target).second){
        launcherUi.sharpIcons.attach(bar,sharpIconsReady);
        static bool reported;
        if(!launcherUi.sharpIcons.ask(entry.target,stamp.icon)&&!std::exchange(reported,true))
            log(L"Launcher icons could not be loaded at their full size; keeping the smaller ones");
    }
    return &found->second;
}

// Lets go of the pictures that were asked for longest ago, so that `keep` stay.
void App::trimScreenTiles(size_t keep) {
    if(launcherUi.screenTiles.size()<=keep)return;
    std::vector<unsigned long long> uses;
    uses.reserve(launcherUi.screenTiles.size());
    for(const auto& [target,tile]:launcherUi.screenTiles)uses.push_back(tile.used);
    const auto oldestKept=uses.begin()+static_cast<std::ptrdiff_t>(uses.size()-keep);
    std::nth_element(uses.begin(),oldestKept,uses.end());
    const auto limit=*oldestKept;
    for(auto tile=launcherUi.screenTiles.begin();tile!=launcherUi.screenTiles.end();){
        if(tile->second.used>=limit){++tile;continue;}
        if(tile->second.bitmap)DeleteObject(tile->second.bitmap);
        launcherUi.sharpAsked.erase(tile->first); // Painted again, it asks again for its icon at the size drawn.
        tile=launcherUi.screenTiles.erase(tile);
    }
}

void App::clearScreenTiles() {
    for(auto& [target,tile]:launcherUi.screenTiles)if(tile.bitmap)DeleteObject(tile.bitmap);
    launcherUi.screenTiles.clear();
    launcherUi.screenTileReach=0;
    launcherUi.sharpAsked.clear();
    launcherUi.sharpIcons.cancel();
}

// Icons have arrived: the tiles that show them, and the folders that show them among the icons of others, are
// painted anew. A folder with none of them keeps its picture: painted again, it would lose the icons that have
// made way for others since, on a page that shows more icons than are kept.
void App::forgetScreenTiles(const std::vector<std::wstring>& targets) {
    const auto has=[&](const std::wstring& target){return std::find(targets.begin(),targets.end(),target)!=targets.end();};
    for(auto tile=launcherUi.screenTiles.begin();tile!=launcherUi.screenTiles.end();){
        bool stale=has(tile->first);
        if(!stale&&tile->second.item.kind==AppKind::folder){
            const auto group=launcherUi.gridFolderIcons.find(tile->first);
            stale=group==launcherUi.gridFolderIcons.end()||std::any_of(group->second.begin(),group->second.end(),has);
        }
        if(!stale){++tile;continue;}
        launcherUi.sharpAsked.erase(tile->first);
        DeleteObject(tile->second.bitmap);
        tile=launcherUi.screenTiles.erase(tile);
    }
    if(launcherScreen()&&launcherUi.gridViewport)SetTimer(bar,screenWarmTimer,screenWarmPause,nullptr);
}

// ---- The icons of the pages ----

int App::shelfTileSide() const { return std::clamp(launcherUi.gridPages.icon,16,DockImages::keptSide); }
// A folder shows up to nine icons on a tile of the size of an icon (drawLauncherIcon).
int App::shelfSmallSide() const { return std::clamp((launcherUi.gridPages.icon-2*(launcherUi.gridPages.icon/9)-2*(launcherUi.gridPages.icon/18))/3,8,DockImages::keptSide); }
// Room for the icons of four to five pages at the size of a tile: 3 MB at 100 %, 10 MB from 180 % on.
size_t App::shelfBudget() const { return shelfRoom*shelfTileSide()*shelfTileSide()*4; }

// What the items from `first` up to `last` show, and how large: their own icons, and those inside the folders.
std::vector<launcher::IconShelf::Want> App::shelfWants(size_t first,size_t last) const {
    std::vector<launcher::IconShelf::Want> wants;
    const int tileSide=shelfTileSide(),smallSide=shelfSmallSide();
    for(auto at=first;at<last&&at<launcherUi.gridMatches.size();++at){
        const auto& item=launcherUi.gridMatches[at];
        if(item.kind==AppKind::settings||item.kind==AppKind::plugin)continue; // They are drawn as symbols.
        if(item.kind!=AppKind::folder)wants.push_back({item.target,tileSide});
        else if(const auto group=launcherUi.gridFolderIcons.find(item.target);group!=launcherUi.gridFolderIcons.end())
            for(const auto& target:group->second)wants.push_back({target,smallSide});
    }
    return wants;
}

// Icons that the loaders have brought go from the 128 pixels of the app's own store to the size of a tile, and
// leave that store: the Dock has taken what it shows before this.
void App::shelveLauncherIcons(const std::vector<std::wstring>& targets) {
    std::vector<std::pair<std::wstring,launcher::IconShelf::Picture>> taken;
    // The Dock takes its pictures from the same store, when the message of their arrival is handled. One that
    // it still waits for stays there too, or a pinned app that is also on this page would stay without its icon.
    const auto dockWaits=[&](const std::wstring& target){
        return std::any_of(dockItems.begin(),dockItems.end(),[&](const auto& item){return equal(item.exe,target)&&!dockImages.find(item.exe);});
    };
    {
        std::lock_guard lock(index.mutex);
        for(const auto& target:targets){
            const auto found=index.images.find(target);
            if(found==index.images.end())continue;
            taken.emplace_back(target,found->second);
            if(dockWaits(target))continue;
            index.images.erase(found);
            std::erase(index.cachedOrder,target);
        }
    }
    const int side=shelfTileSide();
    const auto budget=shelfBudget();
    for(const auto& [target,picture]:taken)launcherUi.shelf.put(target,picture,side,budget);
}

// The queue of the loaders takes 96 icons, and a page of folders shows more. When icons have arrived, those of
// the page on screen that are still missing are asked for, each once (launcher::iconsToAsk).
void App::askGridImagesLeft() {
    if(!launcherScreen()||!launcherUi.gridViewport||appSearch||toolClosing)return;
    const auto wants=shelfWants(launcherUi.gridFirst,launcherUi.gridFirst+launcherUi.visibleGrid.size());
    std::lock_guard lock(index.mutex);
    if(index.pending.size()>=96)return;
    std::vector<std::wstring> wanted;
    wanted.reserve(wants.size());
    for(const auto& want:wants)
        if(launcherUi.shelf.side(want.target)<want.side&&!index.images.contains(want.target))wanted.push_back(want.target);
    const auto next=launcher::iconsToAsk(wanted,launcherUi.gridImagesAsked,96-index.pending.size(),[&](const std::wstring& target){
        return std::find(index.pending.begin(),index.pending.end(),target)!=index.pending.end();
    });
    if(next.empty())return;
    for(const auto& target:next)index.pending.push_back(target);
    index.work.notify_all();
}

// The launcher has been closed for a while. Its icons are packed, and those that the app keeps at 128 pixels
// join them, so that the app at rest is no heavier for a launcher that shows three pages of icons at once, and
// opened again it has all of them at once. A part of them at a time: the bar and the Dock do not wait for it.
void App::restLauncherIcons() {
    KillTimer(bar,launcherRestTimer);
    if(cfg.launcherStyle!=launcher::styleScreen){
        // The launcher in a window draws from the store of the app, as it always did.
        if(!tool||toolType!=Tool::apps){launcherUi.shelf.clear();launcherUi.shelfRest={};}
        return;
    }
    // Not while a window draws them. Its closing asks again (closeLauncherScreen).
    if(tool)return;
    std::unique_lock lock(index.mutex);
    // Not between the arrival of an icon and the Dock taking it, and not while more are on their way.
    if(index.imagesPosted||!index.arrived.empty()||!index.pending.empty()){
        // Loaders that never answer must not keep a timer running for good: the icons stay then, as they
        // always did, until the launcher has been closed once more.
        const bool again=++launcherUi.restTries<=launcherRestMost;
        lock.unlock();
        if(again)SetTimer(bar,launcherRestTimer,launcherRestDelay,nullptr);
        return;
    }
    std::unordered_set<std::wstring_view> own;
    for(const auto& item:index.menu)own.insert(item.target);
    const auto known=[&](const std::wstring& target){return own.contains(target);};
    // What a search and the Dock have shown besides the apps of the menu is let go, as it always was after the
    // launcher. While that has not been opened, only its own icons are here (loadLauncherAhead), and the others stay.
    if(launcherUi.opened){
        std::erase_if(index.images,[&](const auto& image){return !known(image.first);});
        std::erase_if(index.cachedOrder,[&](const auto& target){return !known(target);});
    }
    launcherUi.shelf.retain(known,launcherUi.shelfRest.first);
    std::vector<std::pair<std::wstring,launcher::IconShelf::Picture>> late;
    auto next=index.images.begin();
    while(launcherUi.shelfRest.side&&next!=index.images.end()&&late.size()<launcherRestPart){
        if(!known(next->first)){++next;continue;}
        auto image=index.images.extract(next++);
        std::erase(index.cachedOrder,image.key());
        late.emplace_back(std::move(image.key()),std::move(image.mapped()));
    }
    bool more=launcherUi.shelfRest.side&&std::any_of(next,index.images.end(),[&](const auto& image){return known(image.first);});
    if(!more&&launcherUi.opened){
        index.images.clear();
        index.cachedOrder.clear();
    }
    lock.unlock();
    for(const auto& [target,picture]:late)launcherUi.shelf.put(target,picture,launcherUi.shelfRest.side,launcherUi.shelfRest.budget);
    if(!more)more=!launcherUi.shelf.rest(launcherUi.shelfRest.first,launcherUi.shelfRest.budget,launcherRestPart);
    if(more)SetTimer(bar,launcherRestTimer,launcherRestStep,nullptr);
}

// The icons of the first page and of the one beside it, which the launcher asks for as soon as it opens
// (queueGridImages). They are found by the steps of an opening, in the members that it uses: no window is open that
// could read them, and they are left as the closing of a launcher leaves them.
std::vector<launcher::IconShelf::Want> App::firstScreenWants() {
    const auto type=std::exchange(toolType,Tool::apps);
    const bool covers=std::exchange(launcherUi.full,true);
    launcherUi.gridFilter=launcher::Filter::all;
    launcherUi.gridOrder=static_cast<launcher::Order>(cfg.launcherOrder);
    collectGridMatches({});
    launcherUi.gridPages=measureRootPages(launcherContent());
    launcherUi.shelfRest={shelfWants(0,launcherUi.gridPages.perPage()),shelfTileSide(),shelfBudget()};
    auto wants=shelfWants(0,2*launcherUi.gridPages.perPage());
    launcherUi.gridMatches.clear();launcherUi.gridSections.clear();launcherUi.gridFolderIcons.clear();
    launcherUi.gridPages={};
    launcherUi.full=covers;
    toolType=type;
    return wants;
}

// Before the launcher has been opened. The catalog brings the first icons of the menu; those that the launcher asks
// for beyond them follow here, behind everything else that the loaders have to do. They go where the icons of a closed
// launcher are (restLauncherIcons), so the app at rest does not hold them at 128 pixels.
void App::loadLauncherAhead() {
    KillTimer(bar,launcherAheadTimer);
    // The launcher in a window draws from the store of the app, which stays as it is.
    if(launcherUi.ahead.over()||safe||exiting||cfg.launcherStyle!=launcher::styleScreen)return;
    if(tool){launcherUi.ahead.forget();return;} // Its closing goes on with this.
    bool arriving;
    size_t waiting,reading,there;
    {
        std::lock_guard lock(index.mutex);
        if(!index.ready)return; // appsReady goes on with this.
        arriving=index.imagesPosted||!index.arrived.empty();
        waiting=index.pending.size();
        reading=index.loading.size();
        there=index.images.size();
    }
    launcherUi.ahead.look(waiting+reading+(arriving?1:0),there);
    if(launcherUi.ahead.over()){
        if(dataProfile()==DataProfile::development)
            log(L"Launcher icons ahead: "+std::to_wstring(launcherUi.ahead.asked())+L" asked for after those of the start");
        if(launcherUi.shelfRest.side){launcherUi.restTries=0;restLauncherIcons();}
        return;
    }
    if(!waiting){
        if(!launcherUi.ahead.planned())launcherUi.ahead.plan(firstScreenWants(),shelfRoom);
        if(!arriving&&there>=launcherRestPart){launcherUi.restTries=0;restLauncherIcons();}
        std::lock_guard lock(index.mutex);
        const auto has=[&](const launcher::IconShelf::Want& want){
            return launcherUi.shelf.side(want.target)>=want.side||index.images.contains(want.target)||
                std::find(index.loading.begin(),index.loading.end(),want.target)!=index.loading.end();
        };
        if(reading<launcherAheadMost)
            for(auto& target:launcherUi.ahead.next(launcherAheadMost-reading,has))index.pending.push_back(std::move(target));
        index.work.notify_all();
    }
    SetTimer(bar,launcherAheadTimer,launcherAheadStep,nullptr);
}

// Icons at the size of the pages have been loaded. Each takes the place of the smaller one on the shelf, and is
// there when the launcher opens again.
void App::showSharpIcons() {
    auto loaded=launcherUi.sharpIcons.take();
    if(!launcherScreen()||!launcherUi.gridViewport)return;
    std::vector<std::wstring> sharper;
    for(auto& icon:loaded){
        // Compared with the size as the loader counts it: above its largest, an icon comes at the largest.
        if(!icon.image.pixels||icon.side!=launcher::SharpIcons::sideFor(launcherUi.gridPages.icon))continue;
        launcherUi.shelf.put(icon.target,std::make_shared<const DockImages::Image>(std::move(icon.image)),icon.side,shelfBudget());
        sharper.push_back(icon.target);
    }
    if(!sharper.empty())showGridImages(sharper);
}

// The pages beside the one on screen get the pictures of their tiles while nothing else happens, so that the
// first turn to them starts at once. A few tiles for each tick of the timer, which stops when all are there.
void App::warmScreenTiles() {
    constexpr int budget=screenWarmPause/2; // Milliseconds for one tick: half of the time stays free for input.
    const bool wanted=launcherScreen()&&launcherUi.gridViewport&&!toolClosing&&!appSearch&&!launcherUi.gridMatches.empty();
    if(!wanted){KillTimer(bar,screenWarmTimer);return;}
    if(launcherUi.started||screenMoving()||launcherUi.screenPress.held)return; // Later: now every millisecond belongs to the movement.
    const auto since=std::chrono::steady_clock::now();
    if(launcherUi.gridTooltip&&!launcherUi.gridButtons.empty()){
        screenTileTooltips.sync(launcherUi.gridTooltip,launcherUi.gridViewport);
        while(screenTileTooltips.nextSlot<launcherUi.gridButtons.size()){
            const auto tile=launcherUi.gridButtons[screenTileTooltips.nextSlot++];
            if(!screenTileTooltips.has(tile))screenTileTooltips.registerTile(launcherUi.gridTooltip,launcherUi.gridViewport,tile);
            const std::chrono::duration<double,std::milli> spent=std::chrono::steady_clock::now()-since;
            if(spent.count()>=budget)return;
        }
        screenTileTooltips.settled=true;
    }
    for(const int sheet:{launcherUi.gridOffset,launcherUi.gridOffset+1,launcherUi.gridOffset-1}){
        if(sheet<0||sheet>=launcherUi.gridPages.pages())continue;
        for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item){
            if(launcherUi.screenTiles.contains(launcherUi.gridMatches[item].target))continue;
            if(!screenTile(launcherUi.gridMatches[item])){KillTimer(bar,screenWarmTimer);return;} // They cannot be made; the tiles are drawn directly.
            const std::chrono::duration<double,std::milli> spent=std::chrono::steady_clock::now()-since;
            if(spent.count()>=budget)return;
        }
    }
    KillTimer(bar,screenWarmTimer);
}

// Copies the pictures of the tiles of a page into a picture with transparency. origin: where the grid starts in
// it. over: the picture already shows something, which stays where a tile lets it through.
bool App::paintScreenTiles(DWORD* pixels,int wide,int tall,int sheet,POINT origin,bool over) {
    const int tileWidth=launcherUi.gridPages.tileWidth,tileHeight=launcherUi.gridPages.tileHeight;
    for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item){
        const auto* tile=screenTile(launcherUi.gridMatches[item]);
        if(!tile)return false;
        const auto bounds=launcherUi.gridPages.bounds(item);
        const int left=bounds.left+origin.x,top=bounds.top+origin.y;
        const int x0=std::max(0,left),x1=std::min(wide,left+tileWidth),y0=std::max(0,top),y1=std::min(tall,top+tileHeight);
        if(x1<=x0)continue;
        for(int y=y0;y<y1;++y){
            const DWORD* from=tile->pixels+static_cast<size_t>(y-top)*tileWidth+(x0-left);
            DWORD* to=pixels+static_cast<size_t>(y)*wide+x0;
            if(!over){std::memcpy(to,from,static_cast<size_t>(x1-x0)*sizeof(DWORD));continue;}
            for(int x=x0;x<x1;++x,++from,++to){
                const DWORD alpha=*from>>24;
                if(alpha==255){*to=*from;continue;}
                if(!alpha)continue;
                // Both are premultiplied: what is below keeps the share that the tile leaves.
                const DWORD keep=255-alpha;
                DWORD low=(*to&0x00FF00FF)*keep+0x00800080,high=((*to>>8)&0x00FF00FF)*keep+0x00800080;
                low=((low+((low>>8)&0x00FF00FF))>>8)&0x00FF00FF;
                high=(high+((high>>8)&0x00FF00FF))&0xFF00FF00;
                *to=*from+(low|high);
            }
        }
    }
    return true;
}

// Paints the tiles of a page, and nothing else, into a picture as large as the grid.
ui::MotionStage::Paint App::screenPagePaint(int sheet) {
    return [this,sheet](HDC,DWORD* pixels,int wide,int tall){
        std::fill_n(pixels,static_cast<size_t>(wide)*tall,DWORD{0});
        if(paintScreenTiles(pixels,wide,tall,sheet,{0,0},false))return true;
        return paintScreenIcons(pixels,wide,tall,[&](HDC dc,COLORREF){
            for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item)
                drawScreenContent(dc,launcherUi.gridMatches[item],launcherUi.gridPages.bounds(item),0);
        });
    };
}

// A picture of what the launcher shows between its field and its dots: a page of the root, or the card of the
// open folder with its page. Nothing while a search has put both away.
std::optional<ScreenPicture> App::screenPicture(int sheet) {
    if(appSearch||!launcherUi.gridViewport)return std::nullopt;
    if(launcherUi.gridFolders.empty()){
        if(launcherUi.gridMatches.empty())return std::nullopt;
        return ScreenPicture{launcherUi.gridPages.grid,screenPagePaint(sheet)};
    }
    return ScreenPicture{launcherUi.screenFolder.card,[this,sheet](HDC,DWORD* pixels,int wide,int tall){
        const auto card=launcherUi.screenFolder.card;
        const POINT origin{launcherUi.gridPages.grid.left-card.left,launcherUi.gridPages.grid.top-card.top};
        const auto paint=[&](bool tiles){
            return paintScreenIcons(pixels,wide,tall,[&](HDC dc,COLORREF){
                const auto colors=palette();
                const auto moved=[&](RECT box){OffsetRect(&box,-card.left,-card.top);return box;};
                ui::card(dc,{0,0,wide,tall},lp(ui::panelRadius),launcherBackground(),launcherEdge());
                ui::label(dc,launcherUi.gridFolders.back().item.name,moved(launcherUi.screenFolder.title),launcherFont(bold),colors.text,
                    DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
                auto back=moved(launcherUi.screenFolder.back);
                const int glyph=lp(17);
                ui::icon(dc,Glyph::back,symbolAt(back.left+(width(back)-glyph)/2,back.top+(height(back)-glyph)/2,glyph),colors.text);
                if(launcherUi.screenDots.shown()&&!launcherUi.screenDots.text)for(int at=0;at<launcherUi.screenDots.count;++at){
                    const auto box=moved(launcherUi.screenDots.box(at));
                    const int size=lp(launcher::dotSize);
                    const int left=box.left+(width(box)-size)/2,top=box.top+(height(box)-size)/2;
                    ui::card(dc,{left,top,left+size,top+size},size/2,at==sheet?colors.text:
                        launcher::backdropDot(launcherBackground(),colors.text,.4));
                }
                if(tiles)for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item){
                    auto bounds=launcherUi.gridPages.bounds(item);
                    OffsetRect(&bounds,origin.x,origin.y);
                    drawScreenContent(dc,launcherUi.gridMatches[item],bounds,0);
                }
            });
        };
        // The card first, then the pictures of the tiles on it; all of it drawn here where those cannot be made.
        return (paint(false)&&paintScreenTiles(pixels,wide,tall,sheet,origin,true))||paint(true);
    }};
}

bool App::openScreenStage() {
    if(!tool||!IsWindowVisible(tool)||!gridMotionEnabled())return false;
    if(launcherUi.screenStage.active())return true;
    if(launcherUi.screenStage.open(tool,toolFinal))return true;
    static bool reported;
    if(!std::exchange(reported,true))log(L"Launcher motion stage unavailable; changing directly");
    return false;
}

// ---- Pages that slide ----

// Every page of the strip has its picture; a page that left the strip gives its picture up.
bool App::syncPageSlide() {
    auto& slide=launcherUi.pageSlide;
    for(auto layer=slide.layers.begin();layer!=slide.layers.end();){
        if(slide.strip.slotOf(layer->first)>=0){++layer;continue;}
        launcherUi.screenStage.remove(layer->second);
        layer=slide.layers.erase(layer);
    }
    for(const int sheet:slide.strip.pages){
        if(std::any_of(slide.layers.begin(),slide.layers.end(),[sheet](const auto& layer){return layer.first==sheet;}))continue;
        const auto picture=screenPicture(sheet);
        // In a folder only its tiles move, inside the card.
        const auto area=launcherUi.gridPages.grid;
        const int layer=!picture?-1:launcherUi.screenStage.add(width(area),height(area),screenPagePaint(sheet));
        if(layer<0)return false;
        if(!launcherUi.gridFolders.empty()&&!launcherUi.screenStage.clip(layer,area))return false;
        slide.layers.emplace_back(sheet,layer);
    }
    return true;
}

bool App::placePageSlide() {
    const auto area=launcherUi.gridPages.grid;
    // The pages of the root pass across the whole screen; those of a folder across its card.
    const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(area);
    for(const auto& [sheet,layer]:launcherUi.pageSlide.layers){
        const int slot=launcherUi.pageSlide.strip.slotOf(sheet);
        if(slot<0)continue;
        ui::MotionStage::Pose pose;
        pose.x=area.left+(slot-launcherUi.pageSlide.strip.at.position)*pitch;
        pose.y=area.top;
        if(!launcherUi.screenStage.place(layer,pose))return false;
    }
    return true;
}

// Starts the slide to a page, or turns one that is on its way. False where the pictures cannot be shown: the
// caller then shows the page at once.
bool App::slideGridPages(int sheet) {
    if(appSearch||toolClosing||launcherUi.started||launcherUi.gridMatches.empty())return false;
    endScreenSwap(true);
    if(!openScreenStage())return false;
    auto& slide=launcherUi.pageSlide;
    if(!slide.active){
        slide.strip.rest(launcherUi.gridOffset);
        slide.clock.start(std::chrono::steady_clock::now());
        slide.active=true;
    }
    slide.strip.aim(sheet);
    if(!syncPageSlide()||!placePageSlide()||!launcherUi.screenStage.commit()){endPageSlide();return false;}
    launcherUi.gridBlank=true;
    scheduleFrame();
    if(!frameArmed){endPageSlide();return false;}
    return true;
}

// The real tiles take their look back, and then the pictures above them go.
void App::endPageSlide() {
    if(!launcherUi.pageSlide.active)return;
    launcherUi.pageSlide={};
    launcherUi.gridBlank=false;
    if(launcherUi.gridViewport)RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    GdiFlush();
    if(!launcherUi.screenSwap.active)launcherUi.screenStage.close();
}

// A hand takes the pages: the ones beside the page on screen get their pictures.
void App::holdGridPages() {
    if(!gridMotionEnabled()||!openScreenStage())return; // Without motion the release alone decides.
    endScreenSwap(true);
    auto& slide=launcherUi.pageSlide;
    // Pages that the wheel or a key had sent on their way while the button was down give their pictures back
    // first: forgotten here, they would stay on the stage under the hand.
    for(const auto& [sheet,layer]:slide.layers)launcherUi.screenStage.remove(layer);
    slide.layers.clear();
    slide.strip.rest(launcherUi.gridOffset);
    slide.strip.surround(launcherUi.gridPages.pages());
    slide.active=true;
    if(!syncPageSlide()||!placePageSlide()||!launcherUi.screenStage.commit()){endPageSlide();return;}
    launcherUi.gridBlank=true;
    RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

void App::dragGridPages(int moved) {
    auto& slide=launcherUi.pageSlide;
    if(!slide.active||slide.strip.empty())return;
    const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(launcherUi.gridPages.grid);
    const double at=launcher::dragPosition(launcherUi.screenPress.origin,moved,pitch,launcherUi.gridPages.pages());
    // The strip holds pages that follow one another, so its first page gives the place of all.
    slide.strip.at.rest(at-slide.strip.pages.front());
    const int closest=slide.strip.nearest();
    if(closest==0||closest==static_cast<int>(slide.strip.pages.size())-1){
        slide.strip.surround(launcherUi.gridPages.pages());
        if(!syncPageSlide()){endPageSlide();return;}
    }
    if(!placePageSlide()||!launcherUi.screenStage.commit())endPageSlide();
}

void App::releaseGridPages(int moved,double speed) {
    const int sheets=launcherUi.gridPages.pages();
    const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(launcherUi.gridPages.grid);
    auto& slide=launcherUi.pageSlide;
    if(!slide.active||slide.strip.empty()){
        // No pictures followed the hand: a clear pull turns one page.
        const int clear=lp(60);
        endPageSlide();
        if(std::abs(moved)>=clear)turnGridPage(launcherUi.gridOffset+(moved<0?1:-1),false);
        return;
    }
    const double at=slide.strip.pages.front()+slide.strip.at.position;
    // Towards later pages, in DIP for each millisecond: the same push counts the same on every screen.
    const double forward=-speed*96./std::max<UINT>(1,launcherScale());
    const int target=launcher::releasePage(at,forward,sheets);
    if(slide.strip.slotOf(target)<0){slide.strip.surround(sheets);if(!syncPageSlide()){endPageSlide();showGridPage(target);return;}}
    slide.strip.target=std::max(0,slide.strip.slotOf(target));
    slide.strip.at.release(slide.strip.at.position,launcher::releaseSpeed(slide.strip.at.position,slide.strip.target,
        -speed/std::max(1.,pitch),ui::motion::pageRate));
    slide.clock.start(std::chrono::steady_clock::now());
    showGridPage(target);
    RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    scheduleFrame();
    if(!frameArmed)endPageSlide();
}

// ---- One content that makes way for another: a folder that opens or closes, the launcher that arrives ----

// The items of a row of the page that is shown, as places in gridMatches: the first, and the one after the last.
std::pair<size_t,size_t> App::screenRowItems(int row) const {
    const auto end=std::min(launcherUi.gridPages.last(launcherUi.gridOffset),launcherUi.gridMatches.size());
    const auto first=launcherUi.gridPages.first(launcherUi.gridOffset)+static_cast<size_t>(row)*launcherUi.gridPages.columns;
    return {std::min(first,end),std::min(first+launcherUi.gridPages.columns,end)};
}

// The picture of such a row, not to be seen until it is placed. -1 where it cannot be made.
int App::addScreenRow(int row,const RECT& area) {
    const int sheet=launcherUi.gridOffset,up=row*launcherUi.gridPages.cellHeight;
    return launcherUi.screenStage.add(width(area),height(area),[this,sheet,row,up](HDC,DWORD* pixels,int wide,int high){
        std::fill_n(pixels,static_cast<size_t>(wide)*high,DWORD{0});
        if(paintScreenTiles(pixels,wide,high,sheet,{0,-up},false))return true;
        return paintScreenIcons(pixels,wide,high,[&](HDC dc,COLORREF){
            const auto [first,end]=screenRowItems(row);
            for(auto item=first;item<end;++item){
                auto bounds=launcherUi.gridPages.bounds(item);
                OffsetRect(&bounds,0,-up);
                drawScreenContent(dc,launcherUi.gridMatches[item],bounds,0);
            }
        });
    },{static_cast<double>(area.left),static_cast<double>(area.top+launcherUi.screenSwap.lift),1,1,0});
}

// The page that is about to arrive, a picture for each row. False where one of them cannot be made.
bool App::addScreenRows() {
    auto& rows=launcherUi.screenSwap.rows;
    for(int row=0;;++row){
        const auto [first,end]=screenRowItems(row);
        if(first==end)return !rows.empty();
        RECT area=launcherUi.gridPages.grid;
        area.top+=row*launcherUi.gridPages.cellHeight;area.bottom=area.top+launcherUi.gridPages.cellHeight;
        const int layer=addScreenRow(row,area);
        if(layer<0)return false;
        rows.push_back({layer,area});
    }
}

// The picture behind the launcher arrived while the rows are on their way. The tile of a folder takes its colour
// from it, so the rows that have one are painted again; the next frame puts them where they were.
void App::recolorScreenRows() {
    auto& rows=launcherUi.screenSwap.rows;
    if(!launcherUi.screenSwap.active||launcherUi.screenSwap.whole)return;
    for(size_t row=0;row<rows.size();++row){
        const auto [first,end]=screenRowItems(static_cast<int>(row));
        const auto folder=[](const AppItem& item){return item.kind==AppKind::folder;};
        if(std::none_of(launcherUi.gridMatches.begin()+static_cast<ptrdiff_t>(first),launcherUi.gridMatches.begin()+static_cast<ptrdiff_t>(end),folder))continue;
        const int layer=addScreenRow(static_cast<int>(row),rows[row].area);
        if(layer<0)continue; // It keeps the colour of the theme until it has arrived.
        launcherUi.screenStage.remove(rows[row].layer);
        rows[row].layer=layer;
    }
}

// Before the change: keeps a picture of what is there, and hides the real content until the movement ends.
bool App::leaveScreenContent(bool keep) {
    if(!launcherScreen())return false;
    endPageSlide();
    endScreenSwap(false);
    if(!openScreenStage())return false;
    launcherUi.screenSwap={};
    if(!keep){launcherUi.screenSwap.prepared=true;return true;}
    if(const auto picture=screenPicture(launcherUi.gridOffset)){
        launcherUi.screenSwap.outArea=picture->area;
        launcherUi.screenSwap.out=launcherUi.screenStage.add(width(picture->area),height(picture->area),picture->paint,
            {static_cast<double>(picture->area.left),static_cast<double>(picture->area.top)});
        if(launcherUi.screenSwap.out<0){launcherUi.screenStage.close();return false;}
    }
    launcherUi.screenSwap.prepared=true;
    return true;
}

// After the change: the picture of the new content arrives while the old one leaves. A scale other than 1 is
// where the old one ends and where the new one starts; focus is the point that stays in place.
void App::enterScreenContent(double outScale,double inScale,std::optional<POINT> focus,int duration,bool arrive) {
    if(!launcherUi.screenSwap.prepared)return;
    auto& swap=launcherUi.screenSwap;
    // What comes up from below does so row by row.
    if(arrive&&swap.lift&&!appSearch&&launcherUi.gridFolders.empty()&&!launcherUi.gridMatches.empty()){
        if(!addScreenRows()){endScreenSwap(true);return;}
    }else if(const auto picture=arrive?screenPicture(launcherUi.gridOffset):std::nullopt){
        swap.inArea=picture->area;
        ui::MotionStage::Pose start{static_cast<double>(picture->area.left),static_cast<double>(picture->area.top)};
        start.opacity=0;
        swap.in=launcherUi.screenStage.add(width(picture->area),height(picture->area),picture->paint,start);
    }
    if(swap.in<0&&swap.out<0&&swap.rows.empty()){endScreenSwap(true);return;}
    swap.outScale=outScale;swap.inScale=inScale;
    RECT whole{};GetClientRect(tool,&whole);
    swap.focus=focus.value_or(POINT{width(whole)/2,height(whole)/2});
    swap.duration=std::max(1,duration);
    swap.clock.start(std::chrono::steady_clock::now());
    swap.prepared=false;
    swap.active=true;
    launcherUi.screenVeil=true;
    if(!placeScreenSwap(0)||!launcherUi.screenStage.commit()){endScreenSwap(true);return;}
    // Underneath, the new content is in place and shows nothing yet. During root arrival only the tiles in
    // gridViewport are hidden by screenVeil; the search field, backdrop and dots on tool stay unchanged.
    const bool onlyViewport=launcherUi.gridFolders.empty()&&!appSearch&&swap.lift&&!swap.whole&&launcherUi.gridViewport!=nullptr;
    bool blanked=false;
    if(onlyViewport&&IsWindowVisible(launcherUi.gridViewport)){
        RECT area{};
        if(GetClientRect(launcherUi.gridViewport,&area)&&!IsRectEmpty(&area)){
            if(const auto dc=GetDCEx(launcherUi.gridViewport,nullptr,DCX_CACHE|DCX_CLIPSIBLINGS)){
                paintLauncherUnder(dc,launcherUi.gridViewport,area);
                blanked=RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_VALIDATE|RDW_NOERASE|RDW_ALLCHILDREN)!=FALSE;
                ReleaseDC(launcherUi.gridViewport,dc);
            }
        }
    }
    if(!blanked)
        RedrawWindow(onlyViewport?launcherUi.gridViewport:tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    scheduleFrame();
    if(!frameArmed)endScreenSwap(true);
}

bool App::placeScreenSwap(double progress) {
    auto& swap=launcherUi.screenSwap;
    const double moved=ui::motion::settle(progress),shown=ui::ease(std::min(1.,progress*1.7));
    const auto pose=[&](const RECT& area,double scale,double opacity){
        ui::MotionStage::Pose pose{static_cast<double>(area.left),static_cast<double>(area.top),scale,scale,opacity};
        pose.anchorX=std::clamp(static_cast<double>(swap.focus.x-area.left)/std::max(1,static_cast<int>(width(area))),0.,1.);
        pose.anchorY=std::clamp(static_cast<double>(swap.focus.y-area.top)/std::max(1,static_cast<int>(height(area))),0.,1.);
        return pose;
    };
    if(swap.out>=0&&!launcherUi.screenStage.place(swap.out,pose(swap.outArea,std::lerp(1.,swap.outScale,moved),1-shown)))return false;
    if(swap.in>=0&&!launcherUi.screenStage.place(swap.in,pose(swap.inArea,std::lerp(swap.inScale,1.,moved),shown)))return false;
    const int count=static_cast<int>(swap.rows.size());
    for(int row=0;row<count;++row){
        auto& it=swap.rows[static_cast<size_t>(row)];
        if(swap.leaving){
            // Down as it came up: slowly at first, and it is gone before it has gone far.
            it.lift=it.liftFrom+swap.lift*progress*progress;
            it.shown=it.shownFrom*(1-shown);
        }else if(swap.turned){
            it.lift=it.liftFrom*(1-moved);
            it.shown=std::lerp(it.shownFrom,1.,shown);
        }else{
            const double own=ui::motion::rowProgress(progress,row,count,static_cast<double>(ui::motion::showRow)/swap.duration);
            it.lift=swap.lift*(1-ui::ease(own));
            it.shown=ui::ease(std::min(1.,own*1.8));
        }
        if(!launcherUi.screenStage.place(it.layer,{static_cast<double>(it.area.left),it.area.top+it.lift,1,1,it.shown}))return false;
    }
    return true;
}

void App::endScreenSwap(bool repaint) {
    const bool was=launcherUi.screenSwap.active||launcherUi.screenSwap.prepared||launcherUi.screenVeil;
    const bool onlyViewport=launcherUi.gridFolders.empty()&&!appSearch&&launcherUi.screenSwap.lift&&!launcherUi.screenSwap.whole&&launcherUi.gridViewport!=nullptr;
    launcherUi.screenSwap={};
    launcherUi.screenVeil=false;
    if(!was)return;
    if(repaint&&tool){
        if(onlyViewport&&!launcherUi.visibleGrid.empty()&&IsWindowVisible(launcherUi.gridViewport)){
            InvalidateRect(launcherUi.gridViewport,nullptr,FALSE);
            paintGridPage();
            if(GetUpdateRect(launcherUi.gridViewport,nullptr,FALSE))
                RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        }else{
            RedrawWindow(onlyViewport?launcherUi.gridViewport:tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        }
        GdiFlush();
        if(!toolClosing)traceSettled(tool,launcherUi.visibleGrid.size());
    }
    if(!launcherUi.pageSlide.active)launcherUi.screenStage.close();
}

bool App::screenMoving() const {
    return (launcherUi.pageSlide.active&&!launcherUi.screenPress.dragging)||launcherUi.screenSwap.active||launcherUi.backdropFadeStarted.has_value();
}

void App::animateScreenMotion() {
    const auto now=std::chrono::steady_clock::now();
    const double speed=motionSpeed*cfg.launcherSpeed/100.;
    if(launcherUi.backdropFadeStarted){
        const std::chrono::duration<double,std::milli> age=now-*launcherUi.backdropFadeStarted;
        const double progress=age.count()*speed/ui::motion::open;
        if(progress>=1||!launcherUi.backdropFade.show(1-ui::ease(progress))){launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();}
    }
    if(launcherUi.screenSwap.active){
        const double progress=launcherUi.screenSwap.clock.age(now)*speed/launcherUi.screenSwap.duration;
        // The launcher that closes is destroyed by its own fade, which ends at the same time.
        if(progress>=1)endScreenSwap(!toolClosing);
        else if(!placeScreenSwap(progress)||!launcherUi.screenStage.commit())endScreenSwap(true);
    }
    if(launcherUi.pageSlide.active&&!launcherUi.screenPress.dragging){
        auto& slide=launcherUi.pageSlide;
        slide.strip.at.advance(slide.strip.target,slide.clock.step(now)*speed,ui::motion::pageRate,slideWithin);
        if(!slide.strip.moving()||!placePageSlide()||!launcherUi.screenStage.commit())endPageSlide();
    }
}

// Everything takes its final look at once: no further frame can be asked for, or what moved is about to change.
void App::stopScreenMotion(bool repaint) {
    if(launcherUi.screenPress.dragging)takeScreenPress(); // The pages that the hand held are put away here.
    launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();
    if(launcherUi.pageSlide.active){
        launcherUi.pageSlide={};
        launcherUi.gridBlank=false;
        if(repaint&&launcherUi.gridViewport)RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    }
    endScreenSwap(repaint);
    launcherUi.gridBlank=false;
    launcherUi.screenStage.close();
}

// The launcher arrives: the rows of its page come up from below, one after the other, while the window fades in
// around them. When it leaves, the page sinks and nothing takes its place.
void App::startScreenShow() {
    const bool tracing=dataProfile()==DataProfile::development&&!toolClosing&&tool!=nullptr;
    const auto stageStart=tracing?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
    auto& swap=launcherUi.screenSwap;
    const int lift=lp(toolClosing?ui::motion::showSink:ui::motion::showRise);
    const int duration=toolClosing?ui::motion::stageOut:ui::motion::show;
    if(swap.active&&!swap.rows.empty()){
        // Closed while it arrives, or asked for again while it leaves: it turns round where it is.
        for(auto& row:swap.rows){row.liftFrom=row.lift;row.shownFrom=row.shown;}
        swap.leaving=toolClosing;swap.turned=true;
        swap.lift=lift;swap.duration=duration;
        swap.clock.start(std::chrono::steady_clock::now());
        return;
    }
    stopScreenMotion(false);
    if(!leaveScreenContent(toolClosing)){
        if(tracing)traceStage(tool,0,launcherUi.visibleGrid.size(),launcherUi.screenVeil,
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-stageStart).count());
        return;
    }
    swap.lift=lift;swap.leaving=toolClosing;
    if(swap.out>=0){
        swap.rows.push_back({std::exchange(swap.out,-1),swap.outArea,0,1,0,1});
        swap.whole=true;
    }
    enterScreenContent(1,1,std::nullopt,duration,!toolClosing);
    if(tracing)traceStage(tool,swap.rows.size(),launcherUi.visibleGrid.size(),launcherUi.screenVeil,
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-stageStart).count());
}

// ---- Input ----

// Seen before a message reaches its window. A key, a click or the wheel while the launcher still arrives ends
// the arrival at once, and is then handled as on a launcher that is there.
bool App::handleScreenInput(const MSG& msg) {
    if(!launcherScreen()||!tool||(msg.hwnd!=tool&&!IsChild(tool,msg.hwnd)))return false;
    if(launcherUi.started&&!toolClosing)switch(msg.message){
    case WM_KEYDOWN:case WM_SYSKEYDOWN:case WM_CHAR:case WM_IME_STARTCOMPOSITION:case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:case WM_MBUTTONDOWN:case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:
        finishLauncherMotion();
        break;
    }
    return handleScreenMouse(msg);
}

// A notch of the wheel is a page, down or to the right for the next one. A stroke on a touchpad is one page
// however many parts it sends (launcher::WheelPager).
bool App::turnScreenWheel(const MSG& msg) {
    if(!launcherUi.gridViewport||toolClosing||(msg.hwnd!=tool&&!IsChild(tool,msg.hwnd)))return false;
    if(appSearch)return false; // The list of results scrolls by itself.
    const int delta=GET_WHEEL_DELTA_WPARAM(msg.wParam);
    const int sheets=launcherUi.gridWheel.feed(msg.message==WM_MOUSEHWHEEL?delta:-delta,msg.time);
    if(sheets)turnGridPage(launcherUi.gridOffset+sheets,true);
    return true;
}

void App::pressGridDot(int at) {
    if(toolClosing||at<0||at>=launcherUi.screenDots.boxes())return;
    if(!launcherUi.screenDots.text){turnGridPage(at,true);return;}
    // The number stands for all pages: its left half goes back, its right half on.
    POINT pointer{};
    RECT box{};
    const bool left=at<static_cast<int>(launcherUi.gridDots.size())&&GetCursorPos(&pointer)&&GetWindowRect(launcherUi.gridDots[at],&box)&&
        PtInRect(&box,pointer)&&pointer.x<(box.left+box.right)/2;
    turnGridPage(launcherUi.gridOffset+(left?-1:1),true);
}

// The window is about to go: nothing of the launcher on the whole screen outlives it.
void App::closeLauncherScreen() {
    if(tool)traceClose(tool);
    stopScreenMotion(false);
    releaseBackdrop();
    clearScreenTiles();
    screenTileTooltips.clearAndUnregister(launcherUi.gridTooltip,launcherUi.gridViewport);
    launcherUi.sharpIcons.take();
    KillTimer(bar,screenWarmTimer);
    if(launcherUi.screenLabel.face)DeleteObject(launcherUi.screenLabel.face);
    launcherUi.screenLabel={};
    launcherUi.screenTileStamp={};
    if(tool)RemovePropW(tool,launcherNonRude);
    launcherUi.gridDots.clear();
    launcherUi.screenPress={};
    launcherUi.screenPressDropped=launcherUi.screenMenuDropped=false;
    launcherUi.gridImagesAsked.clear();
    // A launcher that is opened again soon finds everything as it was.
    launcherUi.restTries=0;
    if(launcherUi.full||launcherUi.shelf.count())SetTimer(bar,launcherRestTimer,launcherRestDelay,nullptr);
    launcherUi.gridWheel.reset();
    launcherUi.screenKeep=SIZE_MAX;
    launcherUi.gridPages={};launcherUi.screenFolder={};launcherUi.screenDots={};
    launcherUi.full=false;
}
}
