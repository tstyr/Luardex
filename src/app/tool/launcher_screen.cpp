#include "app/app.h"
#include "app/accessibility.h"
#include "app/tool/launcher_initials.h"
#include "app/tool/launcher_screen_shared.h"
#include "app/tool/launcher_tiles.h"
#include "app/tool/launcher_trace.h"

// The launcher that covers the screen (Config::launcherStyle 0). It shares the window, the search and the
// items with the launcher in a window (app_grid.cpp); here are its layout and its pages. The rest is beside it, in
// launcher_screen_draw.cpp, _input.cpp, _motion.cpp, _backdrop.cpp and _icons.cpp.
namespace dx {
namespace {
bool sameChildBounds(HWND parent,HWND control,RECT wanted,bool show) {
    const bool shown=(GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;
    if(!show)return !shown;
    if(!shown)return false;
    RECT placed{};
    if(!GetWindowRect(control,&placed))return false;
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&placed),2);
    return EqualRect(&placed,&wanted)!=FALSE;
}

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
