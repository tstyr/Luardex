#include "plugins/plugin_gallery.h"
#include "plugins/plugin_reason.h"
#include <algorithm>
#include <cwchar>

namespace dx {
namespace {
std::wstring joined(const std::vector<std::wstring>& values,const wchar_t* between=L"、") {
    std::wstring text;
    for(const auto& value:values){
        if(!text.empty())text+=between;
        text+=value;
    }
    return text;
}
std::wstring_view placeLabel(std::wstring_view place) {
    if(place==L"topbar")return L"トップバー";
    if(place==L"panel")return L"展開パネル";
    if(place==L"widget")return L"ウィジェット";
    if(place==L"search")return L"ランチャー検索";
    return place; // One that this build does not know.
}
std::wstring advice(RegistryFailure failure) {
    switch(failure){
    case RegistryFailure::network:return L"接続を確かめて、「再読み込み」してください。";
    case RegistryFailure::refused:return L"時間をおいて「再読み込み」してください。";
    case RegistryFailure::storage:return L"データフォルダーの空き容量と権限を確かめて、「再読み込み」してください。";
    default:return L"「再読み込み」してください。";
    }
}
}

PluginGalleryNotice pluginGalleryNotice(const std::optional<RegistryLoad>& load,bool loading) {
    const bool listed=load&&load->index;
    if(loading)return {listed?L"一覧を確認しています…":L"一覧を読み込んでいます…",L"ストアを閉じると中止します。"};
    if(!load)return {L"一覧を取得していません",L"「再読み込み」で取得します。",true};
    // Without a key this build can never show one; with a key, one may be published later.
    if(load->unavailable||load->failure==RegistryFailure::notPrepared)
        return {L"一覧はまだ用意されていません",
            L"パッケージ（.luardex-plugin）は「プラグイン設定」の「追加」から追加できます。",!load->unavailable};
    if(load->failure==RegistryFailure::none){
        if(!listed)return {L"一覧を表示できません",advice(load->failure),true};
        if(load->index->plugins.empty())
            return {L"公開されているプラグインはまだありません",L"時間をおいて「再読み込み」してください。",true};
        return {};
    }
    PluginGalleryNotice notice;
    notice.reload=true;
    notice.folder=load->failure==RegistryFailure::storage;
    notice.next=load->error.empty()?advice(load->failure):load->error+L"\n"+advice(load->failure);
    if(listed)notice.title=load->bundled?L"本体に付属の一覧を表示しています":L"前に取得した一覧を表示しています";
    else switch(load->failure){
    case RegistryFailure::network:notice.title=L"一覧を取得できません";break;
    case RegistryFailure::refused:notice.title=L"受け取った一覧は使えません";break;
    case RegistryFailure::storage:notice.title=L"データフォルダーを使えません";break;
    case RegistryFailure::cancelled:notice.title=L"一覧の取得を中止しました";break;
    default:notice.title=L"一覧を表示できません";break;
    }
    return notice;
}

PluginPageRefresh pluginPageRefresh(bool gallery,bool box,bool focused,bool typed,bool composing) {
    if(gallery&&box)return composing?PluginPageRefresh::status:PluginPageRefresh::around;
    return box&&focused&&(typed||composing)?PluginPageRefresh::wait:PluginPageRefresh::rebuild;
}

PluginGalleryNotice pluginGalleryNoticeWhileComposing(const std::optional<RegistryLoad>& load,bool loading) {
    auto notice=pluginGalleryNotice(load,loading);
    if(notice.title.empty())notice.title=L"一覧を確認しました。";
    // Reasons and advice can take several lines; they are shown when the page is made again.
    if(!loading&&!notice.next.empty())notice.next=L"理由は変換の確定後に表示します。";
    return notice;
}

std::wstring pluginGalleryFailure(RegistryFailure failure,std::wstring_view error) {
    const wchar_t* next=L"もう一度実行してください。";
    switch(failure){
    case RegistryFailure::network:next=L"接続を確かめて、もう一度実行してください。";break;
    case RegistryFailure::refused:next=L"時間をおいて「再読み込み」してから、もう一度実行してください。";break;
    case RegistryFailure::storage:next=L"データフォルダーの空き容量と権限を確かめて、もう一度実行してください。";break;
    case RegistryFailure::notListed:next=L"「再読み込み」してから、もう一度選んでください。";break;
    case RegistryFailure::incompatible:next=L"「情報」の更新で、新しい版の Luardex があるか確認してください。";break;
    case RegistryFailure::unreadable:next=L"時間をおいて、もう一度実行してください。続く場合は作者に知らせてください。";break;
    case RegistryFailure::notPrepared:next=L"パッケージ（.luardex-plugin）は「プラグイン設定」の「追加」から追加できます。";break;
    default:break;
    }
    return error.empty()?std::wstring(next):std::wstring(error)+L"\n\n"+next;
}

std::wstring pluginCategoryLabel(std::wstring_view category) {
    if(category==L"productivity")return L"仕事";
    if(category==L"system")return L"システム";
    if(category==L"media")return L"メディア";
    if(category==L"search")return L"検索";
    if(category==L"information")return L"情報";
    if(category==L"developer")return L"開発";
    if(category==L"ai")return L"AI";
    if(category==L"fun")return L"遊び";
    return std::wstring(category);
}

std::wstring pluginSizeLabel(unsigned long long bytes) {
    if(bytes<1024)return std::to_wstring(bytes)+L" B";
    if(bytes<1024*1024)return std::to_wstring((bytes+1023)/1024)+L" KB";
    wchar_t text[48]{};
    swprintf_s(text,L"%.1f MB",static_cast<double>(bytes)/(1024*1024));
    return text;
}

std::wstring pluginPermissionSummary(const std::vector<std::wstring>& permissions,
    const std::vector<std::wstring>& stopped,bool english) {
    std::vector<std::wstring> given,held;
    for(const auto& permission:permissions)
        (std::find(stopped.begin(),stopped.end(),permission)==stopped.end()?given:held).push_back(
            describePluginPermission(permission,english).name);
    if(english){
        auto told=given.empty()?std::wstring(L"None"):joined(given,L", ");
        if(!held.empty())told+=L" (turned off: "+joined(held,L", ")+L")";
        return told;
    }
    auto line=given.empty()?std::wstring(L"なし"):joined(given);
    if(!held.empty())line+=L"（オフで渡していない: "+joined(held)+L"）";
    return line;
}

PluginGalleryRow pluginGalleryRow(const RegistryPlugin& plugin,const PluginInstalled* installed,
    const PluginHostInfo& host) {
    const auto status=registryPluginStatus(plugin,installed?std::wstring_view(installed->version):std::wstring_view{},host);
    PluginGalleryRow row;
    row.plugin=&plugin;
    row.version=status.version;
    row.installed=installed!=nullptr;
    row.reason=status.reason;
    // Only the id says that the installed one and the listed one belong together. A package of the same id can
    // come from elsewhere, so each line says which is which.
    const auto unusable=status.reason.empty()?std::wstring{}:L"公開の一覧の新しい版は使えません: "+status.reason;
    if(installed&&installed->version.empty()){
        // Turned on with its files gone: a package of the same id is not taken while it is on.
        row.version=nullptr;
        row.state=installed->on?L"有効のままファイルがありません。無効にすると導入できます。":
            L"同じ ID の導入済みの版を読めません。";
        return row;
    }
    switch(status.availability){
    case RegistryAvailability::notInstalled:
        row.action=PluginGalleryAction::install;
        row.state=unusable;
        break;
    case RegistryAvailability::updateAvailable:
        row.state=L"公開の一覧の同じ ID に v"+status.version->version+L" があります（導入済みは v"+
            (installed?installed->version:std::wstring{})+L"）";
        if(installed&&installed->on)row.state+=L"。無効にすると一覧の版に入れ替えられます。";
        else row.action=PluginGalleryAction::update;
        break;
    case RegistryAvailability::current:
        row.version=nullptr;
        if(status.installedNewer)row.state=L"同じ ID を導入済み（一覧より新しい版）";
        else if(!unusable.empty()){
            row.state=L"同じ ID を導入済み。"+unusable;
            row.action=PluginGalleryAction::appUpdate;
        }else row.state=L"同じ ID を導入済み";
        break;
    case RegistryAvailability::unsupported:
        row.action=PluginGalleryAction::appUpdate;
        row.state=installed?L"同じ ID を導入済み。"+unusable:unusable;
        break;
    case RegistryAvailability::unknown:
        row.state=L"同じ ID の導入済みの版を読めないため、更新は分かりません。";
        break;
    }
    return row;
}

PluginGalleryPage pluginGalleryPage(const RegistryIndex& index,std::wstring_view query,std::wstring_view category,
    size_t page,const PluginInstalledMap& installed,const PluginHostInfo& host) {
    const auto found=searchPluginRegistry(index,query,category);
    PluginGalleryPage result;
    result.total=found.size();
    result.pages=std::max<size_t>(1,(found.size()+pluginGalleryPageSize-1)/pluginGalleryPageSize);
    result.page=std::min(page,result.pages-1);
    const auto end=std::min(found.size(),(result.page+1)*pluginGalleryPageSize);
    for(size_t at=result.page*pluginGalleryPageSize;at<end;++at){
        const auto have=installed.find(found[at]->id);
        result.rows.push_back(pluginGalleryRow(*found[at],have==installed.end()?nullptr:&have->second,host));
    }
    return result;
}

std::vector<std::pair<std::wstring,std::wstring>> pluginGalleryDetail(const PluginGalleryRow& row) {
    const auto& plugin=*row.plugin;
    const auto& version=row.version?*row.version:plugin.versions.front();
    std::vector<std::wstring> places;
    for(const auto& place:version.contributes)places.emplace_back(placeLabel(place));
    std::wstring received;
    for(const auto& permission:version.permissions){
        const auto told=describePluginPermission(permission);
        if(!received.empty())received+=L'\n';
        received+=told.detail.empty()?told.name:told.name+L": "+told.detail;
    }
    std::wstring needs=version.minHostVersion.empty()?std::wstring(L"指定なし"):L"Luardex "+version.minHostVersion+L" 以降";
    if(!version.needs.empty())needs+=L"（機能: "+joined(version.needs)+L"）";
    std::vector<std::pair<std::wstring,std::wstring>> lines{
        {L"説明",plugin.description},
        {L"作者",plugin.author},
        {L"ライセンス",plugin.license},
        {L"版",version.version+(version.publishedAt.size()>=10?L"（"+version.publishedAt.substr(0,10)+L" 公開）":L"")},
        {L"必要な版",needs},
        {L"ダウンロードの容量",pluginSizeLabel(version.size)},
        {L"表示先",places.empty()?std::wstring(L"なし"):joined(places)},
        {L"受け取る情報",received.empty()?std::wstring(L"なし"):received}};
    if(!plugin.homepage.empty())lines.push_back({L"ホームページ",plugin.homepage});
    // The list carries no preview: it is part of the package.
    lines.push_back({L"見本",L"一覧にはありません。見本を用意しているプラグインは、導入後に「プラグイン設定」で見られます。"});
    return lines;
}

std::wstring pluginUpdateEnglish(const PluginGalleryRow& row,const PluginInstalled& installed) {
    if(row.action==PluginGalleryAction::appUpdate)
        return L"The newer version in the catalog cannot be used."+(row.reason.empty()?L"":L" "+describePluginReasonEnglish(row.reason));
    if(!row.version)return {};
    return L"The catalog lists v"+row.version->version+L" under the same ID (installed: v"+installed.version+L")"+
        (installed.on?L". Turn the plugin off to replace it.":L"");
}

PluginGalleryRow pluginStoreRow(PluginGalleryRow row) {
    const auto& listed=row.version?*row.version:row.plugin->versions.front();
    if(!listed.packageUrl.empty())return row;
    const bool newer=row.version||row.action==PluginGalleryAction::appUpdate;
    row.action=PluginGalleryAction::none;
    row.version=nullptr;
    if(!row.installed)row.state=L"配布パッケージはまだ公開されていません。GitHub でソースを見られます。";
    else if(newer)row.state=L"同じ ID を導入済み。一覧の v"+listed.version+L" の配布パッケージはまだ公開されていません。";
    return row;
}

PluginStoreCard pluginStoreCard(const PluginGalleryRow& row,PluginTrustTier tier,bool fetching,bool free) {
    const auto& plugin=*row.plugin;
    const auto& version=row.version?*row.version:plugin.versions.front();
    const bool package=!version.packageUrl.empty();
    PluginStoreCard card;
    card.caption=plugin.author+L" ・ v"+version.version+(package?L" ・ "+pluginSizeLabel(version.size):std::wstring{})+
        L" ・ "+pluginCategoryLabel(plugin.category);
    card.badge=pluginTrustTierLabel(tier)+L" ・ "+(!package?L"配布なし":version.sha256.empty()?L"SHA-256 なし":L"SHA-256 あり");
    using Button=PluginStoreButton;
    card.button=fetching?Button::fetching:!row.gets()?row.installed?Button::installed:Button::none:
        row.action==PluginGalleryAction::update?Button::update:Button::get;
    switch(card.button){
    case Button::none:break;
    case Button::get:card.label=L"入手";break;
    case Button::update:card.label=L"アップデート";break;
    case Button::installed:card.label=L"導入済み";break;
    case Button::fetching:card.label=L"取得中…";break;
    }
    card.ready=free&&(card.button==Button::get||card.button==Button::update);
    return card;
}

size_t pluginStoreFeatured(const std::vector<PluginGalleryRow>& rows) {
    for(size_t at=0;at<rows.size();++at)if(rows[at].action==PluginGalleryAction::install&&rows[at].gets())return at;
    return 0; // Also the size of no rows.
}

std::vector<std::wstring> pluginPlaces(const std::vector<std::wstring>& contributes) {
    std::vector<std::wstring> places;
    for(const auto& place:contributes)places.emplace_back(placeLabel(place));
    return places;
}

std::vector<std::pair<std::wstring,std::wstring>> pluginStoreDetail(const PluginGalleryRow& row,PluginTrustTier tier) {
    const auto& plugin=*row.plugin;
    const auto& version=row.version?*row.version:plugin.versions.front();
    const bool package=!version.packageUrl.empty();
    auto lines=pluginGalleryDetail(row);
    std::erase_if(lines,[&](const auto& line){
        return line.first==L"表示先"||(!package&&line.first==L"ダウンロードの容量"); // The one is shown as marks.
    });
    auto from=plugin.repository;
    if(from.empty())if(const auto address=storePackageAddress(version.packageUrl))
        from=address->owner+L"/"+address->repository;
    if(!from.empty())lines.push_back({L"配布元のリポジトリ",from});
    if(package){
        std::wstring digest;
        // In groups: it can be compared by eye, and has places to break the line at.
        for(size_t at=0;at<version.sha256.size();at+=8)digest+=(at?L" ":L"")+version.sha256.substr(at,8);
        lines.push_back({L"SHA-256",digest.empty()?std::wstring(L"記載なし"):digest});
        lines.push_back({pluginTrustTierLabel(tier),pluginTrustTierDetail(tier,!version.sha256.empty())});
    }else lines.push_back({pluginTrustTierLabel(tier),
        L"署名のない GitHub の一覧です。配布パッケージがないため、ここからは導入できません。"});
    return lines;
}

std::wstring pluginPackageOrigin(PluginTrustTier tier,bool digest,std::wstring_view from,bool replaces) {
    auto text=L"取得元: "+pluginTrustTierLabel(tier)+L"\n";
    if(!from.empty())text+=L"リポジトリ: "+std::wstring(from)+L"\n";
    text+=L"SHA-256: "+std::wstring(digest?L"取得元に書かれたものと一致しました":L"取得元に記載がなく、照合していません")+L"\n";
    if(tier!=PluginTrustTier::officialSigned)text+=L"作者と安全は確認されていません。\n";
    // The id alone ties the two.
    if(replaces)text+=L"取得したものに入れ替えます。導入済みのものと作者が同じとは限りません。\n";
    return text+L"\n";
}

std::wstring pluginReleaseLine(const GitHubRelease& release) {
    auto text=release.name()+L" ・ "+release.tag;
    if(release.prerelease)text+=L" ・ プレリリース";
    if(release.publishedAt.size()>=10)text+=L" ・ "+release.publishedAt.substr(0,10)+L" 公開";
    return text;
}
std::wstring pluginAssetLine(const GitHubAsset& asset) {
    return pluginSizeLabel(asset.size)+L" ・ "+(asset.digestUrl.empty()?
        L"SHA-256 のファイルなし（内容の照合はできません）":L"SHA-256 のファイルあり（取得したときに照合します）");
}

std::wstring pluginDirectFailure(RegistryFailure failure,std::wstring_view error) {
    const wchar_t* next=L"もう一度実行してください。";
    switch(failure){
    case RegistryFailure::network:next=L"接続を確かめて、時間をおいてからもう一度実行してください。";break;
    case RegistryFailure::refused:
    case RegistryFailure::notListed:next=L"リポジトリの名前と、GitHub のリリースの内容を確かめてください。";break;
    case RegistryFailure::storage:next=L"データフォルダーの空き容量と権限を確かめて、もう一度実行してください。";break;
    case RegistryFailure::incompatible:next=L"「情報」の更新で、新しい版の Luardex があるか確認してください。";break;
    case RegistryFailure::unreadable:next=L"パッケージの内容を作者に確かめてください。";break;
    default:break;
    }
    return error.empty()?std::wstring(next):std::wstring(error)+L"\n\n"+next;
}

PluginFolderSize pluginFolderSize(const fs::path& folder,size_t limit,std::stop_token stop) {
    PluginFolderSize size;
    std::error_code error;
    size_t seen=0;
    // Without follow_directory_symlink a link to a folder is not entered.
    for(fs::recursive_directory_iterator at(folder,error),end;!error&&at!=end;at.increment(error)){
        if(stop.stop_requested()){size.more=true;break;}
        ++seen;
        if(seen>limit){size.more=true;break;}
        std::error_code unread;
        if(at->is_symlink(unread)||!at->is_regular_file(unread))continue;
        const auto bytes=at->file_size(unread);
        if(!unread)size.bytes+=bytes;
    }
    if(error)size.more=true;
    return size;
}

std::map<std::wstring,PluginFolderSize> pluginInstalledSizes(const fs::path& plugins,std::stop_token stop) {
    std::map<std::wstring,PluginFolderSize> sizes;
    if(plugins.empty()||stop.stop_requested())return sizes;
    for(const auto& found:discoverPlugins(plugins,stop)){
        if(stop.stop_requested())return {};
        if(found.manifest)sizes[found.manifest->id]=pluginFolderSize(found.folder,pluginSizeEntries,stop);
    }
    if(stop.stop_requested())return {};
    return sizes;
}

void PluginGalleryFetch::want(List list) { wanted_=std::max(wanted_,list); }
PluginGalleryFetch::List PluginGalleryFetch::start() {
    if(running_!=List::none||getting_)return List::none;
    running_=wanted_;
    wanted_=List::none;
    listDropped_=false;
    return running_;
}
bool PluginGalleryFetch::listDone() {
    const bool used=running_!=List::none&&!listDropped_;
    running_=List::none;
    listDropped_=false;
    return used;
}
bool PluginGalleryFetch::startGet() {
    if(running_!=List::none||wanted_!=List::none||getting_)return false;
    getting_=true;
    getDropped_=false;
    return true;
}
bool PluginGalleryFetch::getDone() {
    const bool used=getting_&&!getDropped_;
    getting_=false;
    getDropped_=false;
    return used;
}
PluginGalleryFetch::Stop PluginGalleryFetch::leave() {
    const Stop stop{running_!=List::none&&!listDropped_,getting_&&!getDropped_};
    wanted_=List::none;
    if(running_!=List::none)listDropped_=true;
    if(getting_)getDropped_=true;
    return stop;
}
bool PluginGalleryFetch::dropServer() {
    if(wanted_==List::server)wanted_=List::none;
    if(running_!=List::server||listDropped_)return false;
    listDropped_=true;
    return true;
}
bool PluginGalleryFetch::dropGet() {
    if(!getting_||getDropped_)return false;
    getDropped_=true;
    return true;
}
bool PluginGalleryFetch::busy() const { return wanted_!=List::none||(running_!=List::none&&!listDropped_); }
bool PluginGalleryFetch::loading() const {
    return wanted_==List::server||(running_==List::server&&!listDropped_);
}

std::wstring pluginBusyText(const PluginGalleryFetch& fetch) {
    if(fetch.cancelling())return L"取り消した取得が終わるのを待っています。少し待ってから、もう一度実行してください。";
    if(fetch.getting())return L"プラグインの取得が終わってから、もう一度実行してください。";
    return L"ほかのプラグインの追加か削除が終わってから、もう一度実行してください。";
}

std::pair<std::wstring,std::wstring> pluginGalleryProgress(const PluginGalleryFetch& fetch,std::wstring_view note,
    bool store) {
    if(!fetch.getting())return {};
    return {std::wstring(note),fetch.cancelling()?L"終わるまで、ほかの追加と削除はできません。":
        store?L"ストアを閉じると中止します。":L"設定を閉じるか、別のページへ移ると中止します。"};
}

PluginGalleryFetch::List PluginGalleryState::wanted() const {
    using List=PluginGalleryFetch::List;
    if(direct)return List::none;
    // Not busy(): while the installed page's own reading runs, the server is still to be asked after it.
    if(shown)return !asked&&!fetch.loading()?List::server:List::none;
    return !sized&&!fetch.busy()?List::disk:List::none;
}

PluginGalleryFetch::Stop PluginGalleryState::leave() {
    const auto stop=fetch.leave();
    auto kept=fetch; // It still knows what runs.
    auto which=std::move(fetching);
    *this={};
    fetch=kept;
    fetching=std::move(which);
    return stop;
}

PluginGalleryFetch::Stop PluginGalleryState::leaveStore(bool get) {
    const PluginGalleryFetch::Stop stop{fetch.dropServer(),get&&fetch.dropGet()};
    shown=direct=checkWaiting=false;
    query.clear();
    category.clear();
    detail.clear();
    page=0;
    rows.clear();
    repository.clear();
    release.reset();
    return stop;
}
}
