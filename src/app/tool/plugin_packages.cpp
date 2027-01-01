// Adding a plugin from a package file or from the gallery, and removing one, from the plugin page. None turns a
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

void say(HWND owner,const std::wstring& text,UINT icon) {
    MessageBoxW(owner,text.c_str(),L"プラグイン",MB_OK|icon);
}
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
std::wstring App::packageNote() const {
    return pluginPage.packageWorkNote.empty()?idleNote:pluginPage.packageWorkNote;
}
// In place: rebuilding the page would drop what is being typed on it.
void App::notePackageWork(std::wstring note) {
    pluginPage.packageWorkNote=std::move(note);
    if(!settingsOpen()||page!=pluginsPage)return;
    if(const auto text=GetDlgItem(settingsBody.window,setting+pluginAddNote)){
        SetWindowTextW(text,packageNote().c_str());
        InvalidateRect(text,nullptr,TRUE);
    }
}
// The pill is taken away by packageWorkAnswered(), which the end of every piece of work comes to: its answer, a
// failure on the worker and a stop alike. leaveGallery() takes it away as soon as a fetch is given up.
void App::startPackageWork(std::wstring note,std::wstring pill,PluginPackageWork::Work work) {
    const auto failed=[this]{
        log(L"Plugin package work broke off");
        say(settingsOpen()?tool:nullptr,brokenOff,MB_ICONWARNING);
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
    // Another question of the settings is open: that one first.
    if(settingsOpen()&&!IsWindowEnabled(tool))return;
    // Nor while words are composed in a box of the page: taking the lines about a fetch out would move it. Once the
    // settings or the page are left there is no such box, and what was fetched is released as after a cancel.
    if(settingsOpen()&&pluginFilterEdit&&composingLauncherText(pluginFilterEdit))return;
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
    // What was fetched is going in: the page was made before that began, and is not made while its folder moves.
    if(!pluginPage.packageChanging.empty())return;
    pluginPage.stale=true;
    refreshPluginPage();
}
// Something that is asked of a server, one at a time. what: the plugin, or the page, whose row says so.
void App::startPluginFetch(const std::wstring& what,std::wstring note,std::wstring pill,PluginPackageWork::Work work) {
    if(!galleryOffered()||packageWorkBusy()||!pluginPage.gallery.fetch.startGet())return;
    pluginPage.gallery.fetching=what;
    startPackageWork(std::move(note),std::move(pill),std::move(work));
    if(!packageWork.busy()){ // It could not be started.
        pluginPage.gallery.fetch.getDone();
        startGalleryList();
    }
    rebuildPluginPage(); // Without the buttons that start another.
}
// Fetched and opened on the worker, then asked about like a package that the user picked.
void App::getListedPlugin(const std::wstring& id,const std::wstring& version) {
    const auto profile=dataPath(),folder=pluginFolder();
    std::wstring from; // owner/repo of the unsigned list.
    if(pluginPage.gallery.list&&pluginPage.gallery.list->index)
        for(const auto& plugin:pluginPage.gallery.list->index->plugins)if(plugin.id==id)from=plugin.repository;
    startPluginFetch(id,L"プラグインを取得しています…",fetchingPill,[this,id,version,from,profile,folder](std::stop_token stop)
        ->PluginPackageWork::Answer{
        auto got=pluginGalleryPackage(profile,id,version,folder,stop);
        if(!got.package)return [this,id,failure=got.failure,error=got.error]{
            if(!settingsOpen())log(L"Listed plugin not fetched: "+id);
            else say(tool,L"取得できませんでした。\n\n"+pluginGalleryFailure(failure,describePluginReason(error)),
                MB_ICONWARNING);
        };
        return [this,from,digest=!got.undigested,package=held(std::move(*got.package))]() mutable {
            const auto before=pluginPackageOrigin(pluginGalleryTier(),digest,from,!package->installedVersion.empty());
            askForPackage(std::move(package),before);
        };
    });
}
// Only the answer about the release: nothing of it is downloaded before the user asks for one of its packages.
void App::checkGitHubRelease() {
    if(!pluginPage.gallery.direct||!galleryOffered())return;
    if(pluginFilterEdit)pluginPage.gallery.repository=windowText(pluginFilterEdit);
    pluginPage.gallery.checkWaiting=false;
    const auto target=parseGitHubTarget(pluginPage.gallery.repository);
    if(!target){
        pluginPage.gallery.release=GitHubInspection{std::nullopt,RegistryFailure::refused,
            L"「owner/repo」か「https://github.com/owner/repo」の形で入力してください。"};
        rebuildPluginPage();
        return;
    }
    if(pluginPage.gallery.fetch.reading()){ // The list first: they use the same folder.
        pluginPage.gallery.checkWaiting=true;
        rebuildPluginPage();
        return;
    }
    const auto before=std::exchange(pluginPage.gallery.release,std::nullopt);
    startPluginFetch(directFetch,L"リリースを確認しています…",checkingPill,
        [this,target=*target,profile=dataPath()](std::stop_token stop)->PluginPackageWork::Answer{
        auto found=pluginGalleryRelease(profile,target,stop);
        // The page is made again with it by packageWorkAnswered().
        return [this,found=std::move(found)]() mutable {pluginPage.gallery.release=std::move(found);};
    });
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
            if(!settingsOpen())log(L"Plugin package of a release not fetched");
            else say(tool,L"取得できませんでした。\n\n"+pluginDirectFailure(failure,describePluginReason(error)),MB_ICONWARNING);
        };
        return [this,from,digest=!got.undigested,package=held(std::move(*got.package))]() mutable {
            const auto before=pluginPackageOrigin(PluginTrustTier::githubDirect,digest,from,!package->installedVersion.empty());
            askForPackage(std::move(package),before);
        };
    });
}
bool App::packageWorkBusy() {
    if(!packageWork.busy())return false;
    say(tool,pluginBusyText(pluginPage.gallery.fetch),MB_ICONINFORMATION);
    return true;
}
void App::pluginFilesChanged() {
    forgetPluginList();
    widgetUi.deskPlugins.reset();
    syncDeskWidgets();
    pluginPage.gallery.sized=false; // Counted again, after a count that may be under way.
    if(pluginPage.gallery.fetch.busy())requestGalleryList(PluginGalleryFetch::List::disk);
    pluginPage.stale=true;
    refreshPluginPage();
}
// The page stayed in use while the files changed, so the new list waits for an open editor. The search box of the
// gallery is kept through it; the filter of the installed plugins waits while words are typed in it.
void App::refreshPluginPage() {
    if(!pluginPage.stale||exiting)return;
    if(!settingsOpen()||page!=pluginsPage){ // Built afresh when it is opened.
        forgetPluginList(); // The note that the files changed goes, so what was read before goes with it.
        pluginPage.stale=false;
        return;
    }
    if(!pluginPage.editId.empty()||settingsChoicePopup.window)return;
    const auto& applied=pluginPage.gallery.shown?pluginPage.gallery.query:pluginPage.gallery.direct?pluginPage.gallery.repository:pluginPage.filter;
    const HWND box=pluginFilterEdit;
    const auto how=pluginPageRefresh(!pluginPage.gallery.installedShown(),box!=nullptr,box&&GetFocus()==box,
        box&&windowText(box)!=applied,box&&composingLauncherText(box));
    if(how==PluginPageRefresh::status)showGalleryNotice(); // Still stale: the tick comes back to it.
    else if(how==PluginPageRefresh::around){
        if(!GetCapture())rebuildPluginPage();
    }else if(how==PluginPageRefresh::rebuild&&rebuildSettingsPage())pluginPage.stale=false;
}

void App::addPluginPackage() {
    const auto profile=dataPath(),folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty()||packageWorkBusy())return;
    const auto path=selectFile(tool,L"Luardex プラグイン (*.luardex-plugin)\0*.luardex-plugin\0");
    if(path.empty()||exiting)return;
    startPackageWork(L"パッケージを確認しています…",checkingPill,
        [this,path,folder,profile](std::stop_token stop)->PluginPackageWork::Answer{
        std::wstring error;
        // Beside the plugin folder, so that putting it in place is a rename.
        auto opened=openPluginPackage(path,folder,profile/L"plugin-staging",error,luardexPluginHost(),stop);
        if(!opened)return [this,error]{
            if(!settingsOpen())log(L"Plugin package not accepted after the settings were closed");
            else say(tool,L"追加できませんでした。\n\n"+describePluginReason(error),MB_ICONWARNING);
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
    if(!settingsOpen()){ // Closed meanwhile: there is nobody to ask.
        drop();
        return;
    }
    if(std::find(cfg.plugins.begin(),cfg.plugins.end(),id)!=cfg.plugins.end()){
        say(tool,id+L"\n\n有効なプラグインは入れ替えられません。無効にしてから、もう一度追加してください。",MB_ICONINFORMATION);
        drop();
        return;
    }
    const UINT icon=package->change==PluginChange::downgrade?MB_ICONWARNING:MB_ICONQUESTION;
    const auto question=std::wstring(before)+describePluginPackage(*package);
    if(MessageBoxW(tool,question.c_str(),L"プラグイン",MB_OKCANCEL|MB_DEFBUTTON2|icon)!=IDOK||
        exiting){
        drop();
        return;
    }
    // The page is made again before the work starts: that reads every plugin.json, and an open file keeps its
    // folder from being moved.
    const std::wstring note=L"プラグインを追加しています…";
    pluginPage.packageChanging=id;
    notePackageWork(note);
    pluginPage.stale=true; // Its row says what is going on.
    refreshPluginPage();
    startPackageWork(note,addingPill,[this,id,profile=dataPath(),package=std::move(package)](std::stop_token stop) mutable
        ->PluginPackageWork::Answer{
        std::wstring error;
        const bool added=installPluginPackage(*package,profile,error,{},stop);
        package.reset();
        return [this,id,added,error]{
            if(!added){
                log(L"Plugin package not installed: "+id);
                say(settingsOpen()?tool:nullptr,L"追加できませんでした。\n\n"+error,MB_ICONWARNING);
            }else{
                closePluginEditor(id);
                // The new one is listed even if it does not match. Words that are not applied stay in the box. A
                // box that only shows the filter is emptied with it: its text would hold the page back.
                if(pluginPage.filterDraft.value_or(pluginPage.filter)==pluginPage.filter){
                    if(settingsOpen()&&page==pluginsPage&&pluginPage.gallery.installedShown()&&pluginFilterEdit)
                        SetWindowTextW(pluginFilterEdit,L"");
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
    if(safe||exercise||!reviewAssets.empty()||folder.empty()||packageWorkBusy())return;
    if(std::find(cfg.plugins.begin(),cfg.plugins.end(),id)!=cfg.plugins.end())return;
    const auto question=id+L"\n\nこのプラグインのフォルダーと中のファイルを削除します。元に戻せません。\n"
        L"プラグインの設定とウィジェットの配置は残ります。\n\n削除しますか？";
    if(MessageBoxW(tool,question.c_str(),L"プラグイン",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK||exiting)return;
    const std::wstring note=L"プラグインを削除しています…";
    pluginPage.packageChanging=id;
    notePackageWork(note);
    pluginPage.stale=true; // Its row says what is going on.
    refreshPluginPage(); // Before the work starts, as when one is added.
    startPackageWork(note,removingPill,[this,id,folder,profile](std::stop_token stop)->PluginPackageWork::Answer{
        std::wstring error;
        const bool removed=uninstallPlugin(folder,profile/L"plugin-staging",profile,id,error,stop);
        return [this,id,removed,error]{
            if(removed)closePluginEditor(id);
            else{
                log(L"Plugin not removed: "+id);
                say(settingsOpen()?tool:nullptr,L"削除できませんでした。\n\n"+error,MB_ICONWARNING);
            }
            pluginFilesChanged();
        };
    });
}
}
