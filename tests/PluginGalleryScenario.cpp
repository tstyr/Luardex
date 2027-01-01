// What the plugin page says about the list of published plugins, in what order, and which fetch may run; and the
// stand-in that the screens are checked with. No window, no thread, nothing from the network.
#include "plugins/plugin_gallery.h"
#include "plugins/plugin_reason.h"
#include "plugins/plugin_gallery_source.h"
#include "plugins/plugin_view.h"
#include "update/signature.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

#define CHECK(condition) check((condition),#condition,__LINE__)

namespace {
using namespace dx;

void check(bool ok,const char* text,int line) {
    if(ok)return;
    std::fprintf(stderr,"line %d: %s\n",line,text);
    std::exit(1);
}
void put(const fs::path& file,const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out<<bytes;
    CHECK(out.good());
}
bool has(const std::wstring& text,const wchar_t* part) { return text.find(part)!=std::wstring::npos; }

RegistryVersion listed(const wchar_t* version,const wchar_t* needs=L"") {
    RegistryVersion made;
    made.version=version;
    made.minHostVersion=needs;
    made.contributes={L"topbar"};
    made.size=1500;
    made.publishedAt=L"2026-01-02T03:04:05Z";
    return made;
}
RegistryPlugin plugin(const std::wstring& id,std::vector<RegistryVersion> versions) {
    RegistryPlugin made;
    made.id=id;
    made.name=L"Name "+id;
    made.author=L"Author";
    made.summary=L"Summary";
    made.description=L"Description";
    made.category=L"system";
    made.license=L"MIT";
    made.versions=std::move(versions);
    return made;
}
RegistryLoad loaded(size_t plugins,RegistryFailure failure=RegistryFailure::none) {
    RegistryLoad load;
    load.index.emplace();
    for(size_t at=0;at<plugins;++at)
        load.index->plugins.push_back(plugin(L"test.p"+std::to_wstring(at),{listed(L"1.0.0")}));
    load.failure=failure;
    if(failure!=RegistryFailure::none){
        load.error=L"why";
        load.cached=true;
    }
    return load;
}

void notices() {
    CHECK(has(pluginGalleryNotice(std::nullopt,true).title,L"読み込んでいます"));
    CHECK(has(pluginGalleryNotice(loaded(1),true).title,L"確認しています"));
    CHECK(pluginGalleryNotice(std::nullopt,false).reload);
    CHECK(pluginGalleryNotice(loaded(1),false).title.empty());
    const auto none=pluginGalleryNotice(loaded(0),false);
    CHECK(has(none.title,L"まだありません")&&none.reload);
    RegistryLoad unprepared;
    unprepared.unavailable=true;
    unprepared.failure=RegistryFailure::notPrepared;
    const auto waiting=pluginGalleryNotice(unprepared,false);
    CHECK(has(waiting.title,L"まだ用意されていません")&&has(waiting.next,L"追加")&&!waiting.reload);
    unprepared.unavailable=false; // A key, and no list published yet.
    CHECK(pluginGalleryNotice(unprepared,false).reload);

    const auto cached=pluginGalleryNotice(loaded(1,RegistryFailure::network),false);
    CHECK(has(cached.title,L"前に取得した一覧")&&has(cached.next,L"why")&&has(cached.next,L"接続")&&cached.reload&&
        !cached.folder);
    // Without a kept list every failure has its own heading and says what to do.
    std::vector<std::wstring> titles;
    for(const auto failure:{RegistryFailure::network,RegistryFailure::refused,RegistryFailure::storage,
        RegistryFailure::cancelled,RegistryFailure::unreadable}){
        RegistryLoad load;
        load.failure=failure;
        load.error=L"why";
        const auto notice=pluginGalleryNotice(load,false);
        CHECK(!notice.title.empty()&&has(notice.next,L"why\n")&&has(notice.next,L"再読み込み")&&notice.reload);
        CHECK(notice.folder==(failure==RegistryFailure::storage));
        CHECK(std::find(titles.begin(),titles.end(),notice.title)==titles.end());
        titles.push_back(notice.title);
    }
    // While words are composed, what is written must fit the lines that are there: one line each.
    const auto oneLine=[](const PluginGalleryNotice& notice){
        return !notice.title.empty()&&notice.title.find(L'\n')==std::wstring::npos&&
            notice.next.find(L'\n')==std::wstring::npos&&notice.next.size()<=24;
    };
    for(const auto failure:{RegistryFailure::network,RegistryFailure::refused,RegistryFailure::storage,
        RegistryFailure::cancelled,RegistryFailure::unreadable})
        CHECK(oneLine(pluginGalleryNoticeWhileComposing(loaded(1,failure),false)));
    CHECK(oneLine(pluginGalleryNoticeWhileComposing(unprepared,false)));
    CHECK(oneLine(pluginGalleryNoticeWhileComposing(loaded(1),false)));
    CHECK(pluginGalleryNoticeWhileComposing(loaded(1),true).next==pluginGalleryNotice(loaded(1),true).next);

    for(const auto failure:{RegistryFailure::network,RegistryFailure::refused,RegistryFailure::storage,
        RegistryFailure::notListed,RegistryFailure::incompatible,RegistryFailure::unreadable,
        RegistryFailure::notPrepared,RegistryFailure::cancelled}){
        const auto text=pluginGalleryFailure(failure,L"why");
        CHECK(text.starts_with(L"why\n\n")&&text.size()>8);
    }
}

void rows() {
    const PluginHostInfo host{L"1.0.0",{}};
    const auto two=plugin(L"test.two",{listed(L"2.0.0"),listed(L"1.0.0")});
    const auto gated=plugin(L"test.gated",{listed(L"2.0.0",L"9.0.0"),listed(L"1.0.0")});
    const auto tooNew=plugin(L"test.new",{listed(L"2.0.0",L"9.0.0")});
    const auto row=[&](const RegistryPlugin& which,const wchar_t* have,bool on=false){
        const PluginInstalled installed{have?have:L"",on};
        return pluginGalleryRow(which,have?&installed:nullptr,host);
    };
    auto each=row(two,nullptr);
    CHECK(each.action==PluginGalleryAction::install&&each.version->version==L"2.0.0"&&each.state.empty());
    each=row(gated,nullptr);
    CHECK(each.action==PluginGalleryAction::install&&each.version->version==L"1.0.0"&&has(each.state,L"9.0.0"));
    each=row(tooNew,nullptr);
    CHECK(each.action==PluginGalleryAction::appUpdate&&!each.version&&has(each.state,L"9.0.0"));
    each=row(two,L"1.0.0");
    CHECK(each.action==PluginGalleryAction::update&&each.version->version==L"2.0.0"&&has(each.state,L"v2.0.0"));
    // Only the id is the same: the line says that the version is the list's and which one is installed.
    CHECK(has(each.state,L"公開の一覧の同じ ID")&&has(each.state,L"導入済みは v1.0.0"));
    // One that is on is not fetched: it would be refused after the download.
    each=row(two,L"1.0.0",true);
    CHECK(each.action==PluginGalleryAction::none&&each.version&&has(each.state,L"無効にすると"));
    each=row(two,L"2.0.0");
    CHECK(each.action==PluginGalleryAction::none&&!each.version&&each.state==L"同じ ID を導入済み");
    each=row(two,L"3.0.0");
    CHECK(each.action==PluginGalleryAction::none&&has(each.state,L"一覧より新しい"));
    each=row(gated,L"1.0.0");
    CHECK(each.action==PluginGalleryAction::appUpdate&&has(each.state,L"導入済み"));
    each=row(tooNew,L"1.0.0");
    CHECK(each.action==PluginGalleryAction::appUpdate&&!each.version);
    each=row(two,L"one");
    CHECK(each.action==PluginGalleryAction::none&&!each.version&&has(each.state,L"読めない"));
    each=row(two,L"",true);
    CHECK(each.action==PluginGalleryAction::none&&!each.version&&has(each.state,L"無効にすると導入できます"));

    const auto detail=pluginGalleryDetail(row(two,L"2.0.0"));
    const auto value=[&](const wchar_t* name){
        for(const auto& [key,what]:detail)if(key==name)return what;
        return std::wstring{};
    };
    CHECK(value(L"説明")==L"Description"&&value(L"作者")==L"Author"&&has(value(L"版"),L"2.0.0"));
    CHECK(has(value(L"版"),L"2026-01-02")&&value(L"必要な版")==L"指定なし"&&value(L"表示先")==L"トップバー");
    CHECK(value(L"受け取る情報")==L"なし"&&value(L"ダウンロードの容量")==L"2 KB"&&!value(L"見本").empty());
    CHECK(value(L"ホームページ").empty());
    auto full=plugin(L"test.full",{listed(L"2.0.0",L"0.9.0")});
    full.versions.front().permissions={L"events:theme",L"events:media"};
    full.versions.front().needs={L"a",L"b"};
    full.homepage=L"https://example.com/";
    const auto more=pluginGalleryDetail(row(full,nullptr));
    bool media=false,homepage=false,needs=false;
    for(const auto& [key,what]:more){
        media|=key==L"受け取る情報"&&has(what,L"曲名");
        homepage|=key==L"ホームページ"&&what==full.homepage;
        needs|=key==L"必要な版"&&has(what,L"0.9.0")&&has(what,L"a、b");
    }
    CHECK(media&&homepage&&needs);
}

void paging() {
    auto load=loaded(pluginGalleryPageSize*2+3);
    const PluginInstalledMap none;
    const auto page=[&](size_t at,const wchar_t* text=L"",const wchar_t* category=L""){
        return pluginGalleryPage(*load.index,text,category,at,none);
    };
    CHECK(page(0).rows.size()==pluginGalleryPageSize&&page(0).pages==3&&page(0).total==43&&page(0).page==0);
    CHECK(page(2).rows.size()==3&&page(2).rows.front().plugin->id==L"test.p40");
    CHECK(page(99).page==2&&page(99).rows.size()==3);
    CHECK(page(1,L"nothing").total==0&&page(1,L"nothing").page==0&&page(1,L"nothing").pages==1);
    load.index->plugins[5].category=L"fun";
    CHECK(page(0,L"",L"fun").total==1&&page(0,L"",L"fun").rows.front().plugin->id==L"test.p5");
    CHECK(page(0,L"test.p42").total==1);
    const PluginInstalledMap installed{{L"test.p0",{L"1.0.0",false}}};
    CHECK(pluginGalleryPage(*load.index,L"",L"",0,installed).rows.front().state==L"同じ ID を導入済み");
    for(const auto category:pluginRegistryCategories())CHECK(pluginCategoryLabel(category)!=category);
    CHECK(pluginSizeLabel(0)==L"0 B"&&pluginSizeLabel(1023)==L"1023 B"&&pluginSizeLabel(1025)==L"2 KB"&&
        pluginSizeLabel(3*1024*1024/2)==L"1.5 MB");
    CHECK(pluginPermissionSummary({})==L"なし");
    CHECK(pluginPermissionSummary({L"events:theme",L"events:media"})==L"テーマの変更、再生中のメディア");
    // What the user turned off is not told, and the line says so. A stop of what is not asked for says nothing.
    CHECK(pluginPermissionSummary({L"events:theme",L"events:media"},{L"events:media"})==
        L"テーマの変更（オフで渡していない: 再生中のメディア）");
    CHECK(pluginPermissionSummary({L"events:theme",L"events:media"},{L"events:media",L"events:theme"})==
        L"なし（オフで渡していない: テーマの変更、再生中のメディア）");
    CHECK(pluginPermissionSummary({L"events:theme"},{L"events:media"})==L"テーマの変更");
    CHECK(pluginPermissionSummary({},{L"events:media"})==L"なし");
    // The English interface: no Japanese in any of it.
    CHECK(pluginPermissionSummary({},{},true)==L"None");
    CHECK(pluginPermissionSummary({L"events:theme",L"events:media"},{L"events:media"},true)==
        L"Theme changes (turned off: Playing media)");
    const auto plain=[](const std::wstring& text){
        return !text.empty()&&std::all_of(text.begin(),text.end(),[](wchar_t each){return each<0x3000;});
    };
    for(const auto& kind:pluginEventKinds())CHECK(plain(describePluginPermission(kind.permission,true).name));
    CHECK(plain(describePluginPermission(L"launcher:query",true).detail));
    PluginManifest needy;
    needy.minHostVersion=L"99.0.0";
    CHECK(describePluginReason(pluginUnmetRequirement(needy),true).starts_with(L"Needs Luardex 99.0.0 or later (this is "));
    CHECK(plain(describePluginReason(pluginUnmetRequirement(needy),true)));
    needy.minHostVersion.clear();
    needy.needs={L"alpha",L"beta"};
    CHECK(describePluginReason(pluginUnmetRequirement(needy),true)==L"Needs features this Luardex does not have: alpha, beta");
}

// A list can arrive while the user is in the search box, or has left words in it.
void refresh() {
    using Refresh=PluginPageRefresh;
    // The gallery keeps its box, with the keyboard or without it, whether or not the words are applied.
    for(const bool focused:{false,true})for(const bool typed:{false,true})
        CHECK(pluginPageRefresh(true,true,focused,typed,false)==Refresh::around);
    // Words that are being composed are not in the text of the box yet.
    CHECK(pluginPageRefresh(true,true,true,false,true)==Refresh::status);
    CHECK(pluginPageRefresh(true,true,true,true,true)==Refresh::status);
    // A page without a list has no box to keep.
    CHECK(pluginPageRefresh(true,false,false,false,false)==Refresh::rebuild);
    // The filter of the installed plugins: it waits only for words that are typed in it and not applied.
    CHECK(pluginPageRefresh(false,true,true,true,false)==Refresh::wait);
    CHECK(pluginPageRefresh(false,true,false,true,false)==Refresh::rebuild);
    CHECK(pluginPageRefresh(false,true,true,false,false)==Refresh::rebuild);
    // ... and for words that are still being composed there, which are not in its text yet.
    CHECK(pluginPageRefresh(false,true,true,false,true)==Refresh::wait);
}

void order() {
    using List=PluginGalleryFetch::List;
    PluginGalleryFetch fetch;
    CHECK(fetch.start()==List::none&&!fetch.busy()&&!fetch.loading());
    fetch.want(List::disk);
    CHECK(fetch.busy()&&!fetch.loading());
    CHECK(fetch.start()==List::disk&&fetch.start()==List::none);
    fetch.want(List::server);
    CHECK(fetch.loading()&&!fetch.startGet()); // One at a time.
    CHECK(fetch.listDone()&&fetch.start()==List::server&&fetch.loading());
    CHECK(fetch.listDone()&&!fetch.busy()&&!fetch.listDone());
    // The stronger of two that wait is the one that runs: asking the server reads the disk too.
    fetch.want(List::server);
    fetch.want(List::disk);
    CHECK(fetch.start()==List::server);
    // The page is left: what runs is told to stop, once, and what it brings is dropped.
    auto stop=fetch.leave();
    CHECK(stop.list&&!stop.get&&!fetch.busy()&&!fetch.loading());
    CHECK(!fetch.leave().list);
    // Opened again before it ended: the new one waits for it, and it is not mistaken for the new one.
    fetch.want(List::server);
    CHECK(fetch.loading()&&fetch.start()==List::none);
    CHECK(!fetch.listDone()&&fetch.start()==List::server&&fetch.listDone());

    CHECK(fetch.startGet()&&fetch.getting()&&!fetch.startGet());
    fetch.want(List::server);
    CHECK(fetch.start()==List::none&&fetch.loading()); // Waits for the package.
    CHECK(fetch.getDone()&&fetch.start()==List::server&&fetch.listDone());
    CHECK(fetch.startGet());
    stop=fetch.leave();
    CHECK(stop.get&&!stop.list&&fetch.getting()&&!fetch.leave().get);
    CHECK(!fetch.getDone()&&!fetch.getting()&&fetch.startGet()&&fetch.getDone());

    // The gallery is opened while the installed page is still reading the disk: the server is asked after it.
    PluginGalleryState opened;
    CHECK(opened.wanted()==List::disk);
    opened.fetch.want(opened.wanted());
    CHECK(opened.wanted()==List::none&&opened.fetch.start()==List::disk);
    opened.shown=true;
    CHECK(opened.wanted()==List::server);
    opened.fetch.want(opened.wanted());
    CHECK(opened.wanted()==List::none&&opened.fetch.listDone()&&opened.fetch.start()==List::server);
    CHECK(opened.wanted()==List::none);
    // Left, and opened again while the cancelled request still runs: the installed page first, as it is shown.
    CHECK(opened.leave().list&&!opened.shown);
    opened.fetch.want(opened.wanted());
    opened.shown=true;
    CHECK(opened.fetch.busy()&&opened.wanted()==List::server);
    opened.fetch.want(opened.wanted());
    CHECK(!opened.fetch.listDone()&&opened.fetch.start()==List::server&&opened.fetch.listDone());
    opened.asked=opened.sized=true;
    CHECK(opened.wanted()==List::none);
    opened.shown=false;
    CHECK(opened.wanted()==List::none);

    // What is said while a listed plugin is fetched, and while a given up fetch ends.
    PluginGalleryFetch one;
    CHECK(pluginGalleryProgress(one,L"note").first.empty()&&pluginGalleryProgress(one,L"note").second.empty());
    CHECK(has(pluginBusyText(one),L"追加か削除"));
    CHECK(one.startGet()&&!one.cancelling());
    auto lines=pluginGalleryProgress(one,L"note");
    CHECK(lines.first==L"note"&&has(lines.second,L"中止します"));
    CHECK(has(pluginBusyText(one),L"取得が終わってから")&&!has(pluginBusyText(one),L"取り消した"));
    CHECK(one.leave().get&&one.cancelling());
    lines=pluginGalleryProgress(one,L"note");
    CHECK(lines.first==L"note"&&!has(lines.second,L"中止します"));
    CHECK(has(pluginBusyText(one),L"取り消した取得"));
    CHECK(!one.getDone()&&!one.cancelling()&&pluginGalleryProgress(one,L"note").first.empty());

    PluginGalleryState state;
    state.shown=true;
    state.query=L"q";
    state.list=loaded(1);
    state.asked=state.sized=true;
    state.fetch.want(List::server);
    CHECK(state.fetch.start()==List::server&&state.leave().list);
    CHECK(!state.shown&&state.query.empty()&&!state.list&&!state.asked&&!state.sized);
    state.fetch.want(List::disk);
    CHECK(state.fetch.start()==List::none&&!state.fetch.listDone()&&state.fetch.start()==List::disk);

    // Left while a plugin is fetched: which one is still known, so that its row can say why it has to wait.
    PluginGalleryState left;
    CHECK(left.fetch.startGet());
    left.fetching=L"qa.sample";
    CHECK(left.leave().get&&left.fetch.cancelling()&&left.fetching==L"qa.sample");
}

// The store and the page of the installed plugins are windows of their own: one closes, the other goes on.
void bothOpen() {
    using List=PluginGalleryFetch::List;
    PluginGalleryFetch fetch;
    CHECK(!fetch.dropServer()&&!fetch.dropGet());
    // A count of the sizes is for the installed plugins, so that the store does not end it.
    fetch.want(List::disk);
    CHECK(fetch.start()==List::disk&&!fetch.dropServer()&&fetch.busy()&&fetch.listDone());
    // Only waiting: there is nothing to stop, and it is not begun.
    fetch.want(List::disk);
    CHECK(fetch.start()==List::disk);
    fetch.want(List::server);
    CHECK(!fetch.dropServer()&&!fetch.loading()&&fetch.busy()&&fetch.listDone()&&fetch.start()==List::none);
    // Running: told to stop once, and what it brings is dropped.
    fetch.want(List::server);
    CHECK(fetch.start()==List::server&&fetch.dropServer()&&!fetch.dropServer()&&!fetch.busy()&&fetch.reading());
    fetch.want(List::disk);
    CHECK(!fetch.listDone()&&fetch.start()==List::disk&&fetch.listDone());
    CHECK(fetch.startGet()&&fetch.dropGet()&&!fetch.dropGet()&&fetch.cancelling()&&!fetch.getDone());

    // The store closes over the installed plugins: the list and the sizes stay, what was looked at does not.
    PluginGalleryState state;
    const auto opened=[&]{
        state.shown=true;
        state.query=L"q";
        state.category=L"media";
        state.detail=L"qa.sample";
        state.page=2;
        state.rows={L"qa.sample"};
        state.repository=L"owner/repo";
        state.release=GitHubInspection{};
        state.checkWaiting=true;
        state.list=loaded(1);
        state.asked=state.sized=true;
        state.sizes[L"qa.sample"]={};
    };
    const auto forgotten=[&]{
        return state.installedShown()&&state.query.empty()&&state.category.empty()&&state.detail.empty()&&!state.page&&
            state.rows.empty()&&state.repository.empty()&&!state.release&&!state.checkWaiting&&
            state.list&&state.asked&&state.sized&&state.sizes.size()==1;
    };
    opened();
    CHECK(state.fetch.startGet());
    state.fetching=L"qa.other";
    auto stop=state.leaveStore(false); // Asked for on the page of the installed plugins.
    CHECK(!stop.list&&!stop.get&&forgotten()&&!state.fetch.cancelling()&&state.fetching==L"qa.other");
    opened();
    stop=state.leaveStore(true);
    CHECK(!stop.list&&stop.get&&forgotten()&&state.fetch.cancelling()&&!state.fetch.getDone());
    opened();
    state.fetch.want(List::server);
    CHECK(state.fetch.start()==List::server);
    stop=state.leaveStore(true);
    CHECK(stop.list&&!stop.get&&forgotten()&&!state.fetch.listDone());

    // Whichever window it was started from is the one whose closing ends it.
    CHECK(fetch.startGet());
    CHECK(has(pluginGalleryProgress(fetch,L"note",true).second,L"ストアを閉じると中止します"));
    CHECK(has(pluginGalleryProgress(fetch,L"note",false).second,L"設定を閉じるか"));
    fetch.dropGet();
    CHECK(pluginGalleryProgress(fetch,L"note",true)==pluginGalleryProgress(fetch,L"note",false));
}

void sizes(const fs::path& work) {
    const auto plugins=work/L"sizes";
    fs::remove_all(plugins);
    put(plugins/L"one"/L"plugin.json","{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"test.size.one\","
        "\"name\":\"One\",\"version\":\"1.0.0\",\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\"]}");
    put(plugins/L"one"/L"plugin.exe",std::string(3000,'x'));
    put(plugins/L"one"/L"lib"/L"a.dll",std::string(1000,'x'));
    put(plugins/L"broken"/L"plugin.json","not json");
    const auto whole=pluginFolderSize(plugins/L"one");
    CHECK(!whole.more&&whole.bytes>4000&&whole.bytes<4200);
    CHECK(pluginFolderSize(plugins/L"one",1).more);
    CHECK(pluginFolderSize(plugins/L"missing").bytes==0);
    const auto all=pluginInstalledSizes(plugins);
    CHECK(all.size()==1&&all.at(L"test.size.one").bytes==whole.bytes);
    CHECK(pluginInstalledSizes({}).empty());
}

// The cards of the store say what can be done, where it comes from and what is checked.
void cards() {
    const auto made=[](const wchar_t* version,bool package,bool digest){
        auto each=listed(version);
        each.packageUrl=package?L"https://github.com/owner/repo/releases/download/v1/a.luardex-plugin":L"";
        each.sha256=digest?std::wstring(64,L'a'):L"";
        if(!package)each.size=0;
        return each;
    };
    auto ready=plugin(L"test.ready",{made(L"1.2.0",true,true)}),open=plugin(L"test.open",{made(L"1.2.0",true,false)}),
        source=plugin(L"test.source",{made(L"1.2.0",false,false)});
    source.repository=L"owner/source";
    const auto at=[](const RegistryPlugin& each,const PluginInstalled* have=nullptr){
        return pluginStoreRow(pluginGalleryRow(each,have));
    };
    const PluginInstalled older{L"1.0.0"},same{L"1.2.0"},running{L"1.0.0",true};
    using Button=PluginStoreButton;
    const auto tier=PluginTrustTier::githubCatalog;

    auto card=pluginStoreCard(at(ready),tier,false,true);
    CHECK(card.button==Button::get&&card.label==L"入手"&&card.ready);
    CHECK(has(card.badge,L"未署名")&&has(card.badge,L"SHA-256 あり"));
    CHECK(has(card.caption,L"Author")&&has(card.caption,L"v1.2.0")&&has(card.caption,L"KB")&&has(card.caption,L"システム"));
    CHECK(!pluginStoreCard(at(ready),tier,false,false).ready); // While something else is fetched.
    card=pluginStoreCard(at(ready),tier,true,false);
    CHECK(card.button==Button::fetching&&card.label==L"取得中…"&&!card.ready);
    CHECK(has(pluginStoreCard(at(open),tier,false,true).badge,L"SHA-256 なし"));
    CHECK(has(pluginStoreCard(at(ready),PluginTrustTier::officialSigned,false,true).badge,L"公式・署名済み"));
    CHECK(pluginStoreCard(at(ready,&older),tier,false,true).label==L"アップデート");
    CHECK(pluginStoreCard(at(ready,&same),tier,false,true).label==L"導入済み");
    card=pluginStoreCard(at(ready,&running),tier,false,true); // It has to be turned off first.
    CHECK(card.button==Button::installed&&!card.ready&&has(at(ready,&running).state,L"無効にすると"));

    // Listed without a package: no button, and the reason instead of a promise.
    card=pluginStoreCard(at(source),tier,false,true);
    CHECK(card.button==Button::none&&card.label.empty()&&!card.ready&&has(card.badge,L"配布なし")&&!has(card.badge,L"SHA-256"));
    CHECK(!at(source).gets()&&has(at(source).state,L"公開されていません")&&!has(card.caption,L" B"));
    CHECK(pluginStoreCard(at(source,&older),tier,false,true).button==Button::installed&&!at(source,&older).version);
    CHECK(has(at(source,&older).state,L"公開されていません")&&!has(at(source,&same).state,L"公開されていません"));

    CHECK(pluginStoreFeatured({})==0);
    CHECK(pluginStoreFeatured({at(source),at(ready,&older),at(ready)})==2);
    CHECK(pluginStoreFeatured({at(source),at(source)})==0);

    const auto told=[](const PluginGalleryRow& row,PluginTrustTier from){
        std::wstring all;
        for(const auto& [name,what]:pluginStoreDetail(row,from))all+=name+L": "+what+L"\n";
        return all;
    };
    auto detail=told(at(ready),tier);
    CHECK(has(detail,L"owner/repo")&&has(detail,L"aaaaaaaa aaaaaaaa")&&has(detail,L"未署名")&&has(detail,L"照合します"));
    CHECK(has(told(at(open),tier),L"SHA-256: 記載なし"));
    detail=told(at(source),tier);
    CHECK(has(detail,L"owner/source")&&!has(detail,L"SHA-256: ")&&!has(detail,L"0 B")&&has(detail,L"導入できません"));
    CHECK(pluginPlaces({L"topbar",L"widget"}).size()==2&&pluginCategoryLabel(L"ai")==L"AI");

    // What stands over the question before the installation.
    CHECK(has(pluginPackageOrigin(tier,true,L"owner/repo",false),L"一致しました"));
    CHECK(has(pluginPackageOrigin(tier,false,L"owner/repo",true),L"照合していません")&&
        has(pluginPackageOrigin(tier,false,L"owner/repo",true),L"入れ替えます"));
    const auto direct=pluginPackageOrigin(PluginTrustTier::githubDirect,true,L"owner/repo",false);
    CHECK(has(direct,L"直接")&&has(direct,L"owner/repo")&&has(direct,L"確認されていません"));
    CHECK(!has(pluginPackageOrigin(PluginTrustTier::officialSigned,true,L"",false),L"未署名"));
    for(const auto failure:{RegistryFailure::network,RegistryFailure::refused,RegistryFailure::notListed,RegistryFailure::storage,
        RegistryFailure::incompatible,RegistryFailure::unreadable})
        CHECK(has(pluginDirectFailure(failure,L"why"),L"why")&&!has(pluginDirectFailure(failure,L"why"),L"再読み込み"));

    // A reading that nobody waits for any more still keeps the folder: a release is asked for after it.
    PluginGalleryFetch left;
    left.want(PluginGalleryFetch::List::server);
    left.start();
    left.leave();
    CHECK(left.reading()&&!left.busy()&&!left.startGet());
    left.listDone();
    CHECK(!left.reading()&&left.startGet());

    // The page for a repository asks for no list, and is left like the others.
    PluginGalleryState state;
    state.direct=true;
    CHECK(!state.installedShown()&&state.wanted()==PluginGalleryFetch::List::none);
    state.release=GitHubInspection{};
    state.repository=L"owner/repo";
    state.leave();
    CHECK(!state.direct&&!state.release&&state.repository.empty()&&state.installedShown());

    auto bundled=loaded(1,RegistryFailure::network);
    bundled.bundled=true;
    CHECK(has(pluginGalleryNotice(bundled,false).title,L"付属")&&pluginGalleryNotice(bundled,false).reload);
}

// Answers in place of GitHub.
class Server : public update::Transport {
public:
    struct Reply { std::string body; int status{200}; };
    std::map<std::wstring,Reply> replies;
    std::vector<update::HttpRequest> requests;
    bool offline{};
    std::function<void()> before;
    update::HttpResult get(const update::HttpRequest& request,const update::HttpSink& sink,HANDLE cancel) override {
        requests.push_back(request);
        update::HttpResult result;
        if(before)before();
        if(cancel&&WaitForSingleObject(cancel,0)==WAIT_OBJECT_0){
            result.failure=update::HttpFailure::cancelled;
            return result;
        }
        if(offline)return result; // As it is made: no connection.
        const auto found=replies.find(request.url);
        result.status=found==replies.end()?404:found->second.status;
        result.failure=result.status==200?update::HttpFailure::none:update::HttpFailure::status;
        if(result.status!=200)return result;
        for(size_t at=0;at<found->second.body.size();at+=1000){
            const auto piece=std::string_view(found->second.body).substr(at,1000);
            if(!sink(piece.data(),piece.size(),0)){result.failure=update::HttpFailure::sink;break;}
        }
        return result;
    }
};
std::string slurp(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),{}};
}
std::string narrow(const std::wstring& text) { return winrt::to_string(text); }

// The list without a key, and packages from it and from a repository that was named. No network.
void store(const fs::path& work) {
    const auto data=work/L"store",plugins=data/L"plugins",staging=data/L"plugin-staging";
    fs::remove_all(data);
    fs::create_directories(plugins);
    put(work/L"store-source"/L"plugin.json","{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"io.github.example.one\","
        "\"name\":\"One\",\"version\":\"1.0.0\",\"entry\":\"one.exe\",\"contributes\":[\"topbar\"],"
        "\"permissions\":[\"events:theme\"]}");
    put(work/L"store-source"/L"one.exe","not a program; never started");
    std::wstring error;
    const auto archive=work/L"store-one.luardex-plugin";
    fs::remove(archive);
    CHECK(packPlugin(work/L"store-source",archive,error));
    const auto bytes=slurp(archive);
    const auto digest=narrow(update::sha256File(archive));
    const std::wstring url=L"https://github.com/example/one/releases/download/v1/one.luardex-plugin";

    Server catalog,api,packages;
    StoreEnvironment environment;
    environment.data=data;
    environment.catalog=&catalog;
    environment.api=&api;
    environment.packages=&packages;
    const auto list=[&](const std::string& time,const std::string& more,const std::string& permissions="\"events:theme\""){
        return "{\"catalogVersion\":1,\"updatedAt\":\""+time+"\",\"plugins\":[{\"id\":\"io.github.example.one\","
            "\"name\":\"One\",\"author\":\"A\",\"summary\":\"S\",\"description\":\"D\",\"category\":\"ai\",\"license\":\"MIT\","
            "\"repository\":\"example/one\",\"version\":\"1.0.0\",\"permissions\":["+permissions+"],"
            "\"contributes\":[\"topbar\"],"+more+"}]}";
    };
    const auto package=[&](const std::string& hash,size_t size){
        return "\"status\":\"available\",\"publishedAt\":\"2026-12-01T00:00:00Z\",\"packageUrl\":\""+narrow(url)+
            "\",\"size\":"+std::to_string(size)+(hash.empty()?"":",\"sha256\":\""+hash+"\"");
    };
    const auto nothingLeft=[&]{
        for(const auto& folder:{data/L"github-store"/L"downloads",staging})
            if(fs::exists(folder)&&!fs::is_empty(folder))return false;
        return true;
    };
    const auto get=[&](std::stop_token stop={}){
        return getStorePackage(environment,L"io.github.example.one",L"1.0.0",plugins,staging,luardexPluginHost(),stop);
    };
    using Failure=RegistryFailure;

    // Nothing yet, then what came with the application, then what the server gives, whichever is newer.
    CHECK(loadStoreCatalog(environment).failure==Failure::notPrepared&&get().failure==Failure::notPrepared);
    environment.bundled=list("2026-12-02T00:00:00Z","\"status\":\"source\"");
    auto load=loadStoreCatalog(environment);
    CHECK(load.index&&load.bundled&&load.cached&&load.failure==Failure::none);
    CHECK(load.index->plugins[0].repository==L"example/one"&&searchPluginRegistry(*load.index,L"one",L"ai").size()==1);
    CHECK(get().failure==Failure::notListed&&packages.requests.empty()); // Listed without a package.
    load=refreshStoreCatalog(environment); // Not there: the bundled one, with the reason.
    CHECK(load.index&&load.bundled&&load.failure==Failure::network&&!load.error.empty());
    catalog.offline=true;
    CHECK(refreshStoreCatalog(environment).failure==Failure::network);
    catalog.offline=false;
    catalog.replies[storeCatalogUrl]={"<html>not a list</html>"};
    load=refreshStoreCatalog(environment);
    CHECK(load.index&&load.bundled&&load.failure==Failure::refused&&!fs::exists(data/L"github-store"/L"catalog.json"));
    catalog.replies[storeCatalogUrl]={std::string(storeCatalogBytes+1,' ')};
    CHECK(refreshStoreCatalog(environment).failure==Failure::refused);
    catalog.replies[storeCatalogUrl]={list("2026-12-01T00:00:00Z","\"status\":\"source\"")};
    CHECK(refreshStoreCatalog(environment).bundled); // An older one does not take the place of a newer one.
    catalog.replies[storeCatalogUrl]={list("2026-12-03T00:00:00Z",package(digest,bytes.size()))};
    load=refreshStoreCatalog(environment);
    CHECK(load.index&&!load.bundled&&!load.cached&&load.failure==Failure::none);
    catalog.offline=true;
    load=refreshStoreCatalog(environment);
    CHECK(load.index&&load.cached&&!load.bundled&&load.failure==Failure::network);
    catalog.offline=false;
    for(const auto& request:catalog.requests)CHECK(request.url==storeCatalogUrl);

    // Only what matches is given, opened and not installed; nothing else stays on the disk.
    packages.replies[url]={bytes};
    auto got=get();
    CHECK(got.package&&!got.undigested&&got.package->manifest.id==L"io.github.example.one");
    CHECK(fs::is_empty(plugins)&&fs::is_empty(data/L"github-store"/L"downloads"));
    discardPluginPackage(*got.package);
    CHECK(nothingLeft());
    const auto refused=[&](const std::string& as,Failure why){
        catalog.replies[storeCatalogUrl]={as};
        CHECK(!refreshStoreCatalog(environment).cached);
        const auto result=get();
        CHECK(!result.package&&result.failure==why&&!result.error.empty()&&nothingLeft());
    };
    refused(list("2026-12-04T00:00:00Z",package(std::string(64,'a'),bytes.size())),Failure::refused);
    refused(list("2026-12-04T00:00:00Z",package(digest,bytes.size()-1)),Failure::refused);
    refused(list("2026-12-04T00:00:00Z",package(digest,bytes.size()+1)),Failure::refused);
    refused(list("2026-12-04T00:00:00Z",package(digest,bytes.size()),""),Failure::refused); // It asks for more than is told.
    CHECK(getStorePackage(environment,L"io.github.example.one",L"2.0.0",plugins,staging).failure==Failure::notListed);
    catalog.replies[storeCatalogUrl]={list("2026-12-05T00:00:00Z",package("",bytes.size()))};
    refreshStoreCatalog(environment);
    got=get();
    CHECK(got.package&&got.undigested); // Told as not compared.
    discardPluginPackage(*got.package);
    packages.replies[url]={"short"};
    CHECK(get().failure==Failure::refused&&nothingLeft());
    packages.replies[url]={{},500};
    CHECK(get().failure==Failure::network&&nothingLeft());
    std::stop_source stop;
    packages.replies[url]={bytes};
    packages.before=[&]{stop.request_stop();};
    CHECK(get(stop.get_token()).failure==Failure::cancelled&&nothingLeft());
    packages.before={};
    ULONGLONG now=0;
    environment.clock=[&]{return now+=700000;};
    CHECK(get().failure==Failure::network&&nothingLeft()); // It takes too long.
    environment.clock=[]{return GetTickCount64();};

    // A repository that the user names.
    const GitHubTarget target{L"example",L"one",L""};
    const auto asset=[&](const std::string& name,size_t size){
        return "{\"name\":\""+name+"\",\"size\":"+std::to_string(size)+",\"browser_download_url\":"
            "\"https://github.com/example/one/releases/download/v1/"+name+"\"}";
    };
    const auto release=[](const std::string& assets,const char* pre="false"){
        return "{\"tag_name\":\"v1\",\"draft\":false,\"prerelease\":"+std::string(pre)+",\"assets\":["+assets+"]}";
    };
    const std::wstring latest=L"https://api.github.com/repos/example/one/releases/latest",
        all=L"https://api.github.com/repos/example/one/releases?per_page=5";
    CHECK(inspectGitHubRelease(environment,target).failure==Failure::notListed); // No such repository.
    api.replies[all]={"[]"};
    CHECK(inspectGitHubRelease(environment,target).failure==Failure::notListed);
    api.replies[all]={"["+release(asset("one.luardex-plugin",bytes.size()),"true")+"]"};
    auto found=inspectGitHubRelease(environment,target);
    CHECK(found.release&&found.release->prerelease&&found.release->packages.size()==1&&found.failure==Failure::none);
    api.replies[latest]={release(asset("one.luardex-plugin",bytes.size())+","+asset("one.luardex-plugin.sha256",64))};
    api.requests.clear();
    found=inspectGitHubRelease(environment,target);
    CHECK(found.release&&!found.release->prerelease&&api.requests.size()==1&&api.requests[0].url==latest&&
        api.requests[0].accept==L"application/vnd.github+json");
    const auto withDigest=found.release->packages[0];
    auto without=withDigest;
    without.digestUrl.clear();
    CHECK(has(pluginAssetLine(withDigest),L"ファイルあり")&&has(pluginAssetLine(without),L"ファイルなし"));
    api.replies[latest]={release("")};
    found=inspectGitHubRelease(environment,target);
    CHECK(found.release&&found.failure==Failure::notListed&&!found.error.empty());
    api.replies[latest]={"{}"};
    CHECK(inspectGitHubRelease(environment,target).failure==Failure::refused);
    api.replies[latest]={{},403}; // Asked too often.
    CHECK(inspectGitHubRelease(environment,target).failure==Failure::network);
    api.requests.clear();
    CHECK(inspectGitHubRelease(environment,{L"..",L"one",L""}).failure==Failure::refused&&
        inspectGitHubRelease(environment,{L"example",L"one",L"a/b"}).failure==Failure::refused&&api.requests.empty());
    CHECK(inspectGitHubRelease(environment,{L"example",L"one",L"v9"}).failure==Failure::notListed&&api.requests.size()==1);

    const auto take=[&](const GitHubAsset& each){return getGitHubPackage(environment,each,plugins,staging);};
    got=take(without);
    CHECK(got.package&&got.undigested);
    discardPluginPackage(*got.package);
    // The digest is read first. Without a good one nothing is taken, not even as unchecked.
    const auto side=withDigest.digestUrl;
    for(const auto& bad:{std::string{},std::string("none"),std::string(64,'a'),digest+"  another.luardex-plugin",
        std::string(storeSidecarBytes+1,'a')}){
        packages.replies[side]={bad};
        CHECK(take(withDigest).failure==Failure::refused&&nothingLeft());
    }
    packages.replies.erase(side);
    packages.requests.clear();
    CHECK(take(withDigest).failure==Failure::network&&packages.requests.size()==1&&packages.requests[0].url==side);
    packages.replies[side]={digest+"  one.luardex-plugin\n"};
    got=take(withDigest);
    CHECK(got.package&&!got.undigested&&fs::is_empty(plugins));
    discardPluginPackage(*got.package);
    CHECK(nothingLeft());
    packages.requests.clear();
    auto elsewhere=without;
    elsewhere.url=L"https://example.com/one.luardex-plugin";
    CHECK(take(elsewhere).failure==Failure::refused);
    elsewhere=withDigest;
    elsewhere.digestUrl=L"https://github.com/other/one/releases/download/v1/one.luardex-plugin.sha256";
    CHECK(take(elsewhere).failure==Failure::refused&&packages.requests.empty());
    packages.replies[url]={"PK not an archive"};
    without.size=17;
    CHECK(take(without).failure==Failure::unreadable&&nothingLeft());

    // The transports of the application go nowhere else.
    using update::allowedRequestUrl;
    const auto lists=storeCatalogHttp(),releases=storeApiHttp();
    CHECK(!lists.loopbackHttp&&!releases.loopbackHttp&&lists.agent==L"Luardex"&&releases.agent==L"Luardex");
    CHECK(allowedRequestUrl(storeCatalogUrl,lists)&&!allowedRequestUrl(storeCatalogUrl,releases));
    CHECK(allowedRequestUrl(latest,releases)&&!allowedRequestUrl(latest,lists)&&!allowedRequestUrl(url,releases));
    CHECK(!allowedRequestUrl(L"http://raw.githubusercontent.com/a",lists)&&!allowedRequestUrl(L"https://example.com/a",lists));
}

void standIn(const fs::path& work) {
    const auto data=work/L"DesktopExtension.Dev",plugins=data/L"plugins";
    fs::remove_all(data);
    fs::create_directories(plugins);
    const auto list=[&](const char* state){
        put(data/L"gallery-qa.txt",state);
        return pluginGalleryList(data,{});
    };
    const auto ok=list("ok");
    CHECK(ok.index&&ok.index->plugins.size()>pluginGalleryPageSize&&ok.failure==RegistryFailure::none);
    CHECK(list("cached").index&&list("cached").failure==RegistryFailure::network);
    CHECK(list("empty").index&&list("empty").index->plugins.empty());
    CHECK(list("notPrepared").unavailable);
    CHECK(!list("network").index&&list("network").failure==RegistryFailure::network);
    CHECK(list("refused").failure==RegistryFailure::refused);
    CHECK(list("storage").failure==RegistryFailure::storage);
    put(data/L"gallery-qa.txt","slow");
    std::stop_source stop;
    stop.request_stop();
    const auto before=GetTickCount64();
    CHECK(pluginGalleryList(data,stop.get_token()).failure==RegistryFailure::cancelled);
    CHECK(GetTickCount64()-before<2000);
    CHECK(pluginGalleryKept(data).index.has_value());

    // Fetched ones give a package that says what the list says: a plain one, one that asks for much, a long name.
    put(data/L"gallery-qa.txt","ok");
    size_t fetched=0;
    for(const size_t at:{0u,1u,3u}){
        const auto& each=ok.index->plugins[at];
        const auto row=pluginGalleryRow(each,nullptr);
        CHECK(row.action==PluginGalleryAction::install);
        const auto got=pluginGalleryPackage(data,each.id,row.version->version,plugins,{});
        if(!got.package)std::fprintf(stderr,"%ls\n",got.error.c_str());
        CHECK(got.package&&got.package->manifest.id==each.id&&got.package->manifest.version==row.version->version);
        CHECK(registryPackageMismatch(*got.package,each,[&]{ // All but the bytes, which are made up here.
            auto version=*row.version;
            version.sha256=got.package->sha256;
            return version;
        }()).empty());
        CHECK(got.package->manifest.permissions.size()==row.version->permissions.size());
        std::wstring refused; // The preview is one that the installed page can draw.
        CHECK(parsePluginPreview(got.package->manifest.preview,refused).has_value());
        std::wstring error;
        CHECK(installPluginPackage(*got.package,data,error));
        discardPluginPackage(*got.package);
        ++fetched;
    }
    CHECK(fetched==3&&pluginInstalledSizes(plugins).size()==fetched);
    CHECK(pluginGalleryRow(ok.index->plugins[2],nullptr).action==PluginGalleryAction::appUpdate);
    CHECK(pluginGalleryPackage(data,L"qa.sample.none",L"1.1.0",plugins,{}).failure==RegistryFailure::notListed);
    CHECK(pluginGalleryTier()==PluginTrustTier::githubCatalog&&list("bundled").bundled);
    put(data/L"gallery-qa.txt","ok");
    const auto release=pluginGalleryRelease(data,{L"example",L"one",L""},{});
    CHECK(release.release&&release.release->packages.size()==2);
    const auto direct=pluginGalleryDirect(data,release.release->packages[1],plugins,{});
    CHECK(direct.package&&direct.undigested);
    discardPluginPackage(*direct.package);
    CHECK(!pluginGalleryRelease(work/L"DesktopExtension",{L"example",L"one",L""},{}).release);
    put(data/L"gallery-qa.txt","network");
    CHECK(pluginGalleryPackage(data,L"qa.sample.p01",L"1.1.0",plugins,{}).failure==RegistryFailure::network);

    // Not on the profile that is really used.
    const auto real=work/L"DesktopExtension";
    CHECK(!pluginGalleryList(real,{}).index);
    CHECK(!pluginGalleryPackage(real,L"qa.sample.p01",L"1.1.0",real/L"plugins",{}).package);
    CHECK(!fs::exists(real));
}
}

int wmain(int count,wchar_t** arguments) {
    if(count<2)return 2;
    winrt::init_apartment();
    const fs::path work=arguments[1];
    fs::create_directories(work);
    notices();
    rows();
    paging();
    refresh();
    order();
    bothOpen();
    sizes(work);
    cards();
    store(work);
    standIn(work);
    std::puts("plugin gallery: ok");
    return 0;
}
