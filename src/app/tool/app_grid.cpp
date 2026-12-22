#include "app/app.h"

namespace dx {
namespace {
constexpr int listHeight=50, gridHeight=96;
constexpr std::array filters{L"すべて", L"フォルダ", L"お気に入り", L"最近使用"};
constexpr std::array orders{L"名前順", L"最近使用順", L"お気に入り順"};
constexpr wchar_t backTip[]=L"上のフォルダーへ", clearTip[]=L"検索を消去", optionsTip[]=L"並べ替えと絞り込み";
constexpr wchar_t listTip[]=L"リスト表示に切り替え", gridTip[]=L"グリッド表示に切り替え";

bool sameTarget(const AppItem& item,std::wstring_view target) { return equal(item.target,target); }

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
    const int inset=app.p(4),track=std::max(0L,area.bottom-inset*2),minimum=app.p(32);
    const auto thumb=app.gridLayout.thumb(track,minimum,app.gridOffset);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        const auto& c=app.palette();
        const auto background=app.launcherBackground();
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            ui::fill(output,area,background);
            const int thickness=app.p(app.gridScrollHover||app.gridThumbGrab>=0?8:6);
            const int left=(area.right-thickness)/2,top=inset+thumb.top;
            ui::card(output,{left,top,left+thickness,top+thumb.length},thickness/2,app.gridThumbGrab>=0?c.accent:
                ui::mix(background,c.quiet,app.gridScrollHover?.82:.55));
        });
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
        const int y=GET_Y_LPARAM(l)-inset;
        app.gridThumbGrab=y>=thumb.top&&y<thumb.top+thumb.length?y-thumb.top:thumb.length/2;
        SetCapture(hwnd);
        app.scrollGrid(app.gridLayout.offsetAt(y-app.gridThumbGrab,track,minimum),false);
        InvalidateRect(hwnd,nullptr,FALSE);return 0;
    }
    case WM_MOUSEMOVE:{
        if(app.gridThumbGrab>=0)
            app.scrollGrid(app.gridLayout.offsetAt(GET_Y_LPARAM(l)-inset-app.gridThumbGrab,track,minimum),false);
        else if(!app.gridScrollHover){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};TrackMouseEvent(&tracking);
            app.gridScrollHover=true;InvalidateRect(hwnd,nullptr,FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:app.gridScrollHover=false;InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_LBUTTONUP:case WM_CANCELMODE:
        if(GetCapture()==hwnd)ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:app.gridThumbGrab=-1;InvalidateRect(hwnd,nullptr,FALSE);return 0;
    case WM_NCDESTROY:RemoveWindowSubclass(hwnd,gridScrollSkin,key);break;
    }
    return DefSubclassProc(hwnd,msg,w,l);
}

COLORREF App::launcherBackground() const {
    return opaque?palette().base:materialFor(true).tone;
}

bool App::gridMotionEnabled() const {
    BOOL animations=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    return animations&&cfg.launcherMotion&&!cfg.reduceMotion&&!safe&&!cfg.saver&&!GetSystemMetrics(SM_REMOTESESSION);
}

void App::buildLauncher() {
    const auto add=[&](const wchar_t* name,int id) {
        const auto control=button(tool,name,id,0,0,0,0);
        if(control)toolChildren.push_back(control);
        return control;
    };
    add(backTip,gridBackId);
    find=child(tool,L"EDIT",L"",setting+90,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    if(find){
        toolChildren.push_back(find);
        SendMessageW(find,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
        SetWindowTextW(find,latestSearch.c_str());
    }
    add(clearTip,gridClearId);
    add(optionsTip,gridOptionsId);
    add(listTip,gridModeId);
    for(int i=0;i<static_cast<int>(gridRecentButtons.size());++i)
        gridRecentButtons[i]=add(L"",gridRecentId+i);

    gridViewport=CreateWindowExW(WS_EX_CONTROLPARENT,launcherViewportClass,L"アプリ一覧",
        WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
    if(gridViewport)toolChildren.push_back(gridViewport);
    gridScroll=child(tool,L"SCROLLBAR",L"アプリ一覧のスクロール",gridScrollId,0,0,1,1,SBS_VERT,false);
    gridThumbGrab=-1;gridScrollHover=false;
    if(gridScroll){
        toolChildren.push_back(gridScroll);
        SetWindowSubclass(gridScroll,gridScrollSkin,1,reinterpret_cast<DWORD_PTR>(this));
    }
    gridTooltip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,tool,nullptr,instance(),nullptr);
    if(gridTooltip){
        toolChildren.push_back(gridTooltip);
        SendMessageW(gridTooltip,TTM_SETMAXTIPWIDTH,0,p(310));
        // The actions show an icon only, so each says what it does.
        const std::array<std::pair<int,const wchar_t*>,4> tips{{{gridBackId,backTip},{gridClearId,clearTip},
            {gridOptionsId,optionsTip},{gridModeId,cfg.launcherList?gridTip:listTip}}};
        for(const auto& [id,text]:tips){
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            tip.hwnd=tool;tip.uId=reinterpret_cast<UINT_PTR>(GetDlgItem(tool,id));
            tip.lpszText=const_cast<wchar_t*>(text);
            SendMessageW(gridTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
    indexApps();
    filterGrid();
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
    RECT area{};GetClientRect(tool,&area);
    return launcher::measureChrome(width(area),height(area),static_cast<int>(scaledDpi(dpi,cfg.uiScale)),
        !gridFolders.empty(),!launcherCaption().empty(),!gridRecent.empty());
}

void App::positionGrid() {
    if(!gridViewport||!find)return;
    const auto chrome=launcherChrome();
    const int left=p(launcher::inset),w=std::max(1,static_cast<int>(chrome.mode.right)-left);
    const auto place=[&](HWND control,int x,int y,int width,int height,bool show=true) {
        if(!control)return;
        SetWindowPos(control,nullptr,x,y,std::max(1,width),std::max(1,height),
            SWP_NOZORDER|SWP_NOACTIVATE|(show?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    };
    const auto byId=[&](int id){return GetDlgItem(tool,id);};
    const auto placeIn=[&](int id,const RECT& box,bool show=true){
        place(byId(id),box.left,box.top,width(box),height(box),show);
    };
    placeIn(gridBackId,chrome.back,!gridFolders.empty());
    TEXTMETRICW text{};
    if(const auto dc=GetDC(find)){
        const auto old=SelectObject(dc,font);
        GetTextMetricsW(dc,&text);
        SelectObject(dc,old);
        ReleaseDC(find,dc);
    }
    const int editHeight=std::max(p(18),static_cast<int>(text.tmHeight));
    place(find,chrome.editLeft,chrome.field.top+(height(chrome.field)-editHeight)/2,
        chrome.editRight-chrome.editLeft,editHeight);
    const auto cue=gridFolders.empty()?std::wstring(L"アプリを検索"):L"「"+gridFolders.back().item.name+L"」内を検索";
    SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(cue.c_str()));
    placeIn(gridClearId,chrome.clear,!latestSearch.empty());
    placeIn(gridOptionsId,chrome.options);
    placeIn(gridModeId,chrome.mode);
    const auto mode=cfg.launcherList?gridTip:listTip;
    if(windowText(byId(gridModeId))!=mode){
        SetDlgItemTextW(tool,gridModeId,mode);
        if(gridTooltip){
            TTTOOLINFOW tip{sizeof(tip)};
            tip.uFlags=TTF_IDISHWND;tip.hwnd=tool;tip.uId=reinterpret_cast<UINT_PTR>(byId(gridModeId));
            tip.lpszText=const_cast<wchar_t*>(mode);
            SendMessageW(gridTooltip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
    const int recentCount=static_cast<int>(gridRecent.size());
    for(int i=0;i<static_cast<int>(gridRecentButtons.size());++i){
        const auto button=gridRecentButtons[i];
        if(i<recentCount&&button){
            if(windowText(button)!=gridRecent[i].name)SetWindowTextW(button,gridRecent[i].name.c_str());
            const int from=w*i/recentCount, to=w*(i+1)/recentCount;
            place(button,left+from,chrome.recentTop,to-from-(i+1<recentCount?p(6):0),chrome.recentBottom-chrome.recentTop);
        }else if(button&&(GetWindowLongPtrW(button,GWL_STYLE)&WS_VISIBLE))ShowWindow(button,SW_HIDE);
    }

    const int viewportTop=chrome.listTop;
    const int viewportHeight=chrome.listBottom-viewportTop;
    const int gutter=std::max(p(16),GetSystemMetricsForDpi(SM_CXVSCROLL,dpi));
    const int viewportWidth=std::max(1,w-gutter-p(4));
    const int right=left+w;
    const int rowHeight=p(cfg.launcherList?std::max(listHeight,cfg.launcherIcon+14):std::max(gridHeight,cfg.launcherIcon+53));
    gridLayout=launcher::measure(viewportWidth,viewportHeight,p(104),rowHeight,gridMatches.size(),cfg.launcherList);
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
        SendMessageW(tile,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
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
    if(!gridViewport||!find)return;
    const auto query=windowText(find);
    if(query!=latestSearch){gridOffset=0;gridWheelRemainder=0;}
    latestSearch=query;
    const auto folder=gridFolders.empty()?std::wstring{}:gridFolders.back().item.target;
    const auto prefix=folder+L"\\";
    const auto recentRank=[&](const AppItem& item){
        return rank(recentApps,[&](const AppItem& prior){return sameTarget(prior,item.target);});
    };
    const auto favoriteRank=[&](const AppItem& item){
        return rank(cfg.launcherFavorites,[&](const auto& saved){return sameTarget(item,saved);});
    };
    const bool root=folder.empty(), global=root&&(gridFilter==launcher::Filter::favorites||gridFilter==launcher::Filter::recent);
    gridMatches.clear();gridRecent.clear();gridFolderIcons.clear();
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
        gridFolderIcons=folderIconTargets(index.menu);
    }
    // The catalog is already ordered by the user's Windows collation. Equal ranks preserve that order.
    if(gridOrder!=launcher::Order::name){
        std::stable_sort(gridMatches.begin(),gridMatches.end(),[&](const auto& a,const auto& b){
            return gridOrder==launcher::Order::recent?recentRank(a)<recentRank(b):favoriteRank(a)<favoriteRank(b);
        });
    }
    RECT area{};GetClientRect(tool,&area);
    if(root&&cfg.launcherRecent&&query.empty()&&gridFilter==launcher::Filter::all&&height(area)>=p(370)){
        const auto capacity=static_cast<size_t>(std::clamp((width(area)-2*p(launcher::inset))/std::max(1,p(142)),1,4));
        for(const auto& app:recentApps){
            if(app.kind==AppKind::application)gridRecent.push_back(app);
            if(gridRecent.size()>=capacity)break;
        }
    }
    gridBindingsDirty=true;
    positionGrid();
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
    if(gridBindingsDirty||priorFirst!=gridFirst||results.size()!=visible){
        const auto shown=results.size();
        if(!gridBindingsDirty)turnGridTiles(priorFirst);
        const auto kept=[&](size_t slot){
            const auto item=gridFirst+slot;
            return !gridBindingsDirty&&slot<visible&&item>=priorFirst&&item<priorFirst+shown;
        };
        const auto slotOf=[&](HWND control){
            return static_cast<size_t>(std::find(gridButtons.begin(),gridButtons.end(),control)-gridButtons.begin());
        };
        if(const auto capture=GetCapture();capture&&GetParent(capture)==gridViewport&&!kept(slotOf(capture)))
            SendMessageW(capture,WM_CANCELMODE,0,0);
        if(gridTooltip)SendMessageW(gridTooltip,TTM_POP,0,0);
        results.assign(gridMatches.begin()+gridFirst,gridMatches.begin()+gridFirst+visible);
        for(size_t slot=0;slot<visible;++slot){
            if(kept(slot))continue;
            const auto tile=gridButtons[slot];
            gridPictures.erase(tile);
            if(windowText(tile)!=results[slot].name)SetWindowTextW(tile,results[slot].name.c_str());
            InvalidateRect(tile,nullptr,FALSE);
        }
        if(const auto focus=slotOf(GetFocus());focus<gridButtons.size()&&!kept(focus))SetFocus(find);
        gridBindingsDirty=false;
        queueGridImages();
    }
    auto batch=BeginDeferWindowPos(static_cast<int>(gridButtons.size()));
    for(size_t slot=0;slot<gridButtons.size();++slot){
        const auto tile=gridButtons[slot];
        const bool show=slot<visible;
        const bool shown=(GetWindowLongPtrW(tile,GWL_STYLE)&WS_VISIBLE)!=0;
        if(!show&&!shown)continue;
        const auto bounds=gridLayout.bounds(gridFirst+slot,gridOffset);
        RECT placed{};
        if(show&&shown&&GetWindowRect(tile,&placed)){
            MapWindowPoints(nullptr,gridViewport,reinterpret_cast<POINT*>(&placed),2);
            if(EqualRect(&placed,&bounds))continue;
        }
        const UINT flags=SWP_NOACTIVATE|SWP_NOZORDER|(show?SWP_SHOWWINDOW:SWP_HIDEWINDOW);
        if(batch)batch=DeferWindowPos(batch,tile,nullptr,bounds.left,bounds.top,width(bounds),height(bounds),flags);
        else SetWindowPos(tile,nullptr,bounds.left,bounds.top,width(bounds),height(bounds),flags);
    }
    if(batch)EndDeferWindowPos(batch);
    if(gridScroll){
        SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,std::max(0,gridLayout.totalHeight()-1),
            static_cast<UINT>(gridLayout.height),gridOffset};
        // The control would draw its own face at once, so it is only told to repaint.
        SetScrollInfo(gridScroll,SB_CTL,&info,FALSE);
        InvalidateRect(gridScroll,nullptr,FALSE);
    }
    // The rows that arrive are painted in the same frame, not after the messages that wait.
    if(moved){
        RedrawWindow(gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        if(gridScroll)UpdateWindow(gridScroll);
    }
}

void App::queueGridImages() {
    std::lock_guard lock(index.mutex);
    index.pending.clear();
    const auto queue=[&](const std::wstring& target){
        if(const auto found=index.images.find(target);found!=index.images.end()){
            std::erase(index.cachedOrder,target);
            index.cachedOrder.push_back(target);
        }else if(index.pending.size()<96&&std::find(index.pending.begin(),index.pending.end(),target)==index.pending.end())
            index.pending.push_back(target);
    };
    const auto add=[&](const AppItem& item){
        if(item.kind!=AppKind::folder)queue(item.target);
        else if(const auto group=gridFolderIcons.find(item.target);group!=gridFolderIcons.end())
            for(const auto& target:group->second)queue(target);
    };
    for(const auto& item:gridRecent)add(item);
    for(const auto& item:results)add(item);
    const auto first=gridFirst>static_cast<size_t>(gridLayout.columns)?gridFirst-gridLayout.columns:0;
    const auto last=std::min(gridMatches.size(),gridFirst+results.size()+gridLayout.columns);
    for(auto at=first;at<last;++at)add(gridMatches[at]);
    index.work.notify_one();
}

// Icons arrive one after another. Repainting every tile for each of them kept this thread busy for
// hundreds of milliseconds, so only the tiles that show one of them are painted again.
void App::showGridImages(const std::vector<std::wstring>& arrived) {
    const auto has=[&](const std::wstring& target){return std::find(arrived.begin(),arrived.end(),target)!=arrived.end();};
    const auto shows=[&](const AppItem& item){
        if(item.kind!=AppKind::folder)return has(item.target);
        const auto group=gridFolderIcons.find(item.target);
        return group!=gridFolderIcons.end()&&std::any_of(group->second.begin(),group->second.end(),has);
    };
    for(size_t at=0;at<results.size();++at){
        if(!shows(results[at]))continue;
        gridPictures.erase(gridButtons[at]);
        InvalidateRect(gridButtons[at],nullptr,FALSE);
    }
    for(size_t at=0;at<gridRecent.size();++at)if(shows(gridRecent[at]))InvalidateRect(gridRecentButtons[at],nullptr,FALSE);
}

void App::scrollGrid(int offset,bool animate) {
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
    latestSearch=std::move(query);
    if(windowText(find)!=latestSearch)SetWindowTextW(find,latestSearch.c_str());
    else filterGrid();
    SetFocus(find);
}

void App::openGridItem(size_t at) {
    if(toolClosing||at>=results.size())return;
    const auto item=results[at];
    if(item.kind==AppKind::folder){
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
        for(auto next=opened.rbegin();next!=opened.rend();++next)gridFolders.push_back(std::move(*next));
        showGridLocation(0,{});
        return;
    }
    launchGridApp(item);
}

void App::launchGridApp(AppItem item) {
    if(toolClosing||!launchTarget(item.target))return;
    std::erase_if(recentApps,[&](const auto& prior){return sameTarget(prior,item.target);});
    recentApps.insert(recentApps.begin(),std::move(item));
    if(recentApps.size()>8)recentApps.pop_back();
    closeTool();
}

void App::leaveGridFolder() {
    if(gridFolders.empty())return;
    const auto offset=gridFolders.back().parentOffset;
    auto query=std::move(gridFolders.back().parentQuery);
    gridFolders.pop_back();
    showGridLocation(offset,std::move(query));
}

void App::launcherCommand(int id) {
    if(toolClosing)return;
    if(id==gridBackId){leaveGridFolder();return;}
    if(id==gridClearId){SetWindowTextW(find,L"");SetFocus(find);return;}
    if(id==gridModeId){
        cfg.launcherList=!cfg.launcherList;
        dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
        gridOffset=0;positionGrid();return;
    }
    if(id!=gridOptionsId)return;
    const auto menu=CreatePopupMenu();
    if(!menu)return;
    // One menu holds the order and what to show. The second does not apply inside a folder.
    constexpr UINT orderId=1,filterId=11;
    AppendMenuW(menu,MF_STRING|MF_DISABLED,0,L"並び順");
    for(size_t i=0;i<orders.size();++i)AppendMenuW(menu,MF_STRING,orderId+i,orders[i]);
    CheckMenuRadioItem(menu,orderId,orderId+static_cast<UINT>(orders.size())-1,
        orderId+static_cast<UINT>(gridOrder),MF_BYCOMMAND);
    if(gridFolders.empty()){
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING|MF_DISABLED,0,L"表示する項目");
        for(size_t i=0;i<filters.size();++i)AppendMenuW(menu,MF_STRING,filterId+i,filters[i]);
        CheckMenuRadioItem(menu,filterId,filterId+static_cast<UINT>(filters.size())-1,
            filterId+static_cast<UINT>(gridFilter),MF_BYCOMMAND);
    }
    RECT anchor{};GetWindowRect(GetDlgItem(tool,id),&anchor);
    gridMenuOpen=true;
    const auto command=static_cast<UINT>(TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTALIGN,
        anchor.right,anchor.bottom,0,tool,nullptr));
    gridMenuOpen=false;
    DestroyMenu(menu);
    if(!command||!tool||toolType!=Tool::apps)return;
    if(command>=filterId)gridFilter=static_cast<launcher::Filter>(command-filterId);
    else gridOrder=static_cast<launcher::Order>(command-orderId);
    gridOffset=0;
    filterGrid();
    InvalidateRect(GetDlgItem(tool,gridOptionsId),nullptr,FALSE);
}

void App::paintGridTile(const DRAWITEMSTRUCT& item) {
    // A button draws itself at once when it is renamed, also where the list has scrolled it out of sight.
    if(!RectVisible(item.hDC,&item.rcItem))return;
    auto frame=item;
    if(gridScrollMotion.active)if(const auto source=CreateCompatibleDC(item.hDC)){
        auto& picture=gridPictures[item.hwndItem];
        const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
        const bool fresh=!picture.bitmap;
        if(fresh)picture.bitmap=CreateCompatibleBitmap(item.hDC,width(item.rcItem),height(item.rcItem));
        const auto old=picture.bitmap?SelectObject(source,picture.bitmap):nullptr;
        if(old){
            if(fresh||picture.state!=item.itemState||picture.hover!=hover){
                frame.hDC=source;
                drawGridItem(frame);
                picture.state=item.itemState;picture.hover=hover;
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
        drawGridItem(frame);
    });
}

void App::drawGridItem(const DRAWITEMSTRUCT& item) {
    const auto colors=palette();
    const auto bounds=item.rcItem;
    const auto dc=item.hDC;
    const int id=static_cast<int>(item.CtlID);
    const bool recent=id>=gridRecentId&&id<gridRecentId+static_cast<int>(gridRecentButtons.size());
    const auto slot=static_cast<size_t>(id-(recent?gridRecentId:gridItemId));
    const auto& entries=recent?gridRecent:results;
    ui::fill(dc,bounds,launcherBackground());
    if(slot>=entries.size())return;
    const auto& entry=entries[slot];
    const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    if(recent||hover||pressed||focus){
        RECT fill=bounds;InflateRect(&fill,-p(3),-p(2));
        ui::card(dc,fill,p(12),pressed?colors.hover:hover?colors.raised:recent?colors.card:CLR_INVALID,
            focus?colors.focus:CLR_INVALID);
    }
    const bool line=recent||cfg.launcherList;
    const int size=p(recent?20:cfg.launcherIcon);
    const int iconX=line?p(13):(width(bounds)-size)/2;
    const int iconY=line?(height(bounds)-size)/2:p(11);
    const auto iconArea=symbolAt(iconX,iconY,size);
    const auto paintIcon=[&](const std::wstring& target,RECT area){
        std::shared_ptr<const DockImages::Image> image;
        {
            std::lock_guard lock(index.mutex);
            if(const auto found=index.images.find(target);found!=index.images.end())image=found->second;
        }
        if(!image||!DockImages::draw(dc,area,*image)){
            InflateRect(&area,-width(area)/7,-height(area)/7);
            ui::icon(dc,Glyph::apps,area,colors.quiet);
        }
    };
    if(entry.kind==AppKind::folder){
        ui::card(dc,iconArea,p(10),colors.card);
        const auto children=gridFolderIcons.find(entry.target);
        if(children==gridFolderIcons.end()||children->second.empty()){
            auto glyph=iconArea;InflateRect(&glyph,-size/5,-size/5);
            ui::icon(dc,Glyph::folder,glyph,colors.accent);
        }else{
            const int inset=p(4), gap=p(2), cell=std::max(1,(size-2*inset-gap)/2);
            for(size_t i=0;i<children->second.size();++i){
                const int x=iconX+inset+static_cast<int>(i%2)*(cell+gap);
                const int y=iconY+inset+static_cast<int>(i/2)*(cell+gap);
                paintIcon(children->second[i],symbolAt(x,y,cell));
            }
        }
    }else paintIcon(entry.target,iconArea);
    if(line){
        ui::label(dc,entry.name,{iconArea.right+p(8),bounds.top,bounds.right-p(9),bounds.bottom},
            recent?smallFont:font,colors.text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    }else{
        const int labelTop=iconArea.bottom+p(6);
        ui::label(dc,entry.name,{p(6),labelTop,bounds.right-p(6),std::min(bounds.bottom-p(2),static_cast<LONG>(labelTop+p(36)))},
            smallFont,colors.text,DT_CENTER|DT_WORDBREAK|DT_END_ELLIPSIS|DT_EDITCONTROL|DT_NOPREFIX);
    }
}

void App::drawLauncher(HDC dc,RECT area) {
    const auto colors=palette();
    ui::fill(dc,area,launcherBackground());
    const auto chrome=launcherChrome();
    const int left=p(launcher::inset),right=area.right-left;
    const bool focused=GetFocus()==find;
    // The field is a surface, not a box: only the focus gives it an edge. High contrast always does.
    ui::card(dc,chrome.field,p(12),colors.card,highContrast()?focused?colors.focus:colors.line:
        focused?ui::mix(colors.card,colors.accent,.55):CLR_INVALID);
    ui::icon(dc,Glyph::search,chrome.icon,focused?colors.text:colors.quiet);
    if(const auto caption=launcherCaption();!caption.empty())
        surfaceText(dc,caption,{left+p(4),chrome.captionTop,right,chrome.captionBottom},bold,colors.text);
    if(!gridRecent.empty())
        surfaceText(dc,L"最近使ったアプリ",{left+p(4),chrome.recentHeadingTop,right,chrome.recentTop},smallFont,colors.quiet);
    ui::card(dc,area,p(ui::panelRadius),CLR_INVALID,colors.line);
}
}
