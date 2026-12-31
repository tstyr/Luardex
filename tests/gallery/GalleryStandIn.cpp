// Stands in for the list of published plugins when the screens of the gallery are checked (LuardexGalleryQa). It
// takes the place of src/plugins/plugin_gallery_source.cpp; the application itself has no way to reach it.
// The state to show is one word in gallery-qa.txt of the profile folder, read at each fetch:
//   ok, cached, bundled, notPrepared, network, refused, storage, empty, slow
// It works only on a folder whose name ends in ".Dev", the development profile, so that nothing made up here
// reaches the plugins that are really used.
#include "plugins/plugin_gallery_source.h"
#include <fstream>

namespace dx {
namespace {
constexpr wchar_t notDevelopment[]=L"確認用のビルドは --dev-profile で起動してください。";
bool development(const fs::path& data) { return data.filename().wstring().ends_with(L".Dev"); }
std::string state(const fs::path& data) {
    std::ifstream in(data/L"gallery-qa.txt");
    std::string word;
    in>>word;
    if(word.starts_with("\xEF\xBB\xBF"))word.erase(0,3);
    return word.empty()?"ok":word;
}
std::wstring number(int value) { return (value<10?L"0":L"")+std::to_wstring(value); }

// 26 plugins: two pages, every category, one that needs a newer Luardex, long words and a homepage, one without a
// SHA-256 and one without a package.
RegistryIndex made() {
    RegistryIndex index;
    index.sequence=1;
    index.generatedAt=L"2026-01-01T00:00:00Z";
    const auto categories=pluginRegistryCategories();
    for(int at=1;at<=26;++at){
        RegistryPlugin plugin;
        plugin.id=L"qa.sample.p"+number(at);
        plugin.name=L"確認用プラグイン "+number(at);
        plugin.author=at%2?L"Sample Author":L"見本の作者";
        plugin.summary=L"画面を確かめるための、作り物のプラグインです。";
        plugin.description=L"このプラグインは実在しません。導入すると、プログラムの代わりに短い文字のファイルが入ります。";
        plugin.category=categories[static_cast<size_t>(at-1)%categories.size()];
        plugin.license=L"MIT";
        plugin.tags={L"qa",at%3?L"見本":L"sample"};
        RegistryVersion version;
        version.version=L"1.1.0";
        version.contributes={L"topbar"};
        if(at%2)version.permissions={L"events:theme"};
        if(at==2)version.permissions={L"events:theme",L"events:media",L"events:window",L"events:network",
            L"events:apps",L"events:weather"};
        version.size=40000ull*static_cast<unsigned>(at);
        version.publishedAt=L"2026-01-02T03:04:05Z";
        version.sha256=std::wstring(64,L'0');
        version.packageUrl=L"https://github.com/example/example/releases/download/v1.1.0/sample.luardex-plugin";
        if(at==3){
            version.minHostVersion=L"99.0.0";
            plugin.name=L"確認用プラグイン 03（新しい版の本体が必要）";
        }
        if(at==4){
            plugin.name=L"確認用プラグイン 04 とても長い名前のときに折り返しと切れ方を確かめる";
            plugin.summary=L"長い説明文です。一覧の幅より長くなるように、同じ意味の言葉を続けて並べて、"
                L"折り返したあとの行の高さと、隣の行との間隔を確かめます。";
            plugin.homepage=L"https://example.com/sample";
        }
        plugin.repository=L"example/example";
        if(at==5)version.sha256.clear();
        if(at==7){ // Listed, with nothing to get.
            version.packageUrl.clear();
            version.sha256.clear();
            version.publishedAt.clear();
            version.size=0;
        }
        if(at==8)plugin.category=L"ai";
        plugin.versions={version};
        index.plugins.push_back(std::move(plugin));
    }
    index.skipped={{L"版の形式が正しくありません",2}};
    return index;
}
RegistryLoad told(const std::string& word) {
    RegistryLoad load;
    const auto failed=[&](RegistryFailure failure,const wchar_t* why){
        load.failure=failure;
        load.error=why;
        return load;
    };
    if(word=="notPrepared"){
        load.unavailable=true;
        return failed(RegistryFailure::notPrepared,L"一覧はまだ用意されていません");
    }
    if(word=="network")return failed(RegistryFailure::network,L"サーバーに接続できません");
    if(word=="refused")return failed(RegistryFailure::refused,L"一覧の署名が正しくありません");
    if(word=="storage")return failed(RegistryFailure::storage,L"一覧の控えを保存できません");
    load.index=made();
    if(word=="empty"){
        load.index->plugins.clear();
        load.index->skipped.clear();
    }
    if(word=="cached"||word=="bundled"){
        load.cached=true;
        load.bundled=word=="bundled";
        return failed(RegistryFailure::network,L"サーバーに接続できません");
    }
    return load;
}
bool put(const fs::path& file,const std::string& bytes) {
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out<<bytes;
    return out.good();
}
std::string narrow(const std::wstring& text) { return winrt::to_string(text); }
// A package of the listed plugin, made here and opened as a fetched one would be.
RegistryPackage package(const fs::path& data,const RegistryPlugin& plugin,const RegistryVersion& version,
    const fs::path& plugins,std::stop_token stop) {
    const auto failed=[](RegistryFailure failure,std::wstring why){
        return RegistryPackage{std::nullopt,failure,std::move(why)};
    };
    const auto source=data/L"gallery-qa"/plugin.id;
    std::error_code error;
    fs::create_directories(source,error);
    std::string permissions;
    for(const auto& permission:version.permissions)
        permissions+=(permissions.empty()?"\"":",\"")+narrow(permission)+"\"";
    const auto manifest="{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\""+narrow(plugin.id)+
        "\",\"name\":\""+narrow(plugin.name)+"\",\"version\":\""+narrow(version.version)+
        "\",\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\"],\"permissions\":["+permissions+
        "],\"preview\":{\"view\":{\"type\":\"column\",\"children\":[{\"type\":\"text\",\"text\":\""+
        narrow(L"確認用の見本")+"\"},{\"type\":\"progress\",\"value\":0.4}]}}}";
    if(error||!put(source/L"plugin.json",manifest)||!put(source/L"plugin.exe","not a program"))
        return failed(RegistryFailure::storage,L"確認用のパッケージを作れません");
    auto archive=source;
    archive+=pluginPackageExtension;
    std::wstring why;
    if(!packPlugin(source,archive,why))return failed(RegistryFailure::unreadable,why);
    auto opened=openPluginPackage(archive,plugins,data/L"plugin-staging",why,luardexPluginHost(),stop);
    fs::remove(archive,error);
    if(!opened)return failed(RegistryFailure::unreadable,why);
    return {std::move(opened),RegistryFailure::none,{}};
}
}

bool pluginGalleryUsable() { return true; }
PluginTrustTier pluginGalleryTier() { return PluginTrustTier::githubCatalog; } // Its lists are made here: never told as signed.

// The kept copy is what the last "ok" would have left.
RegistryLoad pluginGalleryKept(const fs::path& data) {
    if(!development(data))return told("notPrepared");
    const auto word=state(data);
    if(word=="notPrepared"||word=="storage"||word=="refused")return told(word);
    auto load=told(word=="empty"?word:"ok");
    load.cached=true;
    return load;
}
RegistryLoad pluginGalleryList(const fs::path& data,std::stop_token stop) {
    if(!development(data)){
        RegistryLoad load;
        load.failure=RegistryFailure::storage;
        load.error=notDevelopment;
        return load;
    }
    const auto word=state(data);
    // "slow" waits as a slow line would, and ends at once when asked to; the others take a moment.
    for(int waited=0;waited<(word=="slow"?150:3)&&!stop.stop_requested();++waited)Sleep(100);
    if(stop.stop_requested()){
        RegistryLoad load;
        load.failure=RegistryFailure::cancelled;
        load.error=L"中止しました";
        return load;
    }
    return told(word);
}
RegistryPackage pluginGalleryPackage(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop) {
    const auto failed=[](RegistryFailure failure,const wchar_t* why){
        return RegistryPackage{std::nullopt,failure,why};
    };
    if(!development(data))return failed(RegistryFailure::storage,notDevelopment);
    const auto word=state(data);
    for(int waited=0;waited<(word=="slow"?100:5)&&!stop.stop_requested();++waited)Sleep(100);
    if(stop.stop_requested())return failed(RegistryFailure::cancelled,L"中止しました");
    if(word=="network"||word=="cached")return failed(RegistryFailure::network,L"サーバーに接続できません");
    if(word=="refused")return failed(RegistryFailure::refused,L"パッケージの内容が一覧と違います");
    if(word=="storage")return failed(RegistryFailure::storage,L"ダウンロードを保存できません");
    const auto index=made();
    for(const auto& plugin:index.plugins){
        if(plugin.id!=id)continue;
        for(const auto& each:plugin.versions)
            if(each.version==version)return package(data,plugin,each,plugins,stop);
    }
    return failed(RegistryFailure::notListed,L"一覧にありません");
}
// Two packages, one with a SHA-256 file. "empty" is a repository without releases.
GitHubInspection pluginGalleryRelease(const fs::path& data,const GitHubTarget& target,std::stop_token stop) {
    const auto failed=[](RegistryFailure failure,const wchar_t* why){return GitHubInspection{std::nullopt,failure,why};};
    if(!development(data))return failed(RegistryFailure::storage,notDevelopment);
    const auto word=state(data);
    for(int waited=0;waited<(word=="slow"?100:5)&&!stop.stop_requested();++waited)Sleep(100);
    if(stop.stop_requested())return failed(RegistryFailure::cancelled,L"中止しました");
    if(word=="network"||word=="cached"||word=="bundled")return failed(RegistryFailure::network,L"サーバーに接続できません");
    if(word=="refused")return failed(RegistryFailure::refused,L"GitHub の応答の形式が正しくないため使いません");
    if(word=="empty")return failed(RegistryFailure::notListed,L"このリポジトリにはリリースがありません");
    GitHubRelease release;
    release.owner=target.owner;
    release.repository=target.repository;
    release.tag=target.tag.empty()?L"v1.1.0":target.tag;
    release.title=L"確認用のリリース";
    release.notes=L"・画面を確かめるための、作り物のリリースです。\n・<b>この文字は太字になりません</b>";
    release.publishedAt=L"2026-01-02T03:04:05Z";
    release.prerelease=true;
    const auto base=L"https://github.com/"+release.name()+L"/releases/download/"+release.tag+L"/";
    release.packages={{L"sample.luardex-plugin",base+L"sample.luardex-plugin",40000,base+L"sample.luardex-plugin.sha256"},
        {L"sample-without-digest.luardex-plugin",base+L"sample-without-digest.luardex-plugin",80000,{}}};
    return {std::move(release),RegistryFailure::none,{}};
}
RegistryPackage pluginGalleryDirect(const fs::path& data,const GitHubAsset& asset,const fs::path& plugins,
    std::stop_token stop) {
    auto got=pluginGalleryPackage(data,L"qa.sample.p01",L"1.1.0",plugins,stop);
    got.undigested=asset.digestUrl.empty();
    return got;
}
}
