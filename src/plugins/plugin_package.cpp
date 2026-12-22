#include "plugins/plugin_package.h"

#include "plugins/plugin_values.h"
#include "update/package.h"
#include "update/package_path.h"
#include "update/semver.h"
#include "update/signature.h"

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
void removeAll(const fs::path& path) {
    std::error_code ignored; // What cannot be removed now is tried again when the next package is opened.
    fs::remove_all(path,ignored);
}
// Removes what earlier calls left. Only folders named as newWorkFolder names them are touched, and one that
// still holds a moved-aside plugin is kept: it may be the only copy.
void removeLeftovers(const fs::path& staging) {
    std::vector<fs::path> leftovers;
    std::error_code error;
    for(fs::directory_iterator at(staging,error),end;!error&&at!=end;at.increment(error)){
        const auto name=at->path().filename().wstring();
        if(name.find_first_not_of(L"0123456789-")==std::wstring::npos&&!present(at->path()/L"previous"))
            leftovers.push_back(at->path());
    }
    for(const auto& folder:leftovers)removeAll(folder);
}
fs::path newWorkFolder(const fs::path& staging) {
    static unsigned count;
    std::error_code error;
    fs::create_directories(staging,error);
    const auto folder=staging/(std::to_wstring(GetCurrentProcessId())+L"-"+
        std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++count));
    return !error&&fs::create_directory(folder,error)?folder:fs::path{};
}
// The folders directly under plugins whose manifest has this id. discoverPlugins hides a repeated id, so
// each folder is read by itself.
std::vector<PluginManifestResult> installedAs(const fs::path& plugins,std::wstring_view id) {
    std::vector<PluginManifestResult> found;
    std::error_code error;
    for(fs::directory_iterator at(plugins,error),end;!error&&at!=end;at.increment(error)){
        if(!at->is_directory(error))continue;
        auto loaded=loadPluginManifest(at->path());
        if(loaded.manifest&&loaded.manifest->id==id){
            loaded.folder=at->path(); // As listed: the manifest's own folder follows links.
            found.push_back(std::move(loaded));
        }
    }
    return found;
}
PluginChange changeFrom(const std::wstring& installed,const std::wstring& offered) {
    const auto from=update::parseVersion(installed),to=update::parseVersion(offered);
    const int order=from&&to?update::compareVersions(*to,*from):offered.compare(installed);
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
    package.installedVersion=installed.front().manifest->version;
    package.change=changeFrom(package.installedVersion,package.manifest.version);
    if(isLink(package.target)){
        error=L"導入先がリンクのフォルダーです。手作業で外してから、もう一度実行してください。";
        return false;
    }
    return true;
}
}

bool packPlugin(const fs::path& folder,const fs::path& archive,std::wstring& error) {
    const auto loaded=loadPluginManifest(folder);
    if(!loaded.manifest){
        error=loaded.error;
        return false;
    }
    std::vector<update::PackSource> sources;
    std::error_code status;
    const auto root=loaded.manifest->folder;
    // The package must not be one of the files it is made from. It may not exist yet, so its folders are asked.
    for(auto folder=fs::absolute(archive,status).parent_path();!folder.empty();folder=folder.parent_path()){
        std::error_code missing;
        if(fs::equivalent(folder,root,missing)){
            error=L"出力先はプラグインのフォルダーの外にしてください。";
            return false;
        }
        if(folder==folder.parent_path())break;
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
    const fs::path& staging,std::wstring& error,const PluginHostInfo& host) {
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
        error=L"展開先を用意できません。";
        return std::nullopt;
    }
    const auto refuse=[&]()->std::optional<PluginPackage>{
        removeAll(package.work);
        return std::nullopt;
    };
    const auto unpacked=package.work/L"new";
    if(!update::extractPackage(archive,*files,unpacked,error))return refuse();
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
    if(error=pluginUnmetRequirement(package.manifest,host);!error.empty())return refuse();
    if(!pluginRunnable(package.manifest,host)){
        error=L"このプラグインには、この版で表示できる場所がありません。";
        return refuse();
    }
    // The id names files and folders; a few valid ids are device names to Windows.
    if(!update::safePackagePath(package.manifest.id)){
        error=L"この ID はフォルダー名に使えません: "+package.manifest.id;
        return refuse();
    }
    if(!plugins.empty()&&!place(plugins,package,error))return refuse();
    return package;
}

void discardPluginPackage(const PluginPackage& package) {
    // A failed install that could not put the old folder back keeps it.
    if(present(package.work/L"previous")&&!present(package.target))return;
    removeAll(package.work);
}

bool installPluginPackage(const PluginPackage& package,const fs::path& profile,std::wstring& error,
    const PluginFault& fault) {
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
    // Before anything moves: whatever happens next, new files never run on an old approval.
    if(!revokePluginApproval(profile,package.manifest.id)){
        error=L"実行許可を取り消せないため、導入を中止しました。";
        return false;
    }
    std::error_code status;
    fs::create_directories(package.target.parent_path(),status);
    const bool replacing=present(package.target);
    if(replacing&&!move(package.target,previous)){
        error=inUse;
        return false;
    }
    bool moved=false;
    try{
        if(fault)fault("swap");
        moved=move(unpacked,package.target);
    }catch(const std::exception&){}
    if(!moved){
        error=L"新しいファイルを置けませんでした。";
        if(replacing&&!move(previous,package.target))error+=L" 元のファイルは次の場所にあります: "+previous.wstring();
        return false;
    }
    removeAll(package.work);
    return true;
}

bool uninstallPlugin(const fs::path& plugins,const fs::path& staging,const fs::path& profile,
    std::wstring_view id,std::wstring& error) {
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
    if(!revokePluginApproval(profile,id)){
        error=L"実行許可を取り消せないため、削除を中止しました。";
        return false;
    }
    // Moved out first, so that a plugin is never left half removed where it would be found.
    const auto work=newWorkFolder(staging);
    if(work.empty()||!move(folder,work/L"removed")){
        removeAll(work);
        error=inUse;
        return false;
    }
    removeAll(work);
    return true;
}
}
