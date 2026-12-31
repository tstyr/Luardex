#include "plugins/plugin_package.h"
#include "plugins/plugin_text.h"

#include "plugins/plugin_values.h"
#include "plugins/plugin_version.h"
#include "update/package.h"
#include "update/package_path.h"
#include "update/signature.h"

#include <fstream>

namespace dx {
namespace {
constexpr wchar_t inUse[]=L"プラグインのファイルが使用中です。プラグインを止めてから、もう一度実行してください。";

bool isLink(const fs::path& path) {
    const DWORD attributes=GetFileAttributesW(path.c_str());
    return attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT);
}
bool present(const fs::path& path) { return GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES; }
// A rename on one volume: it happens whole or not at all, and never over something else.
bool move(const fs::path& from,const fs::path& to) { return MoveFileExW(from.c_str(),to.c_str(),0)!=FALSE; }
// The same, waiting out another reader that has a file of the folder open for a moment: the settings page, which
// reads every plugin.json, or a virus scanner. For under a second, and not after a stop was asked for.
bool moveWhenFree(const fs::path& from,const fs::path& to,const std::stop_token& stop={}) {
    const auto until=GetTickCount64()+900;
    while(!move(from,to)){
        const DWORD error=GetLastError();
        if((error!=ERROR_ACCESS_DENIED&&error!=ERROR_SHARING_VIOLATION)||stop.stop_requested()||
            GetTickCount64()>=until)return false;
        Sleep(20);
    }
    return true;
}
void removeAll(const fs::path& path) {
    std::error_code ignored; // What cannot be removed now is tried again when the next package is opened.
    fs::remove_all(path,ignored);
}
// Beside a moved-aside plugin that is no longer the only copy to keep. A mark, not a new name for the folder:
// Windows does not rename a folder while another program, such as a virus scanner, has a file of it open.
constexpr wchar_t done[]=L"done";
// Removes a work folder whose plugin is in place or meant to be gone. What stays for now keeps its mark.
void finish(const fs::path& work) {
    std::ofstream(work/done).close();
    for(const auto part:{L"previous",L"removed"})removeAll(work/part);
    if(!present(work/L"previous")&&!present(work/L"removed"))removeAll(work);
}
// Removes what earlier calls left. Only folders named as newWorkFolder names them are touched, and one that
// still holds a moved-aside plugin without the mark is kept: it may be the only copy.
void removeLeftovers(const fs::path& staging) {
    std::vector<fs::path> leftovers;
    std::error_code error;
    for(fs::directory_iterator at(staging,error),end;!error&&at!=end;at.increment(error)){
        const auto name=at->path().filename().wstring();
        if(name.find_first_not_of(L"0123456789-")==std::wstring::npos&&(present(at->path()/done)||
            !present(at->path()/L"previous")&&!present(at->path()/L"removed")))
            leftovers.push_back(at->path());
    }
    for(const auto& folder:leftovers)finish(folder);
}
fs::path newWorkFolder(const fs::path& staging) {
    static unsigned count;
    std::error_code error;
    fs::create_directories(staging,error);
    const auto folder=staging/(std::to_wstring(GetCurrentProcessId())+L"-"+
        std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++count));
    return !error&&fs::create_directory(folder,error)?folder:fs::path{};
}
struct Installed {
    fs::path folder;      // As listed: the manifest's own folder follows links.
    std::wstring version; // As written in plugin.json.
};
// The id and version written in plugin.json, for a folder that no longer loads: its program may have been
// removed, or a newer Luardex may no longer read it. It still has to be replaceable and removable.
std::optional<std::pair<std::wstring,std::wstring>> written(const fs::path& folder) {
    std::ifstream input(folder/L"plugin.json",std::ios::binary);
    std::string bytes(pluginManifestBytes+1,'\0');
    input.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<size_t>(input.gcount()));
    if(bytes.size()>pluginManifestBytes||pluginJsonTooDeep(bytes))return std::nullopt;
    if(bytes.starts_with("\xEF\xBB\xBF"))bytes.erase(0,3);
    const auto text=pluginWide(bytes);
    winrt::Windows::Data::Json::JsonObject json{nullptr};
    try{
        if(!text||!winrt::Windows::Data::Json::JsonObject::TryParse(*text,json))return std::nullopt;
        return std::pair{std::wstring(json.GetNamedString(L"id",L"")),std::wstring(json.GetNamedString(L"version",L""))};
    }catch(const winrt::hresult_error&){return std::nullopt;}
}
// The folders directly under plugins that are this id's. discoverPlugins hides a repeated id, so each
// folder is read by itself.
std::vector<Installed> installedAs(const fs::path& plugins,std::wstring_view id) {
    std::vector<Installed> found;
    std::error_code error;
    for(fs::directory_iterator at(plugins,error),end;!error&&at!=end;at.increment(error)){
        if(!at->is_directory(error))continue;
        const auto names=written(at->path());
        if(names&&names->first==id)found.push_back({at->path(),names->second});
    }
    return found;
}
PluginChange changeFrom(const std::wstring& installed,const std::wstring& offered) {
    const auto from=pluginVersionParts(installed),to=pluginVersionParts(offered);
    // The installed manifest may be broken. Keep that folder eligible for replacement.
    const auto order=from&&to?(*to<=>*from):(offered<=>installed);
    return order>0?PluginChange::update:order<0?PluginChange::downgrade:PluginChange::reinstall;
}
// Where the package goes, given what is installed now.
bool place(const fs::path& plugins,PluginPackage& package,std::wstring& error) {
    const auto installed=installedAs(plugins,package.manifest.id);
    if(installed.size()>1){
        error=L"同じ ID のフォルダーが複数あります。1 つにしてから、もう一度実行してください。";
        return false;
    }
    if(installed.empty()){
        package.change=PluginChange::install;
        package.installedVersion.clear();
        package.target=plugins/package.manifest.id;
        if(present(package.target)){
            error=L"同じ名前のフォルダーがすでにあります: "+package.manifest.id;
            return false;
        }
        return true;
    }
    package.target=installed.front().folder;
    package.installedVersion=installed.front().version;
    package.change=changeFrom(package.installedVersion,package.manifest.version);
    if(isLink(package.target)){
        error=L"導入先がリンクのフォルダーです。手作業で外してから、もう一度実行してください。";
        return false;
    }
    return true;
}
}

// The id names files and folders; a few valid ids are device names to Windows.
static bool usableId(const std::wstring& id,std::wstring& error) {
    if(update::safePackagePath(id))return true;
    error=L"この ID はフォルダー名に使えません: "+id;
    return false;
}

bool packPlugin(const fs::path& folder,const fs::path& archive,std::wstring& error) {
    const auto loaded=loadPluginManifest(folder);
    if(!loaded.manifest){
        error=loaded.error;
        return false;
    }
    if(!loaded.manifest->textProblem.empty()){
        error=loaded.manifest->textProblem;
        return false;
    }
    if(!usableId(loaded.manifest->id,error))return false; // No one could open it.
    std::vector<update::PackSource> sources;
    std::error_code status;
    const auto root=loaded.manifest->folder;
    // The package must not be one of the files it is made from. It may not exist yet, so its folders are asked.
    for(auto above=fs::absolute(archive,status).parent_path();!above.empty();above=above.parent_path()){
        std::error_code missing;
        if(fs::equivalent(above,root,missing)){
            error=L"出力先はプラグインのフォルダーの外にしてください。";
            return false;
        }
        if(above==above.parent_path())break;
    }
    for(fs::recursive_directory_iterator at(root,status),end;!status&&at!=end;at.increment(status)){
        if(isLink(at->path())){
            error=L"リンクはパッケージに含められません: "+at->path().filename().wstring();
            return false;
        }
        if(!at->is_regular_file(status))continue;
        if(sources.size()>=update::packageFilesLimit){
            error=L"ファイルが多すぎます。";
            return false;
        }
        sources.push_back({at->path().lexically_relative(root).generic_wstring(),at->path()});
    }
    if(status){
        error=L"プラグインのフォルダーを読めません。";
        return false;
    }
    // The same files make the same package.
    std::sort(sources.begin(),sources.end(),[](const auto& a,const auto& b){return a.name<b.name;});
    return update::writePackage(archive,sources,error);
}

std::optional<PluginPackage> openPluginPackage(const fs::path& archive,const fs::path& plugins,
    const fs::path& staging,std::wstring& error,const PluginHostInfo& host,std::stop_token stop,
    PluginOpenFailure* why) {
    const auto because=[why](PluginOpenFailure reason){if(why)*why=reason;};
    because(PluginOpenFailure::package);
    removeLeftovers(staging);
    PluginPackage package;
    package.sha256=update::sha256File(archive);
    const auto files=update::listPackage(archive,error);
    if(!files)return std::nullopt;
    if(std::none_of(files->begin(),files->end(),[](const auto& file){return file.path==L"plugin.json";})){
        error=L"plugin.json がありません。";
        return std::nullopt;
    }
    package.work=newWorkFolder(staging);
    if(package.work.empty()){
        because(PluginOpenFailure::storage);
        error=L"展開先を用意できません。";
        return std::nullopt;
    }
    const auto refuse=[&]()->std::optional<PluginPackage>{
        removeAll(package.work);
        return std::nullopt;
    };
    const auto unpacked=package.work/L"new";
    struct Stopped {};
    try{
        if(!update::extractPackage(archive,*files,unpacked,error,[&](const char*){if(stop.stop_requested())throw Stopped{};}))
            return refuse();
    }catch(const Stopped&){
        error=L"中止しました。";
        return refuse();
    }
    // The hash shown to the user is of the bytes that were unpacked.
    if(package.sha256.empty()||update::sha256File(archive)!=package.sha256){
        error=L"パッケージが読み取りの途中で変わりました。";
        return refuse();
    }
    auto loaded=loadPluginManifest(unpacked);
    if(!loaded.manifest){
        error=loaded.error;
        return refuse();
    }
    package.manifest=std::move(*loaded.manifest);
    if(!package.manifest.textProblem.empty()){
        error=package.manifest.textProblem;
        return refuse();
    }
    if(error=pluginUnmetRequirement(package.manifest,host);!error.empty()){
        because(PluginOpenFailure::unsupported);
        return refuse();
    }
    if(!pluginRunnable(package.manifest,host)){
        because(PluginOpenFailure::unsupported);
        error=L"このプラグインには、この版で表示できる場所がありません。";
        return refuse();
    }
    if(!usableId(package.manifest.id,error))return refuse();
    if(!plugins.empty()&&!place(plugins,package,error)){
        because(PluginOpenFailure::storage);
        return refuse();
    }
    return package;
}

void discardPluginPackage(const PluginPackage& package) {
    // A failed install that could not put the old folder back keeps it.
    if(present(package.work/L"previous")&&!present(package.target))return;
    removeAll(package.work);
}

std::wstring describePluginPackage(const PluginPackage& package) {
    const auto& manifest=package.manifest;
    // The version installed may come from a folder that no longer loads, so it is as that file has it.
    const auto old=pluginShownText(package.installedVersion).text;
    std::wstring change;
    switch(package.change){
    case PluginChange::install: change=L"新しく追加します。"; break;
    case PluginChange::update: change=L"版 "+old+L" から "+manifest.version+L" へ更新します。"; break;
    case PluginChange::reinstall: change=L"同じ版 "+old+L" を入れ直します。"; break;
    case PluginChange::downgrade: change=L"版 "+old+L" から古い版 "+manifest.version+L" へ戻します。"; break;
    }
    if(package.change!=PluginChange::install)change+=L"\nこれまでの実行許可は取り消し、設定は残します。";
    return manifest.name+L" "+manifest.version+L"\n"+manifest.id+L"\n\n"+change+L"\n\n"+
        describePluginDeclaration(manifest)+L"\n\nパッケージの SHA-256:\n"+package.sha256+
        L"\nSHA-256 は同じファイルかを確かめる値で、作者を証明しません。\n"
        L"追加しただけでは実行しません。使うときは一覧で有効にします。\n\n"+
        (package.change==PluginChange::update?L"更新しますか？":L"追加しますか？");
}

bool installPluginPackage(const PluginPackage& package,const fs::path& profile,std::wstring& error,
    const PluginFault& fault,std::stop_token stop) {
    const auto unpacked=package.work/L"new",previous=package.work/L"previous";
    if(package.target.empty()||!present(unpacked)){
        error=L"導入するパッケージが開かれていません。";
        return false;
    }
    // The folder may have changed while the user was asked.
    PluginPackage now=package;
    if(!place(package.target.parent_path(),now,error))return false;
    if(now.target!=package.target||now.installedVersion!=package.installedVersion){
        error=L"導入先が変わりました。もう一度パッケージを開いてください。";
        return false;
    }
    std::error_code status;
    fs::create_directories(package.target.parent_path(),status);
    const bool replacing=present(package.target);
    if(replacing&&!moveWhenFree(package.target,previous,stop)){
        error=inUse;
        return false;
    }
    const auto putBack=[&]{
        if(replacing&&!moveWhenFree(previous,package.target))
            error+=L" 元のファイルは次の場所にあります: "+previous.wstring();
        return false;
    };
    // Before the new files arrive: whatever happens next, they never run on an old approval.
    if(!revokePluginApproval(profile,package.manifest.id)){
        error=L"実行許可を取り消せないため、導入を中止しました。";
        return putBack();
    }
    bool moved=false;
    try{
        if(fault)fault("swap");
        moved=moveWhenFree(unpacked,package.target,stop);
    }catch(const std::exception&){}
    if(!moved){
        error=L"新しいファイルを置けませんでした。";
        return putBack();
    }
    // The new files are in place, so the old ones are not to come back when this plugin is removed later.
    finish(package.work);
    return true;
}

std::vector<std::wstring> restorePluginPackages(const fs::path& plugins,const fs::path& staging) {
    std::vector<fs::path> interrupted;
    std::error_code error;
    for(fs::directory_iterator at(staging,error),end;!error&&at!=end;at.increment(error)){
        if(at->path().filename().wstring().find_first_not_of(L"0123456789-")==std::wstring::npos&&
            present(at->path()/L"previous")&&!present(at->path()/done))interrupted.push_back(at->path());
    }
    std::vector<std::wstring> restored;
    for(const auto& work:interrupted){
        const auto names=written(work/L"previous");
        // Where the id is installed again, the copy is left: which one the user wants is not known.
        if(!names||!validPluginId(names->first)||!installedAs(plugins,names->first).empty())continue;
        const auto target=plugins/names->first;
        fs::create_directories(plugins,error);
        if(present(target)||!move(work/L"previous",target))continue;
        removeAll(work);
        restored.push_back(names->first);
    }
    return restored;
}

bool uninstallPlugin(const fs::path& plugins,const fs::path& staging,const fs::path& profile,
    std::wstring_view id,std::wstring& error,std::stop_token stop) {
    const auto installed=installedAs(plugins,id);
    if(installed.size()!=1){
        error=installed.empty()?L"このプラグインは導入されていません。":
            L"同じ ID のフォルダーが複数あります。手作業で削除してください。";
        return false;
    }
    const auto folder=installed.front().folder;
    if(isLink(folder)){
        error=L"リンクのフォルダーは削除しません。手作業で外してください。";
        return false;
    }
    // Moved out first, so that a plugin is never left half removed where it would be found.
    const auto work=newWorkFolder(staging);
    if(work.empty()||!moveWhenFree(folder,work/L"removed",stop)){
        removeAll(work);
        error=inUse;
        return false;
    }
    if(!revokePluginApproval(profile,id)){
        error=L"実行許可を取り消せないため、削除を中止しました。";
        if(!moveWhenFree(work/L"removed",folder))
            error+=L" ファイルは次の場所にあります: "+(work/L"removed").wstring();
        else removeAll(work);
        return false;
    }
    finish(work);
    return true;
}
}
