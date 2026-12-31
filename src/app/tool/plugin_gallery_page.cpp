// The gallery of the plugin page and what the installed list learns from the list of published plugins. The list
// and the sizes are read on galleryWork, away from this thread; a listed plugin is fetched on packageWork
// (plugin_packages.cpp). Nothing runs while the plugin page is not open.
#include "app/app.h"
#include "plugins/plugin_gallery_source.h"

namespace dx {
bool App::galleryAvailable() const { return !safe&&!exercise&&reviewAssets.empty()&&!pluginFolder().empty(); }
// Apart from galleryAvailable(): the sizes of the installed plugins are counted without a list as well.
bool App::galleryOffered() const { return galleryAvailable()&&pluginGalleryUsable(); }
// The rows about a fetch, or about files being replaced or removed, are taken out of the page: nothing stays on
// after the work, also where a rebuild has to wait, and no empty band is left.
void App::clearPackageLines() {
    if(!settingsOpen()||page!=pluginsPage||!settingsBody.window)return;
    bool removed=false;
    for(auto row=settingsRows.begin();row!=settingsRows.end();){
        const int id=row->controls.empty()?0:GetDlgCtrlID(row->controls.front())-setting;
        if(id!=galleryProgress&&id!=pluginChangingNote){++row;continue;}
        for(const HWND control:row->controls)DestroyWindow(control);
        row=settingsRows.erase(row);
        removed=true;
    }
    if(removed)layoutSettings();
}

// Written into the lines that are there, so that nothing moves.
void App::showGalleryNotice() {
    if(!settingsBody.window)return;
    const auto notice=pluginGalleryNoticeWhileComposing(gallery.list,gallery.fetch.loading());
    const auto show=[&](int id,const std::wstring& value){
        const auto text=GetDlgItem(settingsBody.window,setting+id);
        if(!text||windowText(text)==value)return;
        SetWindowTextW(text,value.c_str());
        InvalidateRect(text,nullptr,TRUE);
    };
    show(galleryStatus,notice.title);
    show(galleryStatusHint,notice.next);
}

void App::requestGalleryList(PluginGalleryFetch::List wanted) {
    if(exiting||!(wanted==PluginGalleryFetch::List::server?galleryOffered():galleryAvailable()))return;
    gallery.fetch.want(wanted);
    startGalleryList();
}
void App::startGalleryList() {
    if(exiting)return;
    const auto job=gallery.fetch.start();
    if(job==PluginGalleryFetch::List::none)return;
    const bool server=job==PluginGalleryFetch::List::server;
    const auto broken=[this,server]{
        log(L"Plugin list work broke off");
        RegistryLoad load;
        load.error=L"一覧を読めませんでした。";
        load.failure=RegistryFailure::storage;
        gallery.list=std::move(load);
        gallery.asked|=server;
        gallery.sized=true;
        pluginPageStale=true; // The page can be in the middle of being built: the tick places it.
    };
    const auto work=[this,server,profile=dataPath(),folder=pluginFolder()](std::stop_token stop)
        ->PluginPackageWork::Answer{
        if(stop.stop_requested())return {};
        auto load=server?pluginGalleryList(profile,stop):pluginGalleryKept(profile);
        auto sizes=pluginInstalledSizes(folder,stop);
        if(stop.stop_requested())return {};
        return [this,server,load=std::move(load),sizes=std::move(sizes)]() mutable {
            // The kept copy does not take the place of what the server was asked for.
            if(server||!gallery.asked)gallery.list=std::move(load);
            gallery.asked|=server;
            gallery.sizes=std::move(sizes);
            gallery.sized=true;
            // Without a list only the sizes are new. They are placed as they are: a rebuild here would cut off the
            // fade of the page that has just been opened.
            if(!server&&!(gallery.list&&gallery.list->index)){
                showPluginSizes();
                return;
            }
            pluginPageStale=true;
            refreshPluginPage();
        };
    };
    const auto failed=[this,broken]{
        broken();
        refreshPluginPage();
    };
    if(galleryWork.start(bar,pluginGalleryReady,work,failed))return;
    gallery.fetch.listDone();
    broken();
}
// From the message of the work, which the regular tick sends again if it was lost or came too early.
void App::galleryWorkAnswered() {
    if(exiting||!galleryWork.answered())return;
    if(settingsOpen()&&!IsWindowEnabled(tool))return; // Not under a question.
    const auto answer=galleryWork.take();
    if(gallery.fetch.listDone()&&answer)answer();
    startGalleryList();
    if(gallery.checkWaiting&&!gallery.fetch.reading())checkGitHubRelease();
}
// The settings close, or another page is shown: the transfers are told to stop, and nobody waits for them.
void App::leaveGallery() {
    const auto stop=gallery.leave();
    if(stop.list)galleryWork.stop();
    if(!stop.get)return;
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
    const auto found=gallery.sizes.find(id);
    if(found==gallery.sizes.end())return L"容量 確認中";
    return L"容量 "+pluginSizeLabel(found->second.bytes)+(found->second.more?L" 以上":L"");
}
void App::showPluginSizes() {
    if(!settingsOpen()||page!=pluginsPage||!gallery.installedShown()||!settingsBody.window)return;
    for(size_t row=0;row<pluginRows.size();++row)
        if(const auto text=GetDlgItem(settingsBody.window,setting+pluginSizeText+static_cast<int>(row))){
            SetWindowTextW(text,pluginSizeLine(pluginRows[row]).c_str());
            InvalidateRect(text,nullptr,TRUE);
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
    if(!gallery.list||!gallery.list->index)return {};
    const auto installed=installedPlugins();
    const auto have=installed.find(id);
    for(const auto& plugin:gallery.list->index->plugins){
        if(plugin.id!=id)continue;
        const auto row=pluginStoreRow(pluginGalleryRow(plugin,have==installed.end()?nullptr:&have->second));
        return row.gets()?row.version->version:std::wstring{};
    }
    return {};
}
HWND App::pluginSearchBox() const {
    return page==pluginsPage&&settingsBody.window&&!gallery.installedShown()?
        GetDlgItem(settingsBody.window,setting+(gallery.shown?galleryQueryField:githubField)):nullptr;
}
bool App::handlePluginGallery(int id) {
    if(id==pluginViewInstalled||id==pluginViewGallery||id==pluginViewDirect||id==galleryToInstalled){
        const bool shown=id==pluginViewGallery&&galleryOffered(),direct=id==pluginViewDirect&&galleryOffered();
        if(gallery.shown==shown&&gallery.direct==direct)return true;
        gallery.shown=shown;
        gallery.direct=direct;
        gallery.checkWaiting=false;
        gallery.detail.clear();
        pluginEditId.clear();
        pluginEditWidget.clear();
        settingsBody.scroll=0;
        buildTool();
        keepPluginFocus(shown?pluginViewGallery:direct?pluginViewDirect:pluginViewInstalled);
        return true;
    }
    if(id==galleryReload){
        requestGalleryList(PluginGalleryFetch::List::server);
        rebuildPluginPage();
        keepPluginFocus(pluginViewGallery);
        return true;
    }
    if(id==galleryQueryApply){
        if(const auto control=GetDlgItem(settingsBody.window,setting+galleryQueryField))
            gallery.query=windowText(control);
        gallery.page=0;
        rebuildPluginPage();
        return true;
    }
    if(const auto categories=pluginStoreCategories();id>=galleryPill&&id<=galleryPill+static_cast<int>(categories.size())){
        // Words that were typed are applied with it: the box keeps showing them.
        if(const auto box=pluginSearchBox())gallery.query=windowText(box);
        gallery.category=id==galleryPill?std::wstring{}:std::wstring(categories[static_cast<size_t>(id-galleryPill)-1]);
        gallery.page=0;
        gallery.detail.clear();
        rebuildPluginPage();
        return true;
    }
    if(id==githubCheck){
        checkGitHubRelease();
        keepPluginFocus(githubField);
        return true;
    }
    if(id>=githubGet&&id<githubGet+static_cast<int>(storeAssetLimit)){
        getGitHubAsset(static_cast<size_t>(id-githubGet));
        keepPluginFocus(githubField);
        return true;
    }
    if(id==galleryHomepage||id==gallerySource||id==githubReleasePage){
        std::wstring address;
        if(id==githubReleasePage){
            if(gallery.release&&gallery.release->release)
                address=githubRepositoryUrl(gallery.release->release->name())+L"/releases";
        }else if(gallery.list&&gallery.list->index)
            for(const auto& plugin:gallery.list->index->plugins)if(plugin.id==gallery.detail)
                address=id==galleryHomepage?plugin.homepage:githubRepositoryUrl(plugin.repository);
        // Both were read with the rules for a plain https address; asked again where it is handed to Windows.
        if(storeHomepageUrl(address))launchTarget(address);
        return true;
    }
    if(id==galleryClear){
        gallery.query.clear();
        gallery.category.clear();
        gallery.page=0;
        // The box is kept through the rebuild, so it is emptied here.
        if(const auto control=GetDlgItem(settingsBody.window,setting+galleryQueryField))SetWindowTextW(control,L"");
        rebuildPluginPage();
        keepPluginFocus(galleryQueryField);
        return true;
    }
    if(id==galleryPrevious||id==galleryNext){
        if(id==galleryNext)++gallery.page;
        else if(gallery.page)--gallery.page;
        gallery.detail.clear();
        settingsBody.scroll=0;
        rebuildPluginPage();
        // At the first or last page the button that was pressed is gone.
        keepPluginFocus(id==galleryNext?galleryPrevious:galleryNext);
        return true;
    }
    if(id==galleryUpdates){
        page=aboutPage;
        buildTool();
        return true;
    }
    const auto row=[&](int first,const std::vector<std::wstring>& ids)->std::wstring {
        const int at=id-first;
        return at>=0&&at<static_cast<int>(ids.size())?ids[static_cast<size_t>(at)]:std::wstring{};
    };
    if(const auto target=row(galleryOpen,gallery.rows);!target.empty()){
        gallery.detail=gallery.detail==target?std::wstring{}:target;
        rebuildPluginPage();
        return true;
    }
    auto target=row(galleryGet,gallery.rows);
    if(target.empty())target=row(pluginUpdate,pluginRows);
    if(target.empty())return false;
    if(const auto version=listedVersion(target);!version.empty())getListedPlugin(target,version);
    else rebuildPluginPage(); // It changed since the page was built.
    keepPluginFocus(id>=pluginUpdate?pluginToggle+(id-pluginUpdate):galleryOpen+(id-galleryGet));
    // On the installed page the lines stand where the pressed button was; all of them are brought into view.
    if(!gallery.shown&&settingsBody.window)
        if(const HWND line=GetDlgItem(settingsBody.window,setting+galleryProgressHint))ensureSettingVisible(line);
    return true;
}
} // namespace dx
