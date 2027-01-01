// Adding a plugin from a package file or from the store, and removing one, from the plugin page. None turns a
// plugin on: that stays the toggle and its question. The files are handled by packageWork, away from this thread.
#include "app/app.h"
#include "app/tool/plugin_list_cache.h"
#include "plugins/plugin_gallery_source.h"
#include "plugins/plugin_reason.h"

namespace dx {
namespace {
constexpr wchar_t idleNote[]=L"パッケージ（.luardex-plugin）";
constexpr wchar_t directFetch[]=L"release"; // Not an id of a plugin: those have a dot.
constexpr wchar_t brokenOff[]=L"処理を続けられませんでした。空き容量を確かめて、もう一度実行してください。";
// On the pill of the top bar while the work runs, where the settings need not be open. Short: activitySpan().
constexpr wchar_t checkingPill[]=L"プラグイン確認";
constexpr wchar_t fetchingPill[]=L"プラグイン取得";
constexpr wchar_t addingPill[]=L"プラグイン導入";
constexpr wchar_t removingPill[]=L"プラグイン削除";

// The unpacked copy goes with its last holder.
std::shared_ptr<PluginPackage> held(PluginPackage package) {
    return {new PluginPackage(std::move(package)),[](PluginPackage* each){
        discardPluginPackage(*each);
        delete each;
    }};
}
}
// An editor left open for a plugin that is gone or replaced would keep the page from being refreshed.
void App::closePluginEditor(const std::wstring& id) {
    if(pluginPage.editId!=id)return;
    pluginPage.editId.clear();
    pluginPage.editWidget.clear();
}
void App::restorePlugins() {
    const auto profile=dataPath(),folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty())return;
    for(const auto& id:restorePluginPackages(folder,profile/L"plugin-staging"))
        log(L"Plugin folder put back after an interrupted update: "+id);
}

bool App::settingsOpen() const {
    return tool&&toolType==Tool::settings&&!toolClosing&&IsWindowVisible(tool);
}
bool App::pluginSettingsOpen() const { return settingsOpen()&&page==pluginsPage; }
// The store for what was asked for there, as long as it is open; then whichever of the two is.
HWND App::pluginDialogOwner() const {
    if(exiting)return nullptr;
    if(storeOpen()&&(fetchFromStore||!pluginSettingsOpen()))return storeWindow;
    return settingsOpen()?tool:nullptr;
}
// While one of the two asks, the other must not start what the answer decides about.
int App::askPlugin(HWND owner,const std::wstring& text,UINT flags) {
    if(exiting)return 0;
    if(!IsWindow(owner))owner=nullptr;
    const HWND other=!owner?nullptr:owner==storeWindow?(settingsOpen()?tool:nullptr):storeOpen()?storeWindow:nullptr;
    const bool held=other&&IsWindowEnabled(other);
    if(held)EnableWindow(other,FALSE);
    const HWND previousOwner=std::exchange(pluginAskOwner,owner);
    ++pluginAsking;
    const int answer=MessageBoxW(owner,text.c_str(),L"プラグイン",flags);
    --pluginAsking;
    pluginAskOwner=previousOwner;
    if(held&&IsWindow(other))EnableWindow(other,TRUE);
    return answer;
}
std::wstring App::packageNote() const {
    return uiText(pluginPage.packageWorkNote.empty()?std::wstring_view(idleNote):pluginPage.packageWorkNote);
}
// In place: rebuilding the page would drop what is being typed on it.
void App::notePackageWork(std::wstring note) {
    pluginPage.packageWorkNote=std::move(note);
    if(!pluginSettingsOpen())return;
    if(const auto text=GetDlgItem(settingsBody.window,setting+pluginAddNote)){
        SetWindowTextW(text,packageNote().c_str());
        InvalidateRect(text,nullptr,FALSE);
    }
}
// The pill is taken away by packageWorkAnswered(), which the end of every piece of work comes to: its answer, a
// failure on the worker and a stop alike. stopPluginFetch() takes it away as soon as a fetch is given up.
void App::startPackageWork(std::wstring note,std::wstring pill,PluginPackageWork::Work work) {
    const auto failed=[this]{
        log(L"Plugin package work broke off");
        askPlugin(pluginDialogOwner(),brokenOff,MB_OK|MB_ICONWARNING);
        pluginFilesChanged();
    };
    notePackageWork(std::move(note));
    if(packageWork.start(bar,pluginPackageReady,std::move(work),failed)){
        setActivity({std::move(pill),std::nullopt}); // How far it is cannot be told.
        return;
    }
    setActivity({});
    notePackageWork({});
    pluginPage.packageChanging.clear();
    failed();
}
// From the message of the work, which the regular tick sends again if it was lost or came too early.
void App::packageWorkAnswered() {
    if(exiting||!packageWork.answered())return;
    // The work is over, whatever keeps its answer waiting below. Before the answer, which may start the next piece.
    setActivity({});
    // Another question of the settings or of the store is open: that one first.
    if((settingsOpen()&&!IsWindowEnabled(tool))||(storeOpen()&&!IsWindowEnabled(storeWindow)))return;
    // Nor while words are composed in a box of either page: taking the lines about a fetch out would move it. Once
    // the page is left there is no such box, and what was fetched is released as after a cancel.
    if(pluginSettingsOpen()&&pluginFilterEdit&&composingLauncherText(pluginFilterEdit))return;
    if(storeOpen()&&storeSearchEdit&&composingLauncherText(storeSearchEdit))return;
    auto answer=packageWork.take();
    notePackageWork({});
    pluginPage.packageChanging.clear();
    const bool got=pluginPage.gallery.fetch.getting();
    const bool wanted=!got||pluginPage.gallery.fetch.getDone();
    clearPackageLines(); // Not left standing behind a question, or on after the work.
    if(answer){
        if(wanted)answer();
        // Given up while it was answering: what it holds is removed away from this thread.
        else startPackageWork(L"パッケージを片付けています…",{},[dropped=std::move(answer)](std::stop_token) mutable {
            dropped=nullptr;
            return PluginPackageWork::Answer{};
        });
    }
    if(!got)return;
    startGalleryList(); // One that waited for the fetch.
    // What was fetched is going in: the pages were made before that began, and are not made while its folder moves.
    if(!pluginPage.packageChanging.empty())return;
    pluginPage.stale=storeStale=true;
    refreshPluginPage();
    refreshStoreWindow();
}
// Something that is asked of a server, one at a time. what: the plugin, or the page, whose row says so.
void App::startPluginFetch(const std::wstring& what,std::wstring note,std::wstring pill,PluginPackageWork::Work work,
    bool fromStore) {
    const HWND owner=fromStore?storeWindow:tool;
    if(!galleryOffered()||packageWorkBusy(owner))return;
    if(!pluginPage.gallery.fetch.startGet()){ // The other window can have asked for the list since the button was made.
        askPlugin(owner,L"プラグインの一覧を読み込んでいます。終わってから、もう一度実行してください。",MB_OK|MB_ICONINFORMATION);
        return;
    }
    fetchFromStore=fromStore; // Only now: until here it is about what was going on before.
    pluginPage.gallery.fetching=what;
    startPackageWork(std::move(note),std::move(pill),std::move(work));
    if(!packageWork.busy()){ // It could not be started.
        pluginPage.gallery.fetch.getDone();
        startGalleryList();
    }
    // Both without the buttons that start another.
    pluginPage.stale=storeStale=true;
    if(fromStore){
        rebuildStore();
        refreshPluginPage();
    }else{
        buildTool();
        refreshStoreWindow();
    }
}
// Fetched and opened on the worker, then asked about like a package that the user picked.
void App::getListedPlugin(const std::wstring& id,const std::wstring& version,bool fromStore) {
    const auto profile=dataPath(),folder=pluginFolder();
    std::wstring from; // owner/repo of the unsigned list.
    if(pluginPage.gallery.list&&pluginPage.gallery.list->index)
        for(const auto& plugin:pluginPage.gallery.list->index->plugins)if(plugin.id==id)from=plugin.repository;
    startPluginFetch(id,L"プラグインを取得しています…",fetchingPill,[this,id,version,from,profile,folder](std::stop_token stop)
        ->PluginPackageWork::Answer{
        auto got=pluginGalleryPackage(profile,id,version,folder,stop);
        if(!got.package)return [this,id,failure=got.failure,error=got.error]{
            const auto owner=pluginDialogOwner();
            if(!owner)log(L"Listed plugin not fetched: "+id);
            else askPlugin(owner,L"取得できませんでした。\n\n"+pluginGalleryFailure(failure,describePluginReason(error)),
                MB_OK|MB_ICONWARNING);
        };
        return [this,from,digest=!got.undigested,package=held(std::move(*got.package))]() mutable {
            const auto before=pluginPackageOrigin(pluginGalleryTier(),digest,from,!package->installedVersion.empty());
            askForPackage(std::move(package),before);
        };
    },fromStore);
}
// Only the answer about the release: nothing of it is downloaded before the user asks for one of its packages.
void App::checkGitHubRelease() {
    if(!pluginPage.gallery.direct||!galleryOffered())return;
    if(storeSearchEdit)pluginPage.gallery.repository=windowText(storeSearchEdit);
    pluginPage.gallery.checkWaiting=false;
    const auto target=parseGitHubTarget(pluginPage.gallery.repository);
    if(!target){
        pluginPage.gallery.release=GitHubInspection{std::nullopt,RegistryFailure::refused,
            L"「owner/repo」か「https://github.com/owner/repo」の形で入力してください。"};
        rebuildStore();
        return;
    }
    if(pluginPage.gallery.fetch.reading()){ // The list first: they use the same folder.
        pluginPage.gallery.checkWaiting=true;
        rebuildStore();
        return;
    }
    if(packageWorkBusy(storeWindow)){storeStale=true;refreshStoreWindow();return;}
    const auto before=std::exchange(pluginPage.gallery.release,std::nullopt);
    startPluginFetch(directFetch,L"リリースを確認しています…",checkingPill,
        [this,target=*target,profile=dataPath()](std::stop_token stop)->PluginPackageWork::Answer{
        auto found=pluginGalleryRelease(profile,target,stop);
        // The page is made again with it by packageWorkAnswered().
        return [this,found=std::move(found)]() mutable {pluginPage.gallery.release=std::move(found);};
    },true);
    if(!pluginPage.gallery.fetch.getting())pluginPage.gallery.release=before; // Something else is going on, which was said.
}
void App::getGitHubAsset(size_t at) {
    if(!pluginPage.gallery.release||!pluginPage.gallery.release->release||at>=pluginPage.gallery.release->release->packages.size())return;
    const auto& release=*pluginPage.gallery.release->release;
    startPluginFetch(directFetch,L"パッケージを取得しています…",fetchingPill,[this,asset=release.packages[at],
        from=release.name()+L" "+release.tag,profile=dataPath(),folder=pluginFolder()](std::stop_token stop)
        ->PluginPackageWork::Answer{
        auto got=pluginGalleryDirect(profile,asset,folder,stop);
        if(!got.package)return [this,failure=got.failure,error=got.error]{
            const auto owner=pluginDialogOwner();
            if(!owner)log(L"Plugin package of a release not fetched");
            else askPlugin(owner,L"取得できませんでした。\n\n"+pluginDirectFailure(failure,describePluginReason(error)),
                MB_OK|MB_ICONWARNING);
        };
        return [this,from,digest=!got.undigested,package=held(std::move(*got.package))]() mutable {
            const auto before=pluginPackageOrigin(PluginTrustTier::githubDirect,digest,from,!package->installedVersion.empty());
            askForPackage(std::move(package),before);
        };
    },true);
}
bool App::packageWorkBusy(HWND owner) {
    if(!packageWork.busy()&&!pluginAsking)return false; // An open question may start some as well.
    askPlugin(owner?owner:pluginDialogOwner(),pluginBusyText(pluginPage.gallery.fetch),MB_OK|MB_ICONINFORMATION);
    return true;
}
void App::pluginFilesChanged() {
    forgetPluginList();
    widgetUi.deskPlugins.reset();
    syncDeskWidgets();
    pluginPage.gallery.sized=false; // Counted again, after a count that may be under way.
    if(pluginPage.gallery.fetch.busy())requestGalleryList(PluginGalleryFetch::List::disk);
    pluginPage.stale=storeStale=true;
    refreshPluginPage();
    refreshStoreWindow();
}
// The page stayed in use while the files changed, so the new list waits for an open editor and while words are typed
// in the filter. The store has refreshStoreWindow().
void App::refreshPluginPage() {
    if(!pluginPage.stale||exiting)return;
    if(!pluginSettingsOpen()){ // Built afresh when it is opened.
        forgetPluginList(); // The note that the files changed goes, so what was read before goes with it.
        pluginPage.stale=false;
        return;
    }
    if(!pluginPage.editId.empty()||settingsChoicePopup.window)return;
    const HWND box=pluginFilterEdit;
    const auto how=pluginPageRefresh(false,box!=nullptr,box&&GetFocus()==box,
        box&&windowText(box)!=pluginPage.filter,box&&composingLauncherText(box));
    if(how==PluginPageRefresh::rebuild&&rebuildSettingsPage())pluginPage.stale=false; // Else the tick comes back to it.
}

void App::addPluginPackage() {
    const auto profile=dataPath(),folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty()||packageWorkBusy(tool))return;
    const auto path=selectFile(tool,L"Luardex プラグイン (*.luardex-plugin)\0*.luardex-plugin\0");
    if(path.empty()||exiting||packageWorkBusy(tool))return; // The store could be used while the file was chosen.
    fetchFromStore=false;
    startPackageWork(L"パッケージを確認しています…",checkingPill,
        [this,path,folder,profile](std::stop_token stop)->PluginPackageWork::Answer{
        std::wstring error;
        // Beside the plugin folder, so that putting it in place is a rename.
        auto opened=openPluginPackage(path,folder,profile/L"plugin-staging",error,luardexPluginHost(),stop);
        if(!opened)return [this,error]{
            const auto owner=pluginDialogOwner();
            if(!owner)log(L"Plugin package not accepted after the settings were closed");
            else askPlugin(owner,L"追加できませんでした。\n\n"+describePluginReason(error),MB_OK|MB_ICONWARNING);
        };
        return [this,package=held(std::move(*opened))]() mutable {askForPackage(std::move(package));};
    });
}
void App::askForPackage(std::shared_ptr<PluginPackage> package,std::wstring_view before) {
    const auto id=package->manifest.id;
    const auto drop=[&]{
        if(!exiting)startPackageWork(L"パッケージを片付けています…",{},
            [package=std::move(package)](std::stop_token) mutable {package.reset();return PluginPackageWork::Answer{};});
    };
    const HWND owner=pluginDialogOwner();
    if(!owner){ // Closed meanwhile: there is nobody to ask.
        drop();
        return;
    }
    const auto inUse=[&]{
        if(std::find(cfg.plugins.begin(),cfg.plugins.end(),id)==cfg.plugins.end())return false;
        askPlugin(owner,id+L"\n\n有効なプラグインは入れ替えられません。無効にしてから、もう一度追加してください。",
            MB_OK|MB_ICONINFORMATION);
        drop();
        return true;
    };
    if(inUse())return;
    const UINT icon=package->change==PluginChange::downgrade?MB_ICONWARNING:MB_ICONQUESTION;
    const auto question=std::wstring(before)+describePluginPackage(*package);
    if(askPlugin(owner,question,MB_OKCANCEL|MB_DEFBUTTON2|icon)!=IDOK||exiting){
        drop();
        return;
    }
    if(inUse())return; // Settings that were opened during the question can have turned it on.
    // The page is made again before the work starts: that reads every plugin.json, and an open file keeps its
    // folder from being moved.
    const std::wstring note=L"プラグインを追加しています…";
    pluginPage.packageChanging=id;
    notePackageWork(note);
    pluginPage.stale=storeStale=true; // Its row says what is going on.
    refreshPluginPage();
    refreshStoreWindow();
    startPackageWork(note,addingPill,[this,id,profile=dataPath(),package=std::move(package)](std::stop_token stop) mutable
        ->PluginPackageWork::Answer{
        std::wstring error;
        const bool added=installPluginPackage(*package,profile,error,{},stop);
        package.reset();
        return [this,id,added,error]{
            if(!added){
                log(L"Plugin package not installed: "+id);
                askPlugin(pluginDialogOwner(),L"追加できませんでした。\n\n"+error,MB_OK|MB_ICONWARNING);
            }else{
                closePluginEditor(id);
                // The new one is listed even if it does not match. Words that are not applied stay in the box. A
                // box that only shows the filter is emptied with it: its text would hold the page back.
                if(pluginPage.filterDraft.value_or(pluginPage.filter)==pluginPage.filter){
                    if(pluginSettingsOpen()&&pluginFilterEdit)SetWindowTextW(pluginFilterEdit,L"");
                    pluginPage.filterDraft.reset(); // Also what that wrote.
                }
                pluginPage.filter.clear();
            }
            pluginFilesChanged(); // Also after a failure: the list may have been read while the folder was away.
        };
    });
}
void App::removePlugin(const std::wstring& id) {
    const auto profile=dataPath(),folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty()||packageWorkBusy(tool))return;
    if(std::find(cfg.plugins.begin(),cfg.plugins.end(),id)!=cfg.plugins.end())return;
    const auto question=id+L"\n\nこのプラグインのフォルダーと中のファイルを削除します。元に戻せません。\n"
        L"プラグインの設定とウィジェットの配置は残ります。\n\n削除しますか？";
    if(askPlugin(tool,question,MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK||exiting)return;
    fetchFromStore=false;
    const std::wstring note=L"プラグインを削除しています…";
    pluginPage.packageChanging=id;
    notePackageWork(note);
    pluginPage.stale=storeStale=true; // Its row says what is going on.
    refreshPluginPage(); // Before the work starts, as when one is added.
    refreshStoreWindow();
    startPackageWork(note,removingPill,[this,id,folder,profile](std::stop_token stop)->PluginPackageWork::Answer{
        std::wstring error;
        const bool removed=uninstallPlugin(folder,profile/L"plugin-staging",profile,id,error,stop);
        return [this,id,removed,error]{
            if(removed)closePluginEditor(id);
            else{
                log(L"Plugin not removed: "+id);
                askPlugin(pluginDialogOwner(),L"削除できませんでした。\n\n"+error,MB_OK|MB_ICONWARNING);
            }
            pluginFilesChanged();
        };
    });
}
}
