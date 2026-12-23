#include "app/app.h"

namespace dx {
namespace {
constexpr int iconLoaders=3;
void buildIndex(Index& index,CatalogTarget& owner,std::stop_token stop) {
    const auto apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    try{
        if(SUCCEEDED(apartment)&&!stop.stop_requested()){
            const auto scanCatalog=[&]{
                // The two catalogs are independent, so the AppsFolder listing runs while the Start menu is read.
                std::vector<AppItem> apps;
                std::jthread listing([&apps,&owner,stop]{
                    const auto listingApartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                    try{apps=installedApps(stop);}
                    catch(...){owner.whileConnected([]{log(L"Installed app listing failed");});}
                    if(SUCCEEDED(listingApartment))CoUninitialize();
                });
                auto scan=scanStartMenu(stop);
                listing.join();
                if(stop.stop_requested())return;
                auto menu=startMenuApps(std::move(scan),apps);
                {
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
                    index.ready=true;
                }
                owner.post(appsReady);
                if(stop.stop_requested())return;
                // Loading one icon takes tens of milliseconds, so a few threads share the queue.
                const auto loadImages=[&index,&owner,stop] {
                    const auto loaderApartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                    try{
                        DockImages loader;
                        while(!stop.stop_requested()){
                            std::wstring target;
                            {
                                std::unique_lock lock(index.mutex);
                                if(!index.work.wait(lock,stop,[&index]{return !index.pending.empty();})||stop.stop_requested())break;
                                target=std::move(index.pending.front());
                                index.pending.pop_front();
                                if(index.images.contains(target))continue;
                            }
                            auto image=std::make_shared<DockImages::Image>(loader.load(target));
                            // A thread's first load can fail while the shell is still setting up its icon lists
                            // for other threads. The same load then succeeds, and a failure would be kept as a blank.
                            if(stop.stop_requested())break;
                            if(!image->pixels)*image=loader.load(target);
                            if(!image->pixels&&!stop.stop_requested()){
                                IconCache fallback(1);
                                if(auto handle=fallback.get(target,targetIcon))*image=loader.decode(handle);
                            }
                            {
                                std::lock_guard lock(index.mutex);
                                if(stop.stop_requested())break;
                                if(index.images.contains(target))continue; // Another thread finished it first.
                                if(index.cachedOrder.size()>=192){
                                    index.images.erase(index.cachedOrder.front());
                                    index.cachedOrder.pop_front();
                                }
                                index.images.emplace(target,std::move(image));
                                index.cachedOrder.push_back(target);
                                index.arrived.push_back(target);
                                if(!index.imagesPosted)index.imagesPosted=owner.post(gridImagesReady);
                            }
                        }
                    }catch(...){
                        owner.whileConnected([]{log(L"Icon loading failed");});
                    }
                    if(SUCCEEDED(loaderApartment))CoUninitialize();
                };
                std::vector<std::jthread> helpers;
                for(int i=1;i<iconLoaders&&!stop.stop_requested();++i){
                    try{helpers.emplace_back(loadImages);}catch(...){break;}
                }
                loadImages();
            };
            scanCatalog();
        }
    }catch(...){
        owner.whileConnected([]{log(L"App catalog or icon loading failed");});
    }
    if(SUCCEEDED(apartment))CoUninitialize();
    {
        std::lock_guard lock(index.mutex);
        index.ready=true;
    }
    if(!stop.stop_requested())owner.post(appsReady);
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
        lane.pendingQuery=(toolType==Tool::search||toolType==Tool::apps)&&input.size()>=2?input:std::wstring{};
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
    fileUnavailable=!filePending&&exact.result.items.empty()&&FAILED(substring.result.status);
    const size_t fileEnd=found.size()+most;
    for(const auto* lane:{&exact,&substring})for(const auto& match:lane->result.items){
        if(found.size()>=fileEnd)return;
        const auto duplicate=std::ranges::any_of(found,[&](const AppItem& item){
            return item.kind==AppKind::file&&item.target==match.path;
        });
        if(!duplicate)found.push_back({match.name,match.path,AppKind::file});
    }
}

void App::fillResults() {
    if(toolType==Tool::apps){if(!toolClosing)filterGrid(true);return;}
    // A closing window keeps the rows it shows; refilling would also ask plugins about text it gave up.
    if(!toolList||toolClosing)return;
    std::vector<AppItem> entries;
    {std::lock_guard lock(index.mutex);entries=index.apps;indexReady=index.ready;}
    const auto query=windowText(find);
    // A refill for the same query (late apps or files) keeps the row the user moved to.
    const auto selected=query==latestSearch?SendMessageW(toolList,LB_GETCURSEL,0,0):LB_ERR;
    const auto top=SendMessageW(toolList,LB_GETTOPINDEX,0,0);
    if(query!=latestSearch){
        latestSearch=query;
        searchSelectionExplicit=false;
        requestFiles(query);
    }
    const auto contains=[&](const std::wstring& text){return matchesSearch(text,query);};
    const auto before=std::exchange(results,{});
    if(query.empty()&&!recentApps.empty())results=recentApps;
    else{
        for(auto& item:entries){
            if(contains(item.name))results.push_back(std::move(item));
            if(results.size()>=(query.empty()?8u:24u))break;
        }
    }
    if(!query.empty()){
        for(auto& item:settingResults(query))results.push_back(std::move(item));
        appendFileResults(query,results,18);
    }
    // After the built-in results, so that a late answer does not change which row comes first.
    askSearchPlugins(query);
    searchRows=pluginSearchRows();
    for(const auto& row:searchRows)results.push_back({row.title,row.key,AppKind::plugin});
    SendMessageW(toolList,WM_SETREDRAW,FALSE,0);
    SendMessageW(toolList,LB_RESETCONTENT,0,0);
    for(auto& item:results)SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.name.c_str()));
    const auto row=keptRow(before,selected,results,searchSelectionExplicit);
    if(row>0)SendMessageW(toolList,LB_SETTOPINDEX,top,0);
    if(!results.empty())SendMessageW(toolList,LB_SETCURSEL,static_cast<WPARAM>(row),0);
    SendMessageW(toolList,WM_SETREDRAW,TRUE,0);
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
    if(!toolList||toolClosing||windowText(find)!=latestSearch)return;
    const auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
    if(at<0||static_cast<size_t>(at)>=results.size())return;
    const auto item=results[at];
    if(item.kind==AppKind::plugin){
        const auto* row=searchRow(item.target);
        if(row&&row->quickAction){
            runPluginQuickAction(row->plugin,row->id);
            refreshPluginSearch(); // The launcher stays, so that the row can say how it went.
        }else if(row&&plugins&&plugins->activateSearch(row->plugin,row->id,row->generation))closeTool();
        return;
    }
    if(!launchTarget(item.target))return;
    if(item.kind==AppKind::application){
        std::erase_if(recentApps,[&](const auto& prior){return equal(prior.target,item.target);});
        recentApps.insert(recentApps.begin(),item);
        if(recentApps.size()>8)recentApps.pop_back();
    }
    closeTool();
}
} // namespace dx
