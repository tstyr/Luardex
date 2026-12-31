#include "plugins/github_store.h"

#include "resources/resource_ids.h"
#include "update/files.h"
#include "update/signature.h"

namespace dx {
namespace {
constexpr wchar_t cancelledText[]=L"取り消しました";
constexpr wchar_t overdueText[]=L"時間の上限を超えたため中止しました";
constexpr wchar_t noFolder[]=L"データの保存先を使えません";

fs::path folderOf(const StoreEnvironment& environment) { return environment.data/L"github-store"; }
void note(const StoreEnvironment& environment,std::wstring_view what,DWORD error) {
    if(environment.report)environment.report(std::wstring(what)+L" (error "+std::to_wstring(error)+L")");
}
bool makeFolder(const StoreEnvironment& environment,const fs::path& folder) {
    std::error_code error;
    fs::create_directories(folder,error);
    if(error)note(environment,L"Plugin store folder not made",static_cast<DWORD>(error.value()));
    return !error;
}
update::HttpOptions httpFor(std::span<const std::wstring_view> hosts) {
    update::HttpOptions options;
    options.hosts.assign(hosts.begin(),hosts.end());
    options.agent=L"Luardex";
    return options;
}
// An event that a stop_token sets, as the transfers take one.
class StopEvent {
public:
    explicit StopEvent(const std::stop_token& stop):signal_(stop,Set{handle_.value}) {}
    HANDLE get() const { return handle_.value; }
private:
    struct Handle {
        HANDLE value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        ~Handle() { if(value)CloseHandle(value); }
    };
    struct Set {
        HANDLE event;
        void operator()() const { if(event)SetEvent(event); }
    };
    Handle handle_; // Outlives the callback below.
    std::stop_callback<Set> signal_;
};
struct Removed {
    fs::path path;
    ~Removed() { DeleteFileW(path.c_str()); }
};

RegistryFailure failureOf(update::HttpFailure failure) {
    using update::HttpFailure;
    switch(failure){
    case HttpFailure::cancelled:return RegistryFailure::cancelled;
    case HttpFailure::tls:
    case HttpFailure::redirect:
    case HttpFailure::tooLarge:return RegistryFailure::refused;
    case HttpFailure::sink:return RegistryFailure::storage;
    default:return RegistryFailure::network;
    }
}
struct Answer {
    std::string body;
    int status{};
    RegistryFailure failure{}; // none: body is the whole answer.
    std::wstring error;
};
// A short answer, held in memory and never longer than limit.
Answer ask(const StoreEnvironment& environment,update::Transport* transport,std::span<const std::wstring_view> hosts,
    const std::wstring& url,std::size_t limit,const wchar_t* accept,std::stop_token stop) {
    Answer answer;
    const auto fail=[&](RegistryFailure failure,std::wstring error){
        answer.body.clear();
        answer.failure=failure;
        answer.error=std::move(error);
        return answer;
    };
    // The transport holds itself to the hosts as well, on every redirect.
    if(!transport||!storeUrlAllowed(url,hosts))return fail(RegistryFailure::refused,L"許可していない配布元のため中止しました");
    if(stop.stop_requested())return fail(RegistryFailure::cancelled,cancelledText);
    const StopEvent stopping(stop);
    if(!stopping.get())return fail(RegistryFailure::storage,L"取得を始められません");
    const auto due=environment.clock()+environment.answerMs;
    bool late=false,larger=false;
    auto result=transport->get({url,{},limit,accept},[&](const char* data,size_t size,unsigned long long){
        if(environment.clock()>=due){late=true;return false;}
        if(size>limit-answer.body.size()){larger=true;return false;}
        answer.body.append(data,size);
        return true;
    },stopping.get());
    answer.status=result.status;
    if(stop.stop_requested())return fail(RegistryFailure::cancelled,cancelledText);
    if(late)return fail(RegistryFailure::network,overdueText);
    if(larger)result.failure=update::HttpFailure::tooLarge;
    if(result.ok())return answer;
    if(result.failure==update::HttpFailure::none)result.failure=update::HttpFailure::status;
    return fail(failureOf(result.failure),update::httpFailureText(result));
}

// ---- The list

RegistryIndex indexOf(StoreCatalog catalog) {
    RegistryIndex index;
    index.generatedAt=std::move(catalog.updatedAt);
    for(auto& [reason,count]:catalog.skipped)index.skipped.push_back({std::move(reason),count});
    for(auto& entry:catalog.plugins){
        RegistryPlugin plugin;
        plugin.id=std::move(entry.id);
        plugin.name=std::move(entry.name);
        plugin.author=std::move(entry.author);
        plugin.summary=std::move(entry.summary);
        plugin.description=std::move(entry.description);
        plugin.category=std::move(entry.category);
        plugin.homepage=std::move(entry.homepage);
        plugin.license=std::move(entry.license);
        plugin.tags=std::move(entry.tags);
        plugin.repository=std::move(entry.repository);
        RegistryVersion version;
        version.version=std::move(entry.version);
        version.minHostVersion=std::move(entry.minHostVersion);
        version.needs=std::move(entry.needs);
        version.permissions=std::move(entry.permissions);
        version.contributes=std::move(entry.contributes);
        version.packageUrl=std::move(entry.packageUrl);
        version.sha256=std::move(entry.sha256);
        version.publishedAt=std::move(entry.publishedAt);
        version.size=entry.size;
        plugin.versions.push_back(std::move(version));
        index.plugins.push_back(std::move(plugin));
    }
    return index;
}

// ---- A package

struct Package {
    std::wstring url,sha256; // sha256 is empty when there is nothing to compare with.
    unsigned long long size{};
};
struct Download {
    fs::path file; // Empty when there is none.
    RegistryFailure failure{};
    std::wstring error;
};
Download download(const StoreEnvironment& environment,const Package& package,std::stop_token stop) {
    const auto fail=[](RegistryFailure failure,std::wstring error){return Download{{},failure,std::move(error)};};
    if(environment.data.empty()||!environment.packages)return fail(RegistryFailure::storage,noFolder);
    if(!pluginRegistryPackageUrl(package.url)||!storeUrlAllowed(package.url,storePackageHosts)||!package.size||
        package.size>storePackageBytes||(!package.sha256.empty()&&!storeDigest(package.sha256)))
        return fail(RegistryFailure::refused,L"配布元の情報が正しくないため、取得しません");
    if(stop.stop_requested())return fail(RegistryFailure::cancelled,cancelledText);
    const StopEvent stopping(stop);
    if(!stopping.get())return fail(RegistryFailure::storage,L"取得を始められません");
    const auto folder=folderOf(environment)/L"downloads";
    if(!makeFolder(environment,folder))return fail(RegistryFailure::storage,L"ダウンロード先を用意できません");
    // One fixed name: nothing from the list, the release or the server decides where it goes.
    const auto target=folder/(L"package"+std::wstring(storePackageExtension));
    const HANDLE file=CreateFileW(target.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE){
        note(environment,L"Plugin store download not made",GetLastError());
        return fail(RegistryFailure::storage,L"ダウンロード先にファイルを作れません");
    }
    unsigned long long received=0;
    bool larger=false,late=false;
    const auto due=environment.clock()+environment.packageMs;
    update::HttpResult result;
    try{
        result=environment.packages->get({package.url,{},package.size},
            [&](const char* data,size_t size,unsigned long long){
                if(environment.clock()>=due){late=true;return false;}
                if(size>package.size-received){larger=true;return false;}
                DWORD written{};
                if(!WriteFile(file,data,static_cast<DWORD>(size),&written,nullptr)||written!=size)return false;
                received+=size;
                return true;
            },stopping.get());
    }catch(...){
        CloseHandle(file);
        DeleteFileW(target.c_str());
        throw;
    }
    const bool flushed=FlushFileBuffers(file)!=FALSE;
    CloseHandle(file);
    const auto drop=[&](RegistryFailure failure,std::wstring error){
        DeleteFileW(target.c_str());
        return fail(failure,std::move(error));
    };
    if(stop.stop_requested()||result.failure==update::HttpFailure::cancelled)
        return drop(RegistryFailure::cancelled,cancelledText);
    if(larger||result.failure==update::HttpFailure::tooLarge)
        return drop(RegistryFailure::refused,L"パッケージが配布元の示した大きさを超えたため中止しました");
    if(late)return drop(RegistryFailure::network,overdueText);
    if(!result.ok()){
        if(result.failure==update::HttpFailure::none)result.failure=update::HttpFailure::status;
        return drop(failureOf(result.failure),update::httpFailureText(result));
    }
    if(!flushed)return drop(RegistryFailure::storage,L"ダウンロードを保存できません");
    if(received!=package.size)
        return drop(RegistryFailure::refused,L"パッケージの大きさが配布元の示したものと違うため使いません");
    if(!package.sha256.empty()&&update::sha256File(target)!=package.sha256)
        return drop(RegistryFailure::refused,L"パッケージの SHA-256 が一致しないため使いません");
    return {target,RegistryFailure::none,{}};
}
// Downloaded and opened. The unpacked bytes are the compared ones: the digest is asked of what was opened as well.
RegistryPackage fetchAndOpen(const StoreEnvironment& environment,const Package& package,const fs::path& plugins,
    const fs::path& staging,const PluginHostInfo& host,std::stop_token stop) {
    const auto fail=[](RegistryFailure failure,std::wstring error){
        return RegistryPackage{std::nullopt,failure,std::move(error)};
    };
    const auto fetched=download(environment,package,stop);
    if(fetched.file.empty())return fail(fetched.failure,fetched.error);
    const Removed removed{fetched.file}; // The opened copy is what is installed.
    std::wstring error;
    PluginOpenFailure why{};
    auto opened=openPluginPackage(fetched.file,plugins,staging,error,host,stop,&why);
    if(stop.stop_requested()){
        if(opened)discardPluginPackage(*opened);
        return fail(RegistryFailure::cancelled,cancelledText);
    }
    if(!opened)
        return fail(why==PluginOpenFailure::unsupported?RegistryFailure::incompatible:
            why==PluginOpenFailure::storage?RegistryFailure::storage:RegistryFailure::unreadable,std::move(error));
    if(!package.sha256.empty()&&opened->sha256!=package.sha256){
        discardPluginPackage(*opened);
        return fail(RegistryFailure::refused,L"パッケージの SHA-256 が一致しないため使いません");
    }
    return {std::move(opened),RegistryFailure::none,{},package.sha256.empty()};
}

// The list that was built into this program (src/resources/app.rc); empty in one without it, such as a test.
std::string bundledCatalog() {
    const auto selfModule=GetModuleHandleW(nullptr);
    const auto found=FindResourceW(selfModule,MAKEINTRESOURCEW(storeCatalogResource),RT_RCDATA);
    const auto loaded=found?LoadResource(selfModule,found):nullptr;
    const auto* bytes=loaded?static_cast<const char*>(LockResource(loaded)):nullptr;
    return bytes?std::string(bytes,SizeofResource(selfModule,found)):std::string{};
}
struct Product {
    update::WinHttpTransport catalog{storeCatalogHttp()},api{storeApiHttp()},packages{httpFor(storePackageHosts)};
    StoreEnvironment environment;
    explicit Product(const fs::path& data) {
        environment.data=data;
        environment.catalog=&catalog;
        environment.api=&api;
        environment.packages=&packages;
        environment.bundled=bundledCatalog();
    }
};
}

update::HttpOptions storeCatalogHttp() { return httpFor(storeCatalogHosts); }
update::HttpOptions storeApiHttp() { return httpFor(storeApiHosts); }

RegistryLoad loadStoreCatalog(const StoreEnvironment& environment) {
    RegistryLoad load;
    std::optional<StoreCatalog> kept;
    if(!environment.data.empty()){
        std::string bytes;
        if(update::readFile(folderOf(environment)/L"catalog.json",storeCatalogBytes,bytes)==update::FileRead::ok)
            kept=parseStoreCatalog(bytes);
    }
    auto bundled=parseStoreCatalog(environment.bundled);
    // After an update of the application its own list can be the newer one.
    load.bundled=bundled&&(!kept||bundled->updatedAt>kept->updatedAt);
    auto& used=load.bundled?bundled:kept;
    if(!used){
        load.error=L"取得した一覧はまだありません";
        load.failure=RegistryFailure::notPrepared;
        return load;
    }
    load.index=indexOf(std::move(*used));
    load.cached=true;
    return load;
}

RegistryLoad refreshStoreCatalog(const StoreEnvironment& environment,std::stop_token stop) {
    const auto kept=[&](RegistryFailure failure,std::wstring error){
        auto load=loadStoreCatalog(environment);
        load.failure=failure;
        load.error=std::move(error);
        return load;
    };
    auto answer=ask(environment,environment.catalog,storeCatalogHosts,storeCatalogUrl,storeCatalogBytes,L"application/json",
        stop);
    if(answer.failure!=RegistryFailure::none)return kept(answer.failure,std::move(answer.error));
    auto catalog=parseStoreCatalog(answer.body);
    if(!catalog)return kept(RegistryFailure::refused,L"一覧の形式が正しくないため使いません");
    // One that cannot be kept is not shown: a package is asked for from the kept one.
    const auto folder=folderOf(environment);
    if(environment.data.empty()||!makeFolder(environment,folder))return kept(RegistryFailure::storage,noFolder);
    if(!atomicWrite(folder/L"catalog.json",answer.body)){
        note(environment,L"Plugin store list not saved",GetLastError());
        return kept(RegistryFailure::storage,L"一覧を保存できないため使いません");
    }
    auto load=loadStoreCatalog(environment);
    load.cached=load.bundled;
    return load;
}

RegistryPackage getStorePackage(const StoreEnvironment& environment,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,const fs::path& staging,const PluginHostInfo& host,std::stop_token stop) {
    const auto fail=[](RegistryFailure failure,std::wstring error){
        return RegistryPackage{std::nullopt,failure,std::move(error)};
    };
    const auto load=loadStoreCatalog(environment);
    if(!load.index)return fail(load.failure,load.error);
    const RegistryPlugin* plugin=nullptr;
    for(const auto& each:load.index->plugins)if(each.id==id)plugin=&each;
    if(!plugin||plugin->versions.front().version!=version)
        return fail(RegistryFailure::notListed,L"一覧にありません。一覧を取得し直してください");
    auto listed=plugin->versions.front();
    if(listed.packageUrl.empty())
        return fail(RegistryFailure::notListed,L"配布パッケージはまだ公開されていません");
    // Asked before anything is fetched that could not be used.
    const auto status=registryPluginStatus(*plugin,{},host);
    if(!status.version)return fail(RegistryFailure::incompatible,status.reason);
    auto got=fetchAndOpen(environment,{listed.packageUrl,listed.sha256,listed.size},plugins,staging,host,stop);
    if(!got.package)return got;
    // The rest is held to the list as for a signed one. Without a listed digest there is none to compare.
    if(listed.sha256.empty())listed.sha256=got.package->sha256;
    if(auto mismatch=registryPackageMismatch(*got.package,*plugin,listed);!mismatch.empty()){
        discardPluginPackage(*got.package);
        return fail(RegistryFailure::refused,std::move(mismatch));
    }
    return got;
}

GitHubInspection inspectGitHubRelease(const StoreEnvironment& environment,const GitHubTarget& target,
    std::stop_token stop) {
    const auto fail=[](RegistryFailure failure,std::wstring error){
        return GitHubInspection{std::nullopt,failure,std::move(error)};
    };
    // Read again as it was typed: a target is only what parseGitHubTarget lets through.
    if(!githubOwner(target.owner)||!githubRepository(target.repository)||(!target.tag.empty()&&!githubTag(target.tag)))
        return fail(RegistryFailure::refused,L"リポジトリの名前が正しくありません");
    const auto request=[&](const std::wstring& url){
        return ask(environment,environment.api,storeApiHosts,url,storeApiBytes,L"application/vnd.github+json",stop);
    };
    auto answer=request(githubReleaseApiUrl(target));
    GitHubReleaseRead read;
    if(answer.failure==RegistryFailure::none)read=parseGitHubRelease(answer.body,target);
    else if(answer.status==404&&!target.tag.empty())
        return fail(RegistryFailure::notListed,L"そのタグのリリースがないか、リポジトリが公開されていません");
    else if(answer.status==404){
        // No full release, or no such repository. The list tells which, and has the pre-releases.
        answer=request(githubReleaseListApiUrl(target));
        if(answer.status==404)return fail(RegistryFailure::notListed,L"リポジトリが見つからないか、公開されていません");
        if(answer.failure!=RegistryFailure::none)return fail(answer.failure,std::move(answer.error));
        read=parseGitHubReleaseList(answer.body,target);
    }else return fail(answer.failure,std::move(answer.error));
    switch(read.problem){
    case GitHubReleaseProblem::none:return {std::move(read.release),RegistryFailure::none,{}};
    case GitHubReleaseProblem::noPackage:
        return {read.release,RegistryFailure::notListed,read.release&&read.release->unusable?
            L"このリリースのプラグイン（.luardex-plugin）は、名前・大きさ・SHA-256 のファイルのどれかが正しくないため使えません":
            L"このリリースにプラグイン（.luardex-plugin）はありません"};
    case GitHubReleaseProblem::noRelease:return fail(RegistryFailure::notListed,L"このリポジトリにはリリースがありません");
    case GitHubReleaseProblem::draft:return fail(RegistryFailure::notListed,L"下書きのリリースは使えません");
    case GitHubReleaseProblem::moved:
        return fail(RegistryFailure::refused,L"リポジトリの名前が変わっています。GitHub で移転先と作者を確かめて、新しい名前を入力してください");
    case GitHubReleaseProblem::malformed:break;
    }
    return fail(RegistryFailure::refused,L"GitHub の応答の形式が正しくないため使いません");
}

RegistryPackage getGitHubPackage(const StoreEnvironment& environment,const GitHubAsset& asset,const fs::path& plugins,
    const fs::path& staging,const PluginHostInfo& host,std::stop_token stop) {
    Package package{asset.url,{},asset.size};
    if(!asset.digestUrl.empty()){
        const auto fail=[](RegistryFailure failure,std::wstring error){
            return RegistryPackage{std::nullopt,failure,std::move(error)};
        };
        // Whatever is wrong with it ends here: a package is never taken as one that has no digest.
        if(asset.digestUrl!=asset.url+L".sha256"||!pluginRegistryPackageUrl(asset.digestUrl))
            return fail(RegistryFailure::refused,L"SHA-256 のファイルを確認できないため、取得しません");
        auto answer=ask(environment,environment.packages,storePackageHosts,asset.digestUrl,storeSidecarBytes,L"",stop);
        if(answer.failure!=RegistryFailure::none)
            return fail(answer.failure,answer.failure==RegistryFailure::cancelled?std::move(answer.error):
                L"SHA-256 のファイルを取得できないため、中止しました。"+answer.error);
        const auto digest=parseSha256Sidecar(answer.body,asset.name);
        if(!digest)return fail(RegistryFailure::refused,L"SHA-256 のファイルの形式が正しくないため、取得しません");
        package.sha256=*digest;
    }
    return fetchAndOpen(environment,package,plugins,staging,host,stop);
}

RegistryLoad keptStoreCatalog(const fs::path& data) { return loadStoreCatalog(Product(data).environment); }
RegistryLoad fetchStoreCatalog(const fs::path& data,std::stop_token stop) {
    const Product product(data);
    return refreshStoreCatalog(product.environment,stop);
}
RegistryPackage fetchStorePackage(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop) {
    const Product product(data);
    return getStorePackage(product.environment,id,version,plugins,data/L"plugin-staging",luardexPluginHost(),stop);
}
GitHubInspection fetchGitHubRelease(const fs::path& data,const GitHubTarget& target,std::stop_token stop) {
    const Product product(data);
    return inspectGitHubRelease(product.environment,target,stop);
}
RegistryPackage fetchGitHubPackage(const fs::path& data,const GitHubAsset& asset,const fs::path& plugins,
    std::stop_token stop) {
    const Product product(data);
    return getGitHubPackage(product.environment,asset,plugins,data/L"plugin-staging",luardexPluginHost(),stop);
}
}
