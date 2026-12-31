#include "app/app.h"
#include "core/background.h"
#include "core/worker_apartment.h"

namespace dx {
namespace {
constexpr int iconLoaders=3;
using launcher::searchStatusHeight;
constexpr size_t searchAppsMax=24; // In the search window. The launcher lists every match in the folder on screen.
struct ComApartment {
    const HRESULT result{CoInitializeEx(nullptr,COINIT_MULTITHREADED)};
    ComApartment()=default;
    ComApartment(const ComApartment&)=delete;
    ~ComApartment(){if(SUCCEEDED(result))CoUninitialize();}
};
// The first icon query of a process sets up the shell's image lists. Queries that other threads make meanwhile
// fail, or answer with a generic icon, so one query is made alone before the loaders start.
void prepareShellIcons() {
    SHFILEINFOW details{};
    SHGetFileInfoW(L"file",FILE_ATTRIBUTE_NORMAL,&details,sizeof(details),SHGFI_USEFILEATTRIBUTES|SHGFI_SYSICONINDEX);
}
// Non-owning icon from a running window belonging to target. Never pass the result to DestroyIcon.
HICON liveWindowIcon(HWND hwnd,const std::wstring& target) {
    if(!hwnd||!IsWindow(hwnd)||!equal(processPath(hwnd),target))return nullptr;
    DWORD_PTR result{};
    if(SendMessageTimeoutW(hwnd,WM_GETICON,ICON_BIG,0,SMTO_ABORTIFHUNG|SMTO_NORMAL,100,&result)&&result)
        return reinterpret_cast<HICON>(result);
    result=0;
    if(SendMessageTimeoutW(hwnd,WM_GETICON,ICON_SMALL2,0,SMTO_ABORTIFHUNG|SMTO_NORMAL,100,&result)&&result)
        return reinterpret_cast<HICON>(result);
    if(const auto cls=GetClassLongPtrW(hwnd,GCLP_HICON))return reinterpret_cast<HICON>(cls);
    if(const auto clsSmall=GetClassLongPtrW(hwnd,GCLP_HICONSM))return reinterpret_cast<HICON>(clsSmall);
    return nullptr;
}
// The image loader of one thread.
struct ShellImageLoader {
    Index& index;
    ComApartment apartment; // First, so that it ends after what the loader holds.
    DockImages images;
    std::shared_ptr<const DockImages::Image> operator()(const std::wstring& target,std::stop_token stop) {
        bool fresh{};
        HWND fallbackWindow{};
        {
            std::lock_guard lock(index.mutex);
            fresh=std::erase_if(index.fresh,[&](const std::wstring& entry){return equal(entry,target);})!=0;
            if(const auto found=std::find_if(index.fallbackWindows.begin(),index.fallbackWindows.end(),
                [&](const auto& entry){return equal(entry.first,target);});found!=index.fallbackWindows.end())
                fallbackWindow=found->second;
        }
        auto image=std::make_shared<DockImages::Image>(fresh?images.loadFresh(target):images.load(target));
        // A failure would be kept as a blank, and the same load can succeed the second time.
        if(stop.stop_requested())return image;
        if(!image->pixels)*image=fresh?images.loadFresh(target):images.load(target);
        if(!image->pixels&&!stop.stop_requested()){
            IconCache fallback(1);
            if(auto handle=fallback.get(target,targetIcon))*image=images.decode(handle);
        }
        if(!image->pixels&&fallbackWindow&&!stop.stop_requested()){
            if(auto handle=liveWindowIcon(fallbackWindow,target)){
                *image=images.decode(handle);
                if(image->pixels&&!stop.stop_requested()){
                    std::lock_guard lock(index.mutex);
                    if(std::none_of(index.fallbackUsed.begin(),index.fallbackUsed.end(),
                        [&](const std::wstring& entry){return equal(entry,target);}))
                        index.fallbackUsed.push_back(target);
                }
            }
        }
        return image;
    }
};
void listCatalog(Index& index,CatalogTarget& owner,std::stop_token stop) {
    // The two catalogs are independent, so the AppsFolder listing runs while the Start menu is read.
    std::vector<AppItem> apps;
    std::jthread listing([&apps,&owner,stop]{
        const ComApartment apartment;
        try{apps=installedApps(stop);}
        catch(...){owner.whileConnected([]{log(L"Installed app listing failed");});}
    });
    auto scan=scanStartMenu(stop);
    listing.join();
    if(stop.stop_requested())return;
    auto menu=startMenuApps(std::move(scan),apps);
    std::lock_guard lock(index.mutex);
    if(stop.stop_requested())return;
    index.apps=std::move(apps);
    index.menu=std::move(menu);
    if(index.pending.size()<gridMaxItems){
        // What the launcher shows first: the top level in name order, with the icons inside folders.
        const auto folderIcons=folderIconTargets(index.menu);
        const auto queue=[&](const std::wstring& target){
            if(index.pending.size()<gridMaxItems&&
                std::find(index.pending.begin(),index.pending.end(),target)==index.pending.end())
                index.pending.push_back(target);
        };
        for(const auto& item:index.menu){
            if(index.pending.size()>=gridMaxItems)break;
            if(!item.group.empty())continue;
            if(item.kind==AppKind::application)queue(item.target);
            else if(item.kind==AppKind::folder)
                if(const auto children=folderIcons.find(item.target);children!=folderIcons.end())
                    for(const auto& target:children->second)queue(target);
        }
    }
}
void buildIndex(Index& index,CatalogTarget& owner,std::stop_token stop) {
    const ComApartment apartment;
    serveCatalog(index,owner,stop,{appsReady,gridImagesReady},iconLoaders,prepareShellIcons,
        [&](std::stop_token token){if(SUCCEEDED(apartment.result))listCatalog(index,owner,token);},
        [&index]{return ShellImageLoader{index};},
        [](const wchar_t* message){log(message);});
}
}

void App::indexApps() {
    if(searchIndexStarted)return;
    searchIndexStarted=true;
    indexWorker.start(bar,buildIndex);
}

void App::requestFiles(const std::wstring& input) {
    if(!async)return;
    const auto queue=[&](AsyncFileSearch& lane){
        lane.pendingQuery=input.size()>=2?input:std::wstring{};
        lane.result={};
        if(lane.pendingQuery.empty()||lane.running)return false;
        lane.running=true;
        return true;
    };
    bool startExact{},startSubstring{};
    {
        std::lock_guard lock(async->mutex);
        ++async->generation;
        startExact=queue(async->exactFiles);
        startSubstring=queue(async->substringFiles);
        filePending=!async->exactFiles.pendingQuery.empty();
    }
    // Exact names use a separate worker so a scan for an older partial query cannot delay them.
    const auto start=[state=async](AsyncFileSearch AsyncSurface::*member,FileSearchMode mode){
        const auto failed=[](AsyncSurface& state,AsyncFileSearch& lane){
            std::lock_guard lock(state.mutex);
            lane.running=false;
            lane.pendingQuery.clear();
            lane.result.status=E_FAIL;
            lane.completed=state.generation;
            if(state.owner)PostMessageW(state.owner,filesReady,0,0);
        };
        if(!runInBackground(L"file search",[state,member,mode,failed]{
            auto& lane=state.get()->*member;
            try{
                const WorkerApartment apartment;
                for(;;){
                    std::wstring query;
                    unsigned long long generation{};
                    {
                        std::lock_guard lock(state->mutex);
                        if(!state->owner||lane.pendingQuery.empty()){lane.running=false;break;}
                        query=std::exchange(lane.pendingQuery,{});
                        generation=state->generation;
                    }
                    FileQueryResult result;
                    try{result=searchFiles(query,mode);}
                    catch(...){result.status=E_FAIL;}
                    std::lock_guard lock(state->mutex);
                    if(state->owner&&state->generation==generation){
                        lane.result=std::move(result);
                        lane.completed=generation;
                        PostMessageW(state->owner,filesReady,0,0);
                    }
                }
            }catch(...){failed(*state,lane);}
        }))failed(*state,state.get()->*member);
    };
    if(startExact)start(&AsyncSurface::exactFiles,FileSearchMode::exact);
    if(startSubstring)start(&AsyncSurface::substringFiles,FileSearchMode::substring);
}

void App::buildSearchList() {
    toolList=child(tool,L"LISTBOX",L"検索結果",setting+91,0,0,1,1,
        WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS,false);
    if(!toolList){log(L"Could not create the launcher search results list");return;}
    searchHover=-1;
    SetWindowSubclass(toolList,scrollSkin,0,0);
    SetWindowSubclass(toolList,searchListSkin,1,reinterpret_cast<DWORD_PTR>(this));
    nameControl(toolList,L"検索結果");
    SendMessageW(toolList,LB_SETITEMHEIGHT,0,lp(launcher::searchRowHeight));
    toolChildren.push_back(toolList);
}

LRESULT CALLBACK App::searchListSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(message==WM_CONTEXTMENU&&app.contextLauncher(hwnd,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}))return 0;
    if(message==WM_MOUSEMOVE||message==WM_MOUSELEAVE||message==WM_MOUSEWHEEL||message==WM_VSCROLL){
        int hovered=-1;
        if(message==WM_MOUSEMOVE){
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&track);
            const auto at=SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l);
            RECT area{};
            if(!HIWORD(at)&&LOWORD(at)<app.results.size()&&
                SendMessageW(hwnd,LB_GETITEMRECT,LOWORD(at),reinterpret_cast<LPARAM>(&area))!=LB_ERR&&
                PtInRect(&area,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}))hovered=LOWORD(at);
        }
        if(app.searchHover!=hovered){
            const auto previous=std::exchange(app.searchHover,hovered);
            for(const auto row:{previous,hovered}){
                RECT area{};
                if(row>=0&&SendMessageW(hwnd,LB_GETITEMRECT,row,reinterpret_cast<LPARAM>(&area))!=LB_ERR)
                    InvalidateRect(hwnd,&area,FALSE);
            }
        }
    }
    // A click opens the row, as it opens a tile of the list: pressed and released on the same item.
    const auto rowAt=[&]()->const AppItem*{
        const auto at=SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l);
        RECT area{};
        return !HIWORD(at)&&LOWORD(at)<app.results.size()&&
            SendMessageW(hwnd,LB_GETITEMRECT,LOWORD(at),reinterpret_cast<LPARAM>(&area))!=LB_ERR&&
            PtInRect(&area,{GET_X_LPARAM(l),GET_Y_LPARAM(l)})?&app.results[LOWORD(at)]:nullptr;
    };
    if(message==WM_LBUTTONDOWN){
        const auto* row=rowAt();
        app.searchPress=row?std::optional(*row):std::nullopt;
    }else if(message==WM_LBUTTONUP&&app.searchPress){
        const auto pressed=*std::exchange(app.searchPress,{});
        const auto result=DefSubclassProc(hwnd,message,w,l);
        if(const auto* row=rowAt();row&&row->kind==pressed.kind&&row->target==pressed.target)app.openResult();
        return result; // The window may be gone by now.
    }else if(message==WM_CANCELMODE||message==WM_CAPTURECHANGED&&reinterpret_cast<HWND>(l)!=hwnd&&!(GetKeyState(VK_LBUTTON)&0x8000))
        app.searchPress.reset();
    if(message==WM_NCDESTROY)RemoveWindowSubclass(hwnd,searchListSkin,key);
    return DefSubclassProc(hwnd,message,w,l);
}

void App::animateSearchReveal() {
    if(!searchReveal)return;
    const std::chrono::duration<double,std::milli> age=std::chrono::steady_clock::now()-*searchReveal;
    searchRevealAmount=gridMotionEnabled()?ui::ease(age.count()*motionSpeed*cfg.launcherSpeed/14000.):1.;
    if(searchRevealAmount>=1.)searchReveal.reset();
    if(toolList)InvalidateRect(toolList,nullptr,FALSE);
}

void App::resizeLauncher(RECT bounds) {
    if(EqualRect(&bounds,&toolFinal))return;
    toolFinal=bounds;
    const int w=width(bounds),h=height(bounds);
    crop(tool,w,h,lp(ui::panelRadius));
    if(launcherUi.started)bounds.top+=static_cast<int>((1-launcherUi.alpha)*lp(10));
    SetWindowPos(tool,nullptr,bounds.left,bounds.top,w,h,SWP_NOACTIVATE|SWP_NOZORDER);
}

void App::positionSearchResults() {
    if(launcherScreen()){
        // The window stays the screen; the results are a card below the field.
        launcherUi.screenContent=launcherContent(); // fitLauncher also compares the room while the grid is hidden.
        const int statusHeight=searchStatus()?lp(searchStatusHeight):0,pad=lp(8);
        const auto card=screenResults(statusHeight);
        positionLauncherHeader();
        SetWindowPos(toolList,nullptr,card.left+pad,card.top+pad,std::max(1,static_cast<int>(width(card))-2*pad),
            std::max(1,static_cast<int>(height(card))-2*pad-statusHeight),SWP_NOACTIVATE|SWP_NOZORDER);
        return;
    }
    const RECT anchor=appSearch?launcherUi.browserBounds:toolFinal;
    MONITORINFO monitorInfo{sizeof(monitorInfo)};
    const auto display=MonitorFromWindow(tool,MONITOR_DEFAULTTONEAREST);
    RECT work=GetMonitorInfoW(display,&monitorInfo)?monitorInfo.rcWork:screen.rcWork;
    // Beside the Dock and never under it. The top stays where the launcher has its search field.
    if(appSearch&&display==monitor)if(const auto room=launcherRoom())work.bottom=room->bottom;
    const int w=std::max(1,std::min(lp(668),width(work)-lp(24)));
    const int rows=static_cast<int>(std::clamp(results.size(),size_t{1},size_t{launcher::searchRows}));
    const int statusHeight=searchStatus()?lp(searchStatusHeight):0;
    const int maxHeight=std::max(1,height(work)-lp(24));
    const auto top=launcher::measureChrome(w,maxHeight,static_cast<int>(launcherScale()),
        !launcherUi.gridFolders.empty(),appSearch&&!launcherCaption().empty(),true,toolType==Tool::search).listTop;
    const int h=std::min(maxHeight,top+rows*lp(launcher::searchRowHeight)+lp(14)+statusHeight);
    const int left=std::clamp(static_cast<int>(anchor.left)+(width(anchor)-w)/2,
        static_cast<int>(work.left),static_cast<int>(work.right)-w);
    const int y=std::clamp(static_cast<int>(anchor.top),static_cast<int>(work.top),static_cast<int>(work.bottom)-h);
    resizeLauncher({left,y,left+w,y+h});
    positionLauncherHeader();
    const auto chrome=launcherChrome();
    SetWindowPos(toolList,nullptr,lp(launcher::inset),chrome.listTop,std::max(1,w-2*lp(launcher::inset)),
        std::max(1,chrome.listBottom-chrome.listTop-statusHeight),SWP_NOACTIVATE|SWP_NOZORDER);
}

void App::drawSearchRow(const DRAWITEMSTRUCT& item) {
    const auto colors=palette();
    const auto dc=item.hDC;
    auto row=item.rcItem;
    ui::fill(dc,row,launcherBackground());
    if(item.itemID>=results.size())return;
    const auto& entry=results[item.itemID];
    const bool selected=(item.itemState&ODS_SELECTED)!=0;
    const bool focus=(item.itemState&ODS_FOCUS)!=0;
    const bool hover=static_cast<int>(item.itemID)==searchHover;
    InflateRect(&row,-lp(1),-lp(2));
    // The plates belong to the surface, which has a part of the wallpaper in it on the whole screen.
    const auto under=launcherBackground(),raised=highContrast()?colors.raised:launcherFace(under,launcher::hoverLevel);
    const auto highlight=highContrast()?colors.hover:ui::mix(raised,colors.accent,.16);
    const auto face=selected?highlight:hover?raised:CLR_INVALID;
    const auto quiet=ui::readable(colors.quiet,colors.text,face==CLR_INVALID?under:face);
    const auto fade=[&](COLORREF color){return ui::mix(under,color,.72+.28*searchRevealAmount);};
    if(selected||hover||focus)ui::card(dc,row,lp(10),face==CLR_INVALID?CLR_INVALID:fade(face),
        focus||highContrast()?colors.focus:CLR_INVALID);
    OffsetRect(&row,0,static_cast<int>((1.-searchRevealAmount)*lp(4)));

    const PluginSearchRow* provided=nullptr;
    std::wstring secondary;
    std::wstring kind; // The label at the end of the row.
    const auto rowKey=entry.kind==AppKind::plugin?parsePaletteKey(entry.target):PaletteKey{};
    switch(entry.kind){
    case AppKind::application:kind=paletteCategoryLabel(PaletteCategory::app);break;
    case AppKind::file:kind=paletteCategoryLabel(PaletteCategory::file);secondary=fs::path(entry.target).parent_path().wstring();break;
    case AppKind::settings:kind=L"Windows 設定";break;
    case AppKind::folder:kind=L"フォルダー";break;
    case AppKind::plugin:
        provided=searchRow(entry.target);
        if(provided)secondary=provided->secondary;
        // A provider is labelled with what is typed for it, and so is a candidate that was found after "@name ".
        if(rowKey.kind==PaletteKeyKind::command)kind=paletteCategoryLabel(PaletteCategory::command);
        else if(rowKey.kind==PaletteKeyKind::provider)kind=paletteCategoryLabel(PaletteCategory::provider,rowKey.name);
        else if(provided&&provided->quickAction)kind=paletteCategoryLabel(PaletteCategory::quickAction);
        else if(const auto route=searchRoute(latestSearch);route.target==PaletteTarget::plugin)
            kind=paletteCategoryLabel(PaletteCategory::provider,route.token);
        else kind=L"プラグイン";
        break;
    }
    const auto icon=symbolAt(row.left+lp(12),row.top+(height(row)-lp(23))/2,lp(23));
    if(entry.kind==AppKind::settings)ui::icon(dc,Glyph::settings,icon,quiet);
    else if(rowKey.kind!=PaletteKeyKind::none)
        ui::icon(dc,rowKey.kind==PaletteKeyKind::command?Glyph::controls:Glyph::search,icon,quiet);
    else if(provided&&provided->glyph){
        const wchar_t glyph[]{provided->glyph,0};
        ui::label(dc,glyph,icon,launcherFont(pluginIconFont),colors.accent,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
    }else if(entry.kind==AppKind::plugin)ui::icon(dc,Glyph::apps,icon,quiet);
    else drawLauncherIcon(dc,entry,icon);

    const int right=row.right-lp(selected?32:13);
    const int tagWidth=ui::textWidth(kind,launcherFont(smallFont))+lp(3);
    const int nameLeft=icon.right+lp(12);
    const int nameRight=std::max(nameLeft+1,right-tagWidth-lp(16));
    RECT name{nameLeft,row.top,nameRight,row.bottom};
    if(!secondary.empty())name.bottom=row.top+lp(23);
    surfaceText(dc,entry.name,name,launcherFont(font),fade(colors.text));
    if(!secondary.empty())
        ui::label(dc,secondary,{name.left,name.bottom-lp(2),name.right,row.bottom},launcherFont(smallFont),fade(quiet),
            DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|(entry.kind==AppKind::file?DT_PATH_ELLIPSIS:DT_END_ELLIPSIS));
    surfaceText(dc,kind,{right-tagWidth,row.top,right,row.bottom},launcherFont(smallFont),highContrast()&&selected?colors.text:fade(quiet));
    if(selected)ui::icon(dc,Glyph::chevron,symbolAt(row.right-lp(22),row.top+(height(row)-lp(13))/2,lp(13)),colors.accent);
}

std::vector<AppItem> App::settingResults(const std::wstring& query) {
    std::vector<AppItem> found{
        {L"Windows の設定",L"ms-settings:",AppKind::settings},{L"サウンドの設定",L"ms-settings:sound",AppKind::settings},
        {L"通知の設定",L"ms-settings:notifications",AppKind::settings},{L"Wi-Fi の設定",L"ms-settings:network-wifi",AppKind::settings},
        {L"ディスプレイの設定",L"ms-settings:display",AppKind::settings},{L"Bluetooth の設定",L"ms-settings:bluetooth",AppKind::settings}};
    std::erase_if(found,[&](const AppItem& item){return !matchesSearch(item.name,query);});
    return found;
}

// Adds what Windows Search has found so far, at most this many files.
void App::appendFileResults(const std::wstring& query,std::vector<AppItem>& found,size_t most) {
    if(!async||query.size()<2)return;
    std::lock_guard lock(async->mutex);
    const auto& exact=async->exactFiles;
    const auto& substring=async->substringFiles;
    filePending=exact.completed!=async->generation||substring.completed!=async->generation;
    // Kept while the next answer is awaited, so that the line about it does not come and go with every key.
    if(!filePending)fileUnavailable=exact.result.items.empty()&&FAILED(substring.result.status);
    const size_t fileEnd=found.size()+most;
    for(const auto* lane:{&exact,&substring})for(const auto& match:lane->result.items){
        if(found.size()>=fileEnd)return;
        const auto duplicate=std::ranges::any_of(found,[&](const AppItem& item){
            return item.kind==AppKind::file&&item.target==match.path;
        });
        if(!duplicate)found.push_back({match.name,match.path,AppKind::file});
    }
}

// Files and plugins are asked once typing rests; apps and settings follow each key. Only this asks, so that a text
// still being typed or composed is given to nobody.
void App::askSearchSources() {
    if(!tool||toolClosing||toolType==Tool::settings||!searchVisible()||!globalSearch()||!find||latestSearch.empty()||
        composingLauncherText(find)||windowText(find)!=latestSearch)return;
    // After ">" nobody is asked, and after "@name " only the one named: the others are asked for nothing, which
    // also takes back a text they were given before the sign was typed.
    readSearchProviders(latestSearch);
    const auto route=searchRoute(latestSearch);
    if(searchAsked!=latestSearch){
        searchAsked=latestSearch;
        requestFiles(paletteSearches(route,PaletteTarget::files)?route.query:std::wstring{});
    }
    askSearchPlugins(paletteSearches(route,PaletteTarget::plugin)?route.query:std::wstring{});
    fillResults();
}

// Nobody will see what is still being searched.
void App::endSearchSources() {
    KillTimer(bar,searchAskTimer);
    if(!searchAsked.empty()){requestFiles({});searchAsked.clear();}
    endPluginSearch();
}

// Whether the files are searched for what is typed: not for a command, nor for a text that is for someone else.
bool App::searchWaiting() const {
    if(!async||!globalSearch())return false;
    const auto route=searchRoute(latestSearch);
    return paletteSearches(route,PaletteTarget::files)&&route.query.size()>=2&&(searchAsked!=latestSearch||filePending);
}

// What is said below the results about the files; nullptr when there is nothing to say.
const wchar_t* App::searchStatus() const {
    if(!globalSearch()||!fileUnavailable)return nullptr;
    const auto route=searchRoute(latestSearch);
    return paletteSearches(route,PaletteTarget::files)&&route.query.size()>=2?L"Windows のファイル索引を利用できません":nullptr;
}

// The launcher becomes a small search window: the list makes way for the results, and keeps its place.
void App::beginAppSearch() {
    // A press or a drag in the list ends here, because its items give way to what the search finds.
    if(const auto capture=GetCapture();capture&&(capture==launcherUi.gridScroll||GetParent(capture)==launcherUi.gridViewport))
        SendMessageW(capture,WM_CANCELMODE,0,0);
    stopGridScroll();
    endGridFade();
    endScreenPress();
    // On the whole screen the pages fade away under the results. Not where a folder is being left for the
    // search that found it: its card has its own way out, which goes on (leaveGridFolder).
    const bool swap=!launcherUi.screenSwap.prepared&&leaveScreenContent();
    launcherUi.browserBounds=toolFinal;
    appSearch=true;
    launcherUi.gridWheelRemainder=0;
    if(launcherUi.gridTooltip)SendMessageW(launcherUi.gridTooltip,TTM_POP,0,0);
    ShowWindow(launcherUi.gridViewport,SW_HIDE);
    if(launcherUi.gridScroll)ShowWindow(launcherUi.gridScroll,SW_HIDE);
    if(GetFocus()!=find)SetFocus(find);
    if(swap)enterScreenContent(1,1,std::nullopt,ui::motion::change);
}

void App::endAppSearch() {
    if(toolList){
        if(GetFocus()==toolList)SetFocus(find);
        ShowWindow(toolList,SW_HIDE);
        SendMessageW(toolList,LB_RESETCONTENT,0,0);
    }
    appSearch=false;
    searchReveal.reset();searchRevealAmount=1.;
    endSearchSources();
    results.clear();
    searchRows.clear();
    latestSearch.clear();
    if(launcherScreen())return; // Its window never changed.
    MONITORINFO info{sizeof(info)};
    if(GetMonitorInfoW(MonitorFromWindow(tool,MONITOR_DEFAULTTONEAREST),&info)){
        const auto& work=info.rcWork;
        const int w=std::max(1,std::min(width(launcherUi.browserBounds),width(work)-lp(24)));
        const int h=std::max(1,std::min(height(launcherUi.browserBounds),height(work)-lp(24)));
        const int x=std::clamp(static_cast<int>(launcherUi.browserBounds.left),static_cast<int>(work.left),
            static_cast<int>(work.right)-w);
        const int y=std::clamp(static_cast<int>(launcherUi.browserBounds.top),static_cast<int>(work.top),
            static_cast<int>(work.bottom)-h);
        launcherUi.browserBounds={x,y,x+w,y+h};
    }
    resizeLauncher(launcherUi.browserBounds);
}

void App::fillResults() {
    // A closing window keeps the rows it shows. An input method owns the text until its composition ends.
    if(!find||toolClosing||composingLauncherText(find))return;
    const auto typed=windowText(find);
    if(toolType==Tool::apps&&typed.empty()){
        // The pages return with a short fade. A folder that the search found opens instead, and has prepared
        // its own arrival (openGridFolder).
        const bool back=appSearch&&!launcherUi.screenSwap.prepared&&leaveScreenContent(false);
        if(appSearch)endAppSearch();
        filterGrid();
        if(back)enterScreenContent(1,1,std::nullopt,ui::motion::change);
        return;
    }
    // The full-screen launcher only needs its results list once a search starts.
    if(launcherScreen()&&!toolList)buildSearchList();
    if(!toolList)return;
    if(toolType==Tool::apps&&!appSearch)beginAppSearch();
    const bool global=globalSearch();
    // What is searched for, and where: the text itself everywhere, what follows "@name " in the one place it
    // names, and nothing after ">", whose commands are rows of their own (pluginSearchRows).
    if(global)readSearchProviders(typed);
    const auto route=searchRoute(typed);
    const auto& query=route.query;
    const bool everywhere=route.target==PaletteTarget::all;
    const auto contains=[&](const AppItem& item){return matchesSearch(item.name,query);};
    std::vector<AppItem> found;
    const bool apps=everywhere||(route.target==PaletteTarget::apps&&!query.empty());
    if(apps&&toolType==Tool::apps){
        collectGridMatches(query);
        found=std::move(launcherUi.gridMatches);
        launcherUi.gridMatches.clear();
    }else if(apps&&query.empty()&&!recentApps.empty())found=recentApps;
    else if(apps){
        std::lock_guard lock(index.mutex);
        indexReady=index.ready;
        for(const auto& item:index.apps){
            if(contains(item))found.push_back(item);
            if(query.empty()&&found.size()>=8)break;
        }
    }else indexReady=true; // No app is searched for: an empty result is not one that waits for the list of them.
    if(!everywhere)std::erase_if(found,[](const AppItem& item){return item.kind!=AppKind::application;}); // "@app": no folders.
    // A refill for the same text (late apps or files) keeps the row the user moved to, and what was scrolled to.
    const bool refill=typed==latestSearch;
    const auto selected=refill?SendMessageW(toolList,LB_GETCURSEL,0,0):LB_ERR;
    const auto top=SendMessageW(toolList,LB_GETTOPINDEX,0,0);
    if(!refill){
        latestSearch=typed;
        searchSelectionExplicit=false;
    }
    if(!global)endSearchSources();
    else if(typed.empty()){if(!searchAsked.empty())endSearchSources();}
    else if(searchAsked!=typed)SetTimer(bar,searchAskTimer,125,nullptr);
    if(global&&!query.empty()&&route.target!=PaletteTarget::plugin){
        const auto better=[&](const AppItem& a,const AppItem& b){
            const auto priority=[&](std::wstring_view name){
                return equal(name,query)?0:equal(name.substr(0,query.size()),query)?1:2;
            };
            return priority(a.name)<priority(b.name);
        };
        // Sorted before the rest is cut off, so that the best match is never among it.
        if(toolType==Tool::search){
            std::ranges::stable_sort(found,better);
            if(found.size()>searchAppsMax)found.resize(searchAppsMax);
        }
        if(everywhere)for(auto& item:settingResults(query))found.push_back(std::move(item));
        if(toolType==Tool::search||launcherUi.gridOrder==launcher::Order::name)std::ranges::stable_sort(found,better);
        // Files found for an earlier text are not listed.
        if(searchAsked==typed&&paletteSearches(route,PaletteTarget::files))appendFileResults(query,found,18);
    }
    // After the built-in results, so that a late answer does not change which row comes first.
    searchRows=global?pluginSearchRows():std::vector<PluginSearchRow>{};
    for(const auto& row:searchRows)found.push_back({row.title,row.key,AppKind::plugin});
    const auto before=std::exchange(results,std::move(found));
    if(before.empty()&&!results.empty()&&appSearch&&gridMotionEnabled()&&!highContrast()){
        searchReveal=std::chrono::steady_clock::now();
        scheduleFrame();
        if(frameArmed)searchRevealAmount=0.;
        else searchReveal.reset();
    }
    const auto row=keptRow(before,selected,results,searchSelectionExplicit);
    // An answer that changes no row leaves the list, and a press on it, alone.
    const bool same=SendMessageW(toolList,LB_GETCOUNT,0,0)==static_cast<LRESULT>(results.size())&&
        std::ranges::equal(before,results,[](const AppItem& a,const AppItem& b){
            return a.kind==b.kind&&a.target==b.target&&a.name==b.name;});
    if(same){
        if(!results.empty()&&SendMessageW(toolList,LB_GETCURSEL,0,0)!=row)
            SendMessageW(toolList,LB_SETCURSEL,static_cast<WPARAM>(row),0);
    }else{
        searchHover=-1;
        const bool shown=(GetWindowLongPtrW(toolList,GWL_STYLE)&WS_VISIBLE)!=0;
        if(shown)SendMessageW(toolList,WM_SETREDRAW,FALSE,0);
        SendMessageW(toolList,LB_RESETCONTENT,0,0);
        for(const auto& item:results)SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.name.c_str()));
        if(!results.empty())SendMessageW(toolList,LB_SETCURSEL,static_cast<WPARAM>(row),0);
        // After the selection, which scrolls to its row. A chosen row that was in view stays in view.
        if(refill&&top>0)if(const auto kept=keptRow(before,top,results,true);kept>=0){
            RECT room{};
            GetClientRect(toolList,&room);
            const auto shows=[&,rows=std::max(1,height(room)/lp(launcher::searchRowHeight))](LRESULT from,LRESULT at){
                return at>=from&&at<from+rows;
            };
            if(!searchSelectionExplicit||row<0||!shows(top,selected)||shows(kept,row))
                SendMessageW(toolList,LB_SETTOPINDEX,static_cast<WPARAM>(kept),0);
        }
        if(shown)SendMessageW(toolList,WM_SETREDRAW,TRUE,0);
    }
    positionSearchResults();
    if(results.empty()&&GetFocus()==toolList)SetFocus(find);
    ShowWindow(toolList,results.empty()?SW_HIDE:SW_SHOWNA);
    InvalidateRect(toolList,nullptr,FALSE);
    InvalidateRect(tool,nullptr,FALSE);
}

// Keys must act on the text in the box, not on rows the search debounce has yet to replace.
void App::flushSearch() {
    if(windowText(find)==latestSearch)return;
    KillTimer(bar,searchTimer);fillResults();
}

void App::openResult() {
    if(!searchVisible()||!toolList||toolClosing||composingLauncherText(find)||windowText(find)!=latestSearch)return;
    const auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
    if(at<0||static_cast<size_t>(at)>=results.size())return;
    const auto item=results[at];
    if(runPaletteRow(item))return; // A command or a provider: nothing of it is a target to launch.
    if(item.kind==AppKind::folder)openGridFolder(item);
    else launchGridApp(item);
}
} // namespace dx
