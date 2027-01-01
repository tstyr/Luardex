// What the plugin store does and what the installed list learns from the list of published plugins. The list and the
// sizes are read on galleryWork, away from this thread; a listed plugin is fetched on packageWork
// (plugin_packages.cpp). Nothing runs while neither the store nor the plugin page is open.
#include "app/app.h"
#include "app/tool/plugin_list_cache.h"
#include "plugins/plugin_gallery_source.h"

namespace dx {
bool App::galleryAvailable() const { return !safe&&!exercise&&reviewAssets.empty()&&!pluginFolder().empty(); }
// Apart from galleryAvailable(): the sizes of the installed plugins are counted without a list as well.
bool App::galleryOffered() const { return galleryAvailable()&&pluginGalleryUsable(); }
// The rows about a fetch, or about files being replaced or removed, are taken out of both pages: nothing stays on
// after the work, also where a rebuild has to wait, and no empty band is left.
void App::clearPackageLines() {
    const auto clear=[](std::vector<SettingsRow>& rows){
        bool removed=false;
        for(auto row=rows.begin();row!=rows.end();){
            const int id=row->controls.empty()?0:GetDlgCtrlID(row->controls.front())-setting;
            if(id!=galleryProgress&&id!=pluginChangingNote){++row;continue;}
            for(const HWND control:row->controls)DestroyWindow(control);
            row=rows.erase(row);
            removed=true;
        }
        return removed;
    };
    if(pluginSettingsOpen()&&settingsBody.window&&clear(settingsRows))layoutSettings();
    if(storeOpen()&&storeBody.window&&clear(storeRows))layoutStoreWindow();
}

// Written into the lines that are there, so that nothing moves.
void App::showGalleryNotice() {
    if(!storeBody.window)return;
    const auto notice=pluginGalleryNoticeWhileComposing(pluginPage.gallery.list,pluginPage.gallery.fetch.loading());
    const auto show=[&](int id,const std::wstring& value){
        const auto text=GetDlgItem(storeBody.window,setting+id);
        if(!text||windowText(text)==value)return;
        SetWindowTextW(text,value.c_str());
        InvalidateRect(text,nullptr,FALSE);
    };
    show(galleryStatus,notice.title);
    show(galleryStatusHint,notice.next);
}

void App::requestGalleryList(PluginGalleryFetch::List wanted) {
    if(exiting||!(wanted==PluginGalleryFetch::List::server?galleryOffered():galleryAvailable()))return;
    pluginPage.gallery.fetch.want(wanted);
    startGalleryList();
}
void App::startGalleryList() {
    if(exiting)return;
    const auto job=pluginPage.gallery.fetch.start();
    if(job==PluginGalleryFetch::List::none)return;
    const bool server=job==PluginGalleryFetch::List::server;
    const auto broken=[this,server]{
        log(L"Plugin list work broke off");
        RegistryLoad load;
        load.error=L"一覧を読めませんでした。";
        load.failure=RegistryFailure::storage;
        pluginPage.gallery.list=std::move(load);
        pluginPage.gallery.asked|=server;
        pluginPage.gallery.sized=true;
        pluginPage.stale=storeStale=true; // The page can be in the middle of being built: the tick places it.
    };
    const auto work=[this,server,profile=dataPath(),folder=pluginFolder()](std::stop_token stop)
        ->PluginPackageWork::Answer{
        if(stop.stop_requested())return {};
        auto load=server?pluginGalleryList(profile,stop):pluginGalleryKept(profile);
        auto sizes=pluginInstalledSizes(folder,stop);
        if(stop.stop_requested())return {};
        return [this,server,load=std::move(load),sizes=std::move(sizes)]() mutable {
            // The kept copy does not take the place of what the server was asked for.
            if(server||!pluginPage.gallery.asked)pluginPage.gallery.list=std::move(load);
            pluginPage.gallery.asked|=server;
            pluginPage.gallery.sizes=std::move(sizes);
            pluginPage.gallery.sized=true;
            // Without a list only the sizes are new. They are placed as they are: a rebuild here would cut off the
            // fade of the page that has just been opened. The store shows no sizes.
            if(!server&&!(pluginPage.gallery.list&&pluginPage.gallery.list->index)){
                showPluginSizes();
                storeStale=true;
                refreshStoreWindow();
                return;
            }
            pluginPage.stale=storeStale=true;
            refreshPluginPage();
            refreshStoreWindow();
        };
    };
    const auto failed=[this,broken]{
        broken();
        refreshPluginPage();
        refreshStoreWindow();
    };
    if(galleryWork.start(bar,pluginGalleryReady,work,failed))return;
    pluginPage.gallery.fetch.listDone();
    broken();
}
// From the message of the work, which the regular tick sends again if it was lost or came too early.
void App::galleryWorkAnswered() {
    if(exiting||!galleryWork.answered())return;
    if((settingsOpen()&&!IsWindowEnabled(tool))||(storeOpen()&&!IsWindowEnabled(storeWindow)))return; // Not under a question.
    // The release that waits for the list makes the page again around the box, which must not move under words being
    // composed. The list itself does not: until they are committed only its line changes (showGalleryNotice).
    if(pluginPage.gallery.checkWaiting&&storeOpen()&&storeSearchEdit&&composingLauncherText(storeSearchEdit))return;
    const auto answer=galleryWork.take();
    if(pluginPage.gallery.fetch.listDone()&&answer)answer();
    startGalleryList();
    if(pluginPage.gallery.checkWaiting&&!pluginPage.gallery.fetch.reading())checkGitHubRelease();
}
// Neither the store nor the page of the installed plugins is left: the transfers are told to stop, and nobody waits
// for them.
void App::leaveGallery() {
    const auto stop=pluginPage.gallery.leave();
    if(stop.list)galleryWork.stop();
    if(stop.get)stopPluginFetch();
}
void App::leaveStore() {
    storeTab=StoreTab::catalog;
    storeStale=false;
    if(!pluginSettingsOpen()){
        leaveGallery();
        return;
    }
    const auto stop=pluginPage.gallery.leaveStore(fetchFromStore);
    if(stop.list)galleryWork.stop();
    if(stop.get)stopPluginFetch();
    if(exiting)return;
    // The installed plugins go on with the kept list and the sizes, also where only the store had asked.
    if((!pluginPage.gallery.list||!pluginPage.gallery.sized)&&!pluginPage.gallery.fetch.busy())requestGalleryList(PluginGalleryFetch::List::disk);
    if(stop.list||stop.get){
        pluginPage.stale=true;
        refreshPluginPage();
    }
}
void App::leavePluginSettings() {
    if(!storeOpen()){
        leaveGallery();
        return;
    }
    if(fetchFromStore||!pluginPage.gallery.fetch.dropGet())return; // What the store is waiting for goes on.
    stopPluginFetch();
    storeStale=true;
    refreshStoreWindow();
}
void App::stopPluginFetch() {
    packageWork.stop();
    // Nothing is waited for any more, though the transfer may take a while to notice. At exit the bar is going.
    if(!exiting)setActivity({});
    notePackageWork(L"取得を取り消しています…");
}
PluginInstalledMap App::installedPlugins(const std::vector<PluginManifestResult>& found) const {
    PluginInstalledMap installed;
    for(const auto& each:found)if(each.manifest)installed[each.manifest->id].version=each.manifest->version;
    for(const auto& id:cfg.plugins)installed[id].on=true;
    return installed;
}
PluginInstalledMap App::installedPlugins() const {
    const auto folder=pluginFolder();
    return installedPlugins(folder.empty()?std::vector<PluginManifestResult>{}:discoverPlugins(folder));
}
std::wstring App::pluginSizeLine(const std::wstring& id) const {
    const auto found=pluginPage.gallery.sizes.find(id);
    if(found==pluginPage.gallery.sizes.end())return uiText(L"容量 確認中");
    const auto size=pluginSizeLabel(found->second.bytes);
    if(cfg.englishInterface)return (found->second.more?L"Size: at least ":L"Size: ")+size;
    return L"容量 "+size+(found->second.more?L" 以上":L"");
}
void App::showPluginSizes() {
    if(!pluginSettingsOpen()||!settingsBody.window)return;
    for(size_t row=0;row<pluginPage.rows.size();++row)
        if(const auto text=GetDlgItem(settingsBody.window,setting+pluginSizeText+static_cast<int>(row))){
            SetWindowTextW(text,pluginSizeLine(pluginPage.rows[row]).c_str());
            InvalidateRect(text,nullptr,FALSE);
        }
}
// A rebuild can take away the button that was pressed: the keyboard then goes on from a neighbour.
void App::keepPluginFocus(int fallback) {
    if(!tool||!settingsBody.window||IsChild(tool,GetFocus()))return;
    if(const auto control=GetDlgItem(settingsBody.window,setting+fallback);control&&IsWindowEnabled(control)){
        SetFocus(control);
        ensureSettingVisible(control);
    }
}
// The version to get for this id, from the list that is shown now. Empty when there is none.
std::wstring App::listedVersion(const std::wstring& id) const {
    if(!pluginPage.gallery.list||!pluginPage.gallery.list->index)return {};
    const auto installed=installedPlugins();
    const auto have=installed.find(id);
    for(const auto& plugin:pluginPage.gallery.list->index->plugins){
        if(plugin.id!=id)continue;
        const auto row=pluginStoreRow(pluginGalleryRow(plugin,have==installed.end()?nullptr:&have->second));
        return row.gets()?row.version->version:std::wstring{};
    }
    return {};
}
HWND App::pluginSearchBox() const { return storeOpen()?storeSearchEdit:nullptr; }
// What the buttons of the store do, and the update of an installed plugin on the page of the settings.
bool App::handlePluginGallery(int id) {
    // A listed plugin is got by what the files say then (listedVersion), so the page made next has to show the same.
    // Reloading the list asks for what is installed as well.
    if((id>=galleryGet&&id<galleryGet+static_cast<int>(pluginGalleryPageSize))||
        (id>=pluginUpdate&&id<pluginUpdate+pluginListLimit)||id==galleryReload)forgetPluginList();
    if(id==pluginViewGallery||id==pluginViewDirect){
        showStoreTab(id==pluginViewDirect?StoreTab::direct:StoreTab::catalog);
        return true;
    }
    if(id==galleryToInstalled){
        openSettingsPage(pluginsPage);
        return true;
    }
    if(id==galleryUpdates){
        openSettingsPage(aboutPage);
        return true;
    }
    if(id==galleryReload){
        requestGalleryList(PluginGalleryFetch::List::server);
        rebuildStore();
        keepStoreFocus(pluginViewGallery);
        return true;
    }
    if(id==galleryQueryApply){
        if(const auto box=pluginSearchBox())pluginPage.gallery.query=windowText(box);
        pluginPage.gallery.page=0;
        rebuildStore();
        return true;
    }
    if(const auto categories=pluginStoreCategories();id>=galleryPill&&id<=galleryPill+static_cast<int>(categories.size())){
        // Words that were typed are applied with it: the box keeps showing them.
        if(const auto box=pluginSearchBox())pluginPage.gallery.query=windowText(box);
        pluginPage.gallery.category=id==galleryPill?std::wstring{}:std::wstring(categories[static_cast<size_t>(id-galleryPill)-1]);
        pluginPage.gallery.page=0;
        pluginPage.gallery.detail.clear();
        rebuildStore();
        return true;
    }
    if(id==githubCheck){
        checkGitHubRelease();
        keepStoreFocus(githubField);
        return true;
    }
    if(id>=githubGet&&id<githubGet+static_cast<int>(storeAssetLimit)){
        getGitHubAsset(static_cast<size_t>(id-githubGet));
        keepStoreFocus(githubField);
        return true;
    }
    if(id==galleryHomepage||id==gallerySource||id==githubReleasePage){
        std::wstring address;
        if(id==githubReleasePage){
            if(pluginPage.gallery.release&&pluginPage.gallery.release->release)
                address=githubRepositoryUrl(pluginPage.gallery.release->release->name())+L"/releases";
        }else if(pluginPage.gallery.list&&pluginPage.gallery.list->index)
            for(const auto& plugin:pluginPage.gallery.list->index->plugins)if(plugin.id==pluginPage.gallery.detail)
                address=id==galleryHomepage?plugin.homepage:githubRepositoryUrl(plugin.repository);
        // Both were read with the rules for a plain https address; asked again where it is handed to Windows.
        if(storeHomepageUrl(address))launchTarget(address);
        return true;
    }
    if(id==galleryClear){
        pluginPage.gallery.query.clear();
        pluginPage.gallery.category.clear();
        pluginPage.gallery.page=0;
        // The box is kept through the rebuild, so it is emptied here.
        if(const auto box=pluginSearchBox())SetWindowTextW(box,L"");
        rebuildStore();
        keepStoreFocus(galleryQueryField);
        return true;
    }
    if(id==galleryPrevious||id==galleryNext){
        if(id==galleryNext)++pluginPage.gallery.page;
        else if(pluginPage.gallery.page)--pluginPage.gallery.page;
        pluginPage.gallery.detail.clear();
        storeBody.scroll=0;
        rebuildStore();
        // At the first or last page the button that was pressed is gone.
        keepStoreFocus(id==galleryNext?galleryPrevious:galleryNext);
        return true;
    }
    const auto row=[&](int first,const std::vector<std::wstring>& ids)->std::wstring {
        const int at=id-first;
        return at>=0&&at<static_cast<int>(ids.size())?ids[static_cast<size_t>(at)]:std::wstring{};
    };
    if(const auto target=row(galleryOpen,pluginPage.gallery.rows);!target.empty()){
        pluginPage.gallery.detail=pluginPage.gallery.detail==target?std::wstring{}:target;
        rebuildStore();
        return true;
    }
    if(const auto target=row(galleryGet,pluginPage.gallery.rows);!target.empty()){
        if(const auto version=listedVersion(target);!version.empty())getListedPlugin(target,version,true);
        else rebuildStore(); // It changed since the page was built.
        keepStoreFocus(galleryOpen+(id-galleryGet));
        return true;
    }
    const auto target=row(pluginUpdate,pluginPage.rows);
    if(target.empty())return false;
    if(const auto version=listedVersion(target);!version.empty())getListedPlugin(target,version,false);
    else buildTool();
    keepPluginFocus(pluginToggle+(id-pluginUpdate));
    // The lines stand where the pressed button was; all of them are brought into view.
    if(settingsBody.window)
        if(const HWND line=GetDlgItem(settingsBody.window,setting+galleryProgressHint))ensureSettingVisible(line);
    return true;
}
} // namespace dx
