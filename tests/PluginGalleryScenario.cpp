// What the plugin page says about the list of published plugins, in what order, and which fetch may run; and the
// stand-in that the screens are checked with. No window, no thread, nothing from the network.
#include "plugins/plugin_gallery.h"
#include "plugins/plugin_gallery_source.h"
#include "plugins/plugin_view.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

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
    sizes(work);
    standIn(work);
    std::puts("plugin gallery: ok");
    return 0;
}
