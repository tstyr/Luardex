#include "app/app.h"

namespace dx {
namespace {
constexpr int iconLoaders=3;
constexpr int searchStatusHeight=27;
}
void App::indexApps() {
    if(searchIndexStarted)return;
    searchIndexStarted=true;
    indexWorker=std::jthread([this,owner=bar](std::stop_token stop) {
        const auto apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        try{
            if(SUCCEEDED(apartment)){
                // The two catalogs are independent, so the AppsFolder listing runs while the Start menu is read.
                std::vector<AppItem> apps;
                std::jthread listing([&apps]{
                    const auto listingApartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                    try{apps=installedApps();}catch(...){log(L"Installed app listing failed");}
                    if(SUCCEEDED(listingApartment))CoUninitialize();
                });
                auto scan=scanStartMenu();
                listing.join();
                auto menu=startMenuApps(std::move(scan),apps);
                {
                    std::lock_guard lock(index.mutex);
                    index.apps=std::move(apps);
                    index.menu=std::move(menu);
                    if(index.pending.empty()){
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
                    index.ready=true;
                }
                PostMessageW(owner,appsReady,0,0);
                // Loading one icon takes tens of milliseconds, so a few threads share the queue.
                const auto loadImages=[this,owner](std::stop_token stop) {
                    const auto loaderApartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                    try{
                        DockImages loader;
                        while(!stop.stop_requested()){
                            std::wstring target;
                            {
                                std::unique_lock lock(index.mutex);
                                if(!index.work.wait(lock,stop,[this]{return !index.pending.empty();}))break;
                                target=std::move(index.pending.front());
                                index.pending.pop_front();
                                if(index.images.contains(target))continue;
                            }
                            auto image=std::make_shared<DockImages::Image>(loader.load(target));
                            // A thread's first load can fail while the shell is still setting up its icon lists
                            // for other threads. The same load then succeeds, and a failure would be kept as a blank.
                            if(!image->pixels)*image=loader.load(target);
                            {
                                std::lock_guard lock(index.mutex);
                                if(index.images.contains(target))continue; // Another thread finished it first.
                                if(index.cachedOrder.size()>=192){
                                    index.images.erase(index.cachedOrder.front());
                                    index.cachedOrder.pop_front();
                                }
                                index.images.emplace(target,std::move(image));
                                index.cachedOrder.push_back(target);
                                index.arrived.push_back(target);
                                if(!index.imagesPosted)index.imagesPosted=PostMessageW(owner,gridImagesReady,0,0)!=FALSE;
                            }
                        }
                    }catch(...){
                        log(L"Icon loading failed");
                    }
                    if(SUCCEEDED(loaderApartment))CoUninitialize();
                };
                std::vector<std::jthread> helpers;
                for(int i=1;i<iconLoaders;++i){
                    try{helpers.emplace_back(loadImages);}catch(...){break;}
                }
                loadImages(stop);
                helpers.clear(); // Stops and joins them before this thread reports that it has finished.
            }
        }catch(...){
            log(L"App catalog or icon loading failed");
        }
        if(SUCCEEDED(apartment))CoUninitialize();
        {
            std::lock_guard lock(index.mutex);
            index.ready=true;
        }
        if(!stop.stop_requested())PostMessageW(owner,appsReady,0,0);
    });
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
        fileUnavailable=false;
    }
    // Exact names use a separate worker so a scan for an older partial query cannot delay them.
    const auto start=[state=async](AsyncFileSearch AsyncSurface::*member,FileSearchMode mode){
        std::thread([state,member,mode]{
            auto& lane=state.get()->*member;
            try{
                winrt::init_apartment();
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
                winrt::uninit_apartment();
            }catch(...){
                std::lock_guard lock(state->mutex);
                lane.running=false;
                lane.pendingQuery.clear();
                lane.result.status=E_FAIL;
                lane.completed=state->generation;
                if(state->owner)PostMessageW(state->owner,filesReady,0,0);
            }
        }).detach();
    };
    if(startExact)start(&AsyncSurface::exactFiles,FileSearchMode::exact);
    if(startSubstring)start(&AsyncSurface::substringFiles,FileSearchMode::substring);
}

void App::buildSearchList() {
    toolList=child(tool,L"LISTBOX",L"検索結果",setting+91,0,0,1,1,
        WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS,false);
    if(!toolList)return;
    searchHover=-1;
    SetWindowSubclass(toolList,scrollSkin,0,0);
    SetWindowSubclass(toolList,searchListSkin,1,reinterpret_cast<DWORD_PTR>(this));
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
    if(launcherStarted)bounds.top+=static_cast<int>((1-launcherAlpha)*lp(10));
    SetWindowPos(tool,nullptr,bounds.left,bounds.top,w,h,SWP_NOACTIVATE|SWP_NOZORDER);
}

void App::positionSearchResults() {
    const RECT anchor=appSearch?browserBounds:toolFinal;
    MONITORINFO monitorInfo{sizeof(monitorInfo)};
    const auto work=GetMonitorInfoW(MonitorFromWindow(tool,MONITOR_DEFAULTTONEAREST),&monitorInfo)?monitorInfo.rcWork:screen.rcWork;
    const int w=std::max(1,std::min(lp(668),width(work)-lp(24)));
    const int rows=static_cast<int>(std::clamp(results.size(),size_t{1},size_t{launcher::searchRows}));
    const int statusHeight=filePending||fileUnavailable?lp(searchStatusHeight):0;
    const int maxHeight=std::max(1,height(work)-lp(24));
    const auto top=launcher::measureChrome(w,maxHeight,static_cast<int>(launcherScale()),
        !gridFolders.empty(),appSearch&&!launcherCaption().empty(),true,toolType==Tool::search).listTop;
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
    const auto highlight=highContrast()?colors.hover:ui::mix(colors.raised,colors.accent,.16);
    const auto face=selected?highlight:hover?colors.raised:CLR_INVALID;
    const auto fade=[&](COLORREF color){return ui::mix(launcherBackground(),color,.72+.28*searchRevealAmount);};
    if(selected||hover||focus)ui::card(dc,row,lp(10),face==CLR_INVALID?CLR_INVALID:fade(face),
        focus||highContrast()?colors.focus:CLR_INVALID);
    OffsetRect(&row,0,static_cast<int>((1.-searchRevealAmount)*lp(4)));

    const PluginSearchRow* provided=nullptr;
    std::wstring_view kind;
    switch(entry.kind){
    case AppKind::application:kind=L"アプリ";break;
    case AppKind::file:kind=L"ファイル";break;
    case AppKind::settings:kind=L"Windows 設定";break;
    case AppKind::folder:kind=L"フォルダー";break;
    case AppKind::plugin:kind=L"プラグイン";provided=searchRow(entry.target);break;
    }
    const auto icon=symbolAt(row.left+lp(12),row.top+(height(row)-lp(23))/2,lp(23));
    if(entry.kind==AppKind::settings)ui::icon(dc,Glyph::settings,icon,colors.quiet);
    else if(provided&&provided->glyph){
        const wchar_t glyph[]{provided->glyph,0};
        ui::label(dc,glyph,icon,launcherFont(pluginIconFont),colors.accent,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
    }else if(entry.kind==AppKind::plugin)ui::icon(dc,Glyph::apps,icon,colors.quiet);
    else drawLauncherIcon(dc,entry,icon);

    const int right=row.right-lp(selected?32:13);
    const int tagWidth=ui::textWidth(kind,launcherFont(smallFont))+lp(3);
    const int nameLeft=icon.right+lp(12);
    const int nameRight=std::max(nameLeft+1,right-tagWidth-lp(16));
    RECT name{nameLeft,row.top,nameRight,row.bottom};
    if(provided&&!provided->secondary.empty())name.bottom=row.top+lp(23);
    surfaceText(dc,entry.name,name,launcherFont(font),fade(colors.text));
    if(name.bottom!=row.bottom)
        surfaceText(dc,provided->secondary,{name.left,name.bottom-lp(2),name.right,row.bottom},launcherFont(smallFont),fade(colors.quiet));
    surfaceText(dc,kind,{right-tagWidth,row.top,right,row.bottom},launcherFont(smallFont),highContrast()&&selected?colors.text:fade(colors.quiet));
    if(selected)ui::icon(dc,Glyph::chevron,symbolAt(row.right-lp(22),row.top+(height(row)-lp(13))/2,lp(13)),colors.accent);
}

void App::fillResults() {
    // A closing window keeps the rows it shows. An IME owns the text until composition ends.
    if(!toolList||!find||toolClosing||composingLauncherText(find))return;
    const auto query=windowText(find);
    if(toolType==Tool::apps&&query.empty()){
        if(appSearch){
            if(GetFocus()==toolList)SetFocus(find);
            ShowWindow(toolList,SW_HIDE);
            appSearch=false;
            searchReveal.reset();searchRevealAmount=1.;
            endPluginSearch();
            requestFiles({});
            results.clear();
            searchRows.clear();
            latestSearch.clear();
            MONITORINFO info{sizeof(info)};
            if(GetMonitorInfoW(MonitorFromWindow(tool,MONITOR_DEFAULTTONEAREST),&info)){
                const auto& work=info.rcWork;
                const int w=std::max(1,std::min(width(browserBounds),width(work)-lp(24)));
                const int h=std::max(1,std::min(height(browserBounds),height(work)-lp(24)));
                const int x=std::clamp(static_cast<int>(browserBounds.left),static_cast<int>(work.left),
                    static_cast<int>(work.right)-w);
                const int y=std::clamp(static_cast<int>(browserBounds.top),static_cast<int>(work.top),
                    static_cast<int>(work.bottom)-h);
                browserBounds={x,y,x+w,y+h};
            }
            resizeLauncher(browserBounds);
        }
        filterGrid();
        return;
    }
    if(toolType==Tool::apps&&!appSearch){
        browserBounds=toolFinal;
        appSearch=true;
        stopGridScroll();
        if(gridTooltip)SendMessageW(gridTooltip,TTM_POP,0,0);
        ShowWindow(gridViewport,SW_HIDE);
        if(gridScroll)ShowWindow(gridScroll,SW_HIDE);
        if(GetFocus()!=find)SetFocus(find);
    }
    const bool global=globalSearch();
    std::vector<AppItem> entries;
    if(toolType==Tool::apps){
        collectGridMatches(query);
        entries=std::move(gridMatches);
    }else{
        std::lock_guard lock(index.mutex);
        entries=index.apps;
        indexReady=index.ready;
    }
    // A refill for the same query (late apps or files) keeps the row the user moved to.
    const auto selected=query==latestSearch?SendMessageW(toolList,LB_GETCURSEL,0,0):LB_ERR;
    const auto top=SendMessageW(toolList,LB_GETTOPINDEX,0,0);
    if(query!=latestSearch){
        latestSearch=query;
        searchSelectionExplicit=false;
        requestFiles(global?query:std::wstring{});
    }
    const std::array<AppItem,6> settings{
        AppItem{L"Windows の設定",L"ms-settings:",AppKind::settings},AppItem{L"サウンドの設定",L"ms-settings:sound",AppKind::settings},
        AppItem{L"通知の設定",L"ms-settings:notifications",AppKind::settings},AppItem{L"Wi-Fi の設定",L"ms-settings:network-wifi",AppKind::settings},
        AppItem{L"ディスプレイの設定",L"ms-settings:display",AppKind::settings},AppItem{L"Bluetooth の設定",L"ms-settings:bluetooth",AppKind::settings}};
    const auto contains=[&](const std::wstring& text){return matchesSearch(text,query);};
    const auto before=std::exchange(results,{});
    if(toolType==Tool::apps)results=std::move(entries);
    else if(query.empty()&&!recentApps.empty())results=recentApps;
    else{
        for(auto& item:entries){
            if(contains(item.name))results.push_back(std::move(item));
            if(results.size()>=(query.empty()?8u:24u))break;
        }
    }
    if(global&&!query.empty()){
        for(auto& item:settings)if(contains(item.name))results.push_back(item);
        if(toolType==Tool::search||gridOrder==launcher::Order::name){
            const auto priority=[&](const AppItem& item){
                const std::wstring_view name=item.name;
                return equal(name,query)?0:equal(name.substr(0,query.size()),query)?1:2;
            };
            std::stable_sort(results.begin(),results.end(),[&](const AppItem& a,const AppItem& b){
                return priority(a)<priority(b);
            });
        }
        if(async&&query.size()>=2){
            std::lock_guard lock(async->mutex);
            const auto& exact=async->exactFiles;
            const auto& substring=async->substringFiles;
            filePending=exact.completed!=async->generation||substring.completed!=async->generation;
            fileUnavailable=!filePending&&exact.result.items.empty()&&FAILED(substring.result.status);
            const size_t fileEnd=results.size()+18;
            const auto appendFiles=[&](const FileQueryResult& found){
                for(const auto& match:found.items){
                    if(results.size()>=fileEnd)break;
                    const auto duplicate=std::ranges::any_of(results,[&](const AppItem& item){
                        return item.kind==AppKind::file&&item.target==match.path;
                    });
                    if(!duplicate)results.push_back({match.name,match.path,AppKind::file});
                }
            };
            appendFiles(exact.result);
            appendFiles(substring.result);
        }
    }
    // After the built-in results, so that a late answer does not change which row comes first.
    if(global)askSearchPlugins(query);
    else endPluginSearch();
    searchRows=pluginSearchRows();
    for(const auto& row:searchRows)results.push_back({row.title,row.key,AppKind::plugin});
    if(before.empty()&&!results.empty()&&appSearch&&gridMotionEnabled()&&!highContrast()){
        searchReveal=std::chrono::steady_clock::now();
        scheduleFrame();
        if(frameArmed)searchRevealAmount=0.;
        else searchReveal.reset();
    }
    searchHover=-1;
    const bool shown=(GetWindowLongPtrW(toolList,GWL_STYLE)&WS_VISIBLE)!=0;
    if(shown)SendMessageW(toolList,WM_SETREDRAW,FALSE,0);
    SendMessageW(toolList,LB_RESETCONTENT,0,0);
    for(auto& item:results)SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.name.c_str()));
    const auto row=keptRow(before,selected,results,searchSelectionExplicit);
    const auto oldTop=searchSelectionExplicit?keptRow(before,top,results,true):-1;
    if(oldTop>=0)SendMessageW(toolList,LB_SETTOPINDEX,oldTop,0);
    if(!results.empty())SendMessageW(toolList,LB_SETCURSEL,static_cast<WPARAM>(row),0);
    if(shown)SendMessageW(toolList,WM_SETREDRAW,TRUE,0);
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
    if(item.kind==AppKind::plugin){
        const auto* row=searchRow(item.target);
        if(row&&plugins&&plugins->activateSearch(row->plugin,row->id,row->generation))closeTool();
        return;
    }
    if(item.kind==AppKind::folder)openGridFolder(item);
    else launchGridApp(item);
}
} // namespace dx
