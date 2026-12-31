// Plugin packages: making one, installing, updating and removing it, and refusing what must not be installed.
// Nothing here starts a plugin, so the "programs" are a few bytes of text.
#include "plugins/plugin_package.h"
#include "plugins/plugin_package_work.h"
#include "plugins/plugin_values.h"
#include "update/package.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>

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
std::string get(const fs::path& file) {
    std::ifstream in(file,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
std::string manifest(const std::string& id,const std::string& version,const std::string& extra={}) {
    return "{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\""+id+"\",\"name\":\"Sample\",\"version\":\""+version+
        "\",\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\"]"+extra+"}";
}
const std::string settings=
    ",\"settings\":{\"schemaVersion\":1,\"fields\":[{\"key\":\"label\",\"type\":\"string\",\"label\":\"Label\",\"default\":\"a\"}]}";
constexpr char sampleId[]="test.package.sample";

fs::path source(const fs::path& root,const std::string& version,const std::string& helper,
    const std::string& id=sampleId,const std::string& extra=settings) {
    const auto folder=root/(L"source-"+std::to_wstring(std::hash<std::string>{}(version+helper+id+extra)));
    fs::remove_all(folder);
    put(folder/L"plugin.json",manifest(id,version,extra));
    put(folder/L"plugin.exe","program");
    put(folder/L"lib"/L"helper.dll",helper);
    return folder;
}
fs::path packed(const fs::path& folder) {
    auto archive=folder;
    archive+=pluginPackageExtension;
    std::wstring error;
    if(!packPlugin(folder,archive,error))std::fprintf(stderr,"pack: %s\n",winrt::to_string(error).c_str());
    CHECK(fs::exists(archive)&&error.empty());
    return archive;
}
size_t entries(const fs::path& folder) {
    std::error_code error;
    size_t count=0;
    for(fs::directory_iterator at(folder,error),end;!error&&at!=end;at.increment(error))++count;
    return count;
}
struct Places {
    fs::path root,plugins,staging,profile;
};
Places fresh(const fs::path& work,const wchar_t* name) {
    Places at;
    at.root=work/name;
    fs::remove_all(at.root);
    at.plugins=at.root/L"plugins";
    at.staging=at.root/L"plugin-staging";
    at.profile=at.root;
    fs::create_directories(at.plugins);
    return at;
}
PluginPackage open(const Places& at,const fs::path& archive) {
    std::wstring error;
    auto package=openPluginPackage(archive,at.plugins,at.staging,error);
    if(!package)std::fprintf(stderr,"open: %ls\n",error.c_str());
    CHECK(package.has_value());
    return std::move(*package);
}
void install(const Places& at,const fs::path& archive) {
    const auto package=open(at,archive);
    std::wstring error;
    CHECK(installPluginPackage(package,at.profile,error));
}
PluginManifest installed(const Places& at) {
    const auto found=discoverPlugins(at.plugins);
    CHECK(found.size()==1&&found.front().manifest);
    return *found.front().manifest;
}
// The message, or empty when the package was accepted.
std::wstring refusal(const Places& at,const fs::path& archive) {
    std::wstring error;
    const auto package=openPluginPackage(archive,at.plugins,at.staging,error);
    if(package){
        discardPluginPackage(*package);
        return {};
    }
    CHECK(!error.empty());
    CHECK(entries(at.staging)==0);
    return error;
}
// Holds a file open the way a running program holds its own: it cannot be renamed or deleted.
struct Held {
    HANDLE file;
    explicit Held(const fs::path& path):file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)) { CHECK(file!=INVALID_HANDLE_VALUE); }
    ~Held() { CloseHandle(file); }
};

void checkPackInstallUpdate(const fs::path& work) {
    const auto at=fresh(work,L"lifecycle");
    const auto first=packed(source(at.root,"1.0.0","one"));
    const auto bytes=get(first);
    packed(source(at.root,"1.0.0","one"));
    CHECK(get(first)==bytes); // The same files make the same package.

    std::wstring error;
    {
        const auto package=open(at,first);
        CHECK(package.change==PluginChange::install&&package.installedVersion.empty());
        CHECK(package.manifest.id==L"test.package.sample"&&package.sha256.size()==64);
        CHECK(package.target==at.plugins/L"test.package.sample");
        CHECK(entries(at.plugins)==0); // Opening changes nothing there.
        const auto asked=describePluginPackage(package);
        for(const std::wstring_view part:{std::wstring_view(L"test.package.sample"),std::wstring_view(package.sha256),
            std::wstring_view(L"新しく追加します。"),std::wstring_view(L"作者を証明しません")})
            CHECK(asked.find(part)!=std::wstring::npos);
        CHECK(asked.find(L"実行許可は取り消し")==std::wstring::npos);
        CHECK(asked.ends_with(L"\n\n追加しますか？"));
        CHECK(installPluginPackage(package,at.profile,error));
    }
    auto current=installed(at);
    CHECK(current.version==L"1.0.0"&&get(current.folder/L"lib"/L"helper.dll")=="one");
    CHECK(entries(at.staging)==0);

    // The user turns it on and changes a setting.
    CHECK(approvePlugin(at.profile,current,std::wstring(64,L'a')));
    CHECK(pluginApproved(at.profile,current,std::wstring(64,L'a')));
    CHECK(savePluginValues(at.profile,current,{PluginValue{std::wstring(L"kept")}}));

    // Only a library changes: the entry and the declarations are the same, and it is still asked again.
    const auto second=packed(source(at.root,"1.0.1","two"));
    {
        const auto package=open(at,second);
        CHECK(package.change==PluginChange::update&&package.installedVersion==L"1.0.0");
        CHECK(describePluginPackage(package).ends_with(L"\n\n更新しますか？"));
        CHECK(installPluginPackage(package,at.profile,error));
    }
    current=installed(at);
    CHECK(current.version==L"1.0.1"&&get(current.folder/L"lib"/L"helper.dll")=="two");
    CHECK(!pluginApproved(at.profile,current,std::wstring(64,L'a')));
    const auto values=loadPluginValues(at.profile,current);
    CHECK(values.values.size()==1&&std::get<std::wstring>(values.values[0])==L"kept");

    {
        const auto again=open(at,second);
        CHECK(again.change==PluginChange::reinstall);
        discardPluginPackage(again);
        const auto older=open(at,first);
        CHECK(older.change==PluginChange::downgrade);
        CHECK(describePluginPackage(older).find(L"版 1.0.1 から古い版 1.0.0 へ戻します。\nこれまでの実行許可は取り消し")
            !=std::wstring::npos);
        discardPluginPackage(older);
    }
    // These spellings are valid in plugin.json. Compare the numbers the way the registry does.
    {
        const auto newer=open(at,packed(source(at.root,"01.0.2","three")));
        CHECK(newer.change==PluginChange::update);
        discardPluginPackage(newer);
        const auto same=open(at,packed(source(at.root,"1.0.000001","three")));
        CHECK(same.change==PluginChange::reinstall);
        discardPluginPackage(same);
        const auto older=open(at,packed(source(at.root,"0.999999.0","three")));
        CHECK(older.change==PluginChange::downgrade);
        discardPluginPackage(older);
    }

    CHECK(entries(at.staging)==0);

    CHECK(approvePlugin(at.profile,current,std::wstring(64,L'b')));
    CHECK(uninstallPlugin(at.plugins,at.staging,at.profile,current.id,error));
    CHECK(entries(at.plugins)==0&&entries(at.staging)==0);
    CHECK(!pluginApproved(at.profile,current,std::wstring(64,L'b')));
    CHECK(std::get<std::wstring>(loadPluginValues(at.profile,current).values[0])==L"kept");
    CHECK(!uninstallPlugin(at.plugins,at.staging,at.profile,current.id,error)&&!error.empty());
}

void checkFailuresKeepTheOldOne(const fs::path& work) {
    const auto at=fresh(work,L"failures");
    install(at,packed(source(at.root,"1.0.0","one")));
    const auto second=packed(source(at.root,"2.0.0","two"));
    std::wstring error;
    const auto unchanged=[&]{
        const auto current=installed(at);
        return current.version==L"1.0.0"&&get(current.folder/L"lib"/L"helper.dll")=="one";
    };
    {
        const auto package=open(at,second);
        const auto approved=installed(at);
        CHECK(approvePlugin(at.profile,approved,std::wstring(64,L'a')));
        const Held running(package.target/L"plugin.exe");
        CHECK(!installPluginPackage(package,at.profile,error)&&!error.empty());
        CHECK(!uninstallPlugin(at.plugins,at.staging,at.profile,L"test.package.sample",error));
        CHECK(unchanged());
        // Nothing was replaced, so the plugin stays as the user turned it on.
        CHECK(pluginApproved(at.profile,approved,std::wstring(64,L'a')));
        discardPluginPackage(package);
    }
    {
        const auto package=open(at,second);
        CHECK(!installPluginPackage(package,at.profile,error,
            [](const char*){throw std::runtime_error("injected");}));
        CHECK(unchanged());
        discardPluginPackage(package);
        CHECK(entries(at.staging)==0);
    }
    // The installed folder changed while the user was looking at the package.
    {
        const auto package=open(at,second);
        put(package.target/L"plugin.json",manifest(sampleId,"1.5.0",settings));
        CHECK(!installPluginPackage(package,at.profile,error));
        CHECK(installed(at).version==L"1.5.0");
        discardPluginPackage(package);
    }
}

// A plugin whose program is gone does not load, and can still be replaced or removed.
void checkBroken(const fs::path& work) {
    const auto at=fresh(work,L"broken");
    const auto first=packed(source(at.root,"1.0.0","one"));
    install(at,first);
    fs::remove(at.plugins/L"test.package.sample"/L"plugin.exe");
    CHECK(!discoverPlugins(at.plugins).front().manifest);
    {
        const auto package=open(at,first);
        CHECK(package.change==PluginChange::reinstall&&package.installedVersion==L"1.0.0");
        std::wstring error;
        CHECK(installPluginPackage(package,at.profile,error));
    }
    CHECK(installed(at).version==L"1.0.0");
    fs::remove(at.plugins/L"test.package.sample"/L"plugin.exe");
    std::wstring error;
    CHECK(uninstallPlugin(at.plugins,at.staging,at.profile,L"test.package.sample",error));
    CHECK(entries(at.plugins)==0);
}

// No manifest is given for an id that two folders claim or whose plugin.json cannot be read, so that a saved place
// of its widget says the plugin is not found.
void checkNoManifest(const fs::path& work) {
    const auto at=fresh(work,L"no-manifest");
    const auto add=[&](const wchar_t* folder){
        put(at.plugins/folder/L"plugin.json",manifest(sampleId,"1.0.0"));
        put(at.plugins/folder/L"plugin.exe","program");
    };
    const auto gone=[&]{ return pluginNotFound(discoverPlugins(at.plugins),L"test.package.sample"); };
    add(L"first");
    CHECK(!gone());
    add(L"second");
    CHECK(gone());
    fs::remove_all(at.plugins/L"second");
    CHECK(!gone());
    put(at.plugins/L"first"/L"plugin.json","{");
    CHECK(gone());
}

void checkWhereItGoes(const fs::path& work) {
    // A folder that was copied in by hand keeps its name when it is updated.
    const auto at=fresh(work,L"where");
    fs::copy(source(at.root,"1.0.0","one"),at.plugins/L"by-hand",fs::copy_options::recursive);
    const auto second=packed(source(at.root,"1.1.0","two"));
    {
        const auto package=open(at,second);
        CHECK(package.target==at.plugins/L"by-hand"&&package.change==PluginChange::update);
        std::wstring error;
        CHECK(installPluginPackage(package,at.profile,error));
    }
    CHECK(entries(at.plugins)==1&&installed(at).version==L"1.1.0");

    fs::copy(at.plugins/L"by-hand",at.plugins/L"twice",fs::copy_options::recursive);
    CHECK(!refusal(at,second).empty()); // Two folders claim the id.
    std::wstring error;
    CHECK(!uninstallPlugin(at.plugins,at.staging,at.profile,L"test.package.sample",error));
    CHECK(entries(at.plugins)==2);

    const auto taken=fresh(work,L"taken");
    put(taken.plugins/L"test.package.sample"/L"note.txt","someone's files");
    CHECK(!refusal(taken,second).empty());
    CHECK(get(taken.plugins/L"test.package.sample"/L"note.txt")=="someone's files");
}

void checkRefusals(const fs::path& work) {
    const auto at=fresh(work,L"refusals");
    const auto good=packed(source(at.root,"1.0.0","one"));
    CHECK(refusal(at,good).empty());

    const auto bytes=get(good);
    const auto bad=at.root/L"bad.luardex-plugin";
    CHECK(!refusal(at,bad).empty()); // No such file.
    put(bad,"not a package at all, only text that is long enough to have an end record");
    CHECK(!refusal(at,bad).empty());
    put(bad,bytes.substr(0,bytes.size()-10));
    CHECK(!refusal(at,bad).empty());

    // A name that would leave the folder, written over a harmless one of the same length.
    auto escaped=bytes;
    for(size_t found=escaped.find("lib/helper.dll");found!=std::string::npos;found=escaped.find("lib/helper.dll"))
        escaped.replace(found,14,"../helperx.dll");
    CHECK(escaped!=bytes);
    put(bad,escaped);
    CHECK(!refusal(at,bad).empty());
    CHECK(!fs::exists(at.staging/L"helperx.dll"));

    const auto folder=source(at.root,"1.0.0","raw");
    const auto made=[&](const std::vector<update::PackSource>& sources){
        std::wstring error;
        CHECK(update::writePackage(bad,sources,error));
        return refusal(at,bad);
    };
    const update::PackSource json{L"plugin.json",folder/L"plugin.json"},exe{L"plugin.exe",folder/L"plugin.exe"};
    CHECK(made({json,exe}).empty());
    CHECK(!made({exe}).empty());  // No manifest.
    CHECK(!made({json}).empty()); // The entry is not inside.
    CHECK(!made({json,exe,{L"PLUGIN.EXE",folder/L"plugin.exe"}}).empty()); // One file on NTFS.

    CHECK(!refusal(at,packed(source(at.root,"1.0.0","new","test.package.sample",
        ",\"minHostVersion\":\"99.0.0\""))).empty());
    // Not with packPlugin(), which does not make such a one.
    const auto device=source(at.root,"1.0.0","device","con.sample");
    CHECK(made({{L"plugin.json",device/L"plugin.json"},{L"plugin.exe",device/L"plugin.exe"}}).find(L"con.sample")!=std::wstring::npos);
    CHECK(entries(at.plugins)==0);
}

// The id of a folder that does not load is whatever its plugin.json says. Removing it touches nothing else.
void checkHostileId(const fs::path& work) {
    const auto at=fresh(work,L"hostile");
    put(at.root/L"settings.json","the settings of the application");
    fs::create_directories(at.profile/L"plugin-approvals");
    put(at.plugins/L"hostile"/L"plugin.json",manifest("..\\\\settings","1.0.0"));
    put(at.plugins/L"hostile"/L"plugin.exe","program");
    std::wstring error;
    CHECK(uninstallPlugin(at.plugins,at.staging,at.profile,L"..\\settings",error));
    CHECK(entries(at.plugins)==0&&entries(at.staging)==0);
    CHECK(get(at.root/L"settings.json")=="the settings of the application");
}

void checkPacking(const fs::path& work) {
    const auto at=fresh(work,L"packing");
    const auto folder=source(at.root,"1.0.0","one");
    std::wstring error;
    CHECK(!packPlugin(folder,folder/L"self.luardex-plugin",error));
    put(folder/L"self.luardex-plugin","an earlier package");
    CHECK(!packPlugin(folder,folder/L"self.luardex-plugin",error));
    fs::remove(folder/L"self.luardex-plugin");
    put(folder/L"\u8aac\u660e.txt","a name a package cannot carry");
    CHECK(!packPlugin(folder,at.root/L"named.luardex-plugin",error)&&!error.empty());
    CHECK(!packPlugin(at.plugins,at.root/L"empty.luardex-plugin",error)); // No manifest.
    // What no one could open is not packed.
    put(at.root/L"device"/L"plugin.json",manifest("nul.sample","1.0.0"));
    put(at.root/L"device"/L"plugin.exe","program");
    CHECK(!packPlugin(at.root/L"device",at.root/L"device.luardex-plugin",error)&&error.find(L"nul.sample")!=std::wstring::npos);
    CHECK(!fs::exists(at.root/L"device.luardex-plugin"));
}

// A program that stopped between moving the old folder aside and putting the new one in place.
void checkInterrupted(const fs::path& work) {
    const auto at=fresh(work,L"interrupted");
    install(at,packed(source(at.root,"1.0.0","one")));
    const auto folder=at.plugins/L"test.package.sample";
    const auto aside=at.staging/L"11-22-1";
    fs::create_directories(aside/L"new");
    fs::rename(folder,aside/L"previous");
    put(at.staging/L"11-22-2"/L"previous"/L"plugin.json",manifest("..","1.0.0")); // Not an id: stays.
    put(at.staging/L"11-22-3"/L"previous"/L"plugin.json","not json");
    put(at.staging/L"notes"/L"previous"/L"plugin.json",manifest("test.package.other","1.0.0"));

    const auto restored=restorePluginPackages(at.plugins,at.staging);
    CHECK(restored.size()==1&&restored.front()==L"test.package.sample");
    CHECK(installed(at).version==L"1.0.0"&&get(folder/L"lib"/L"helper.dll")=="one");
    CHECK(!fs::exists(aside)&&entries(at.plugins)==1);
    CHECK(fs::exists(at.staging/L"11-22-2"/L"previous")&&fs::exists(at.staging/L"11-22-3"/L"previous"));
    CHECK(fs::exists(at.staging/L"notes"/L"previous"));

    // With the id installed again, the copy that was moved aside is not touched.
    put(aside/L"previous"/L"plugin.json",manifest("test.package.sample","0.9.0"));
    CHECK(restorePluginPackages(at.plugins,at.staging).empty());
    CHECK(installed(at).version==L"1.0.0"&&fs::exists(aside/L"previous"/L"plugin.json"));
    CHECK(restorePluginPackages(at.plugins,at.root/L"no-such-folder").empty());
}
void checkLeftovers(const fs::path& work) {
    const auto at=fresh(work,L"leftovers");
    put(at.staging/L"1-2-3"/L"new"/L"old.txt","left by a crash");
    put(at.staging/L"4-5-6"/L"previous"/L"plugin.json","the only copy of a plugin");
    put(at.staging/L"7-8-9"/L"removed"/L"plugin.json","another only copy");
    put(at.staging/L"7-8-10"/L"removed"/L"plugin.json","left of a plugin that was removed");
    put(at.staging/L"7-8-10"/L"done","");
    put(at.staging/L"notes"/L"keep.txt","not made by the installer");
    const auto package=open(at,packed(source(at.root,"1.0.0","one")));
    CHECK(!fs::exists(at.staging/L"1-2-3"));
    CHECK(fs::exists(at.staging/L"4-5-6"/L"previous"/L"plugin.json"));
    CHECK(fs::exists(at.staging/L"7-8-9"/L"removed"/L"plugin.json"));
    CHECK(!fs::exists(at.staging/L"7-8-10"));
    CHECK(fs::exists(at.staging/L"notes"/L"keep.txt"));
    discardPluginPackage(package);
}
// A program that is only reading a file keeps it from being deleted, and its folder from being renamed.
HANDLE keepOpen(const fs::path& file) {
    const auto handle=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    CHECK(handle!=INVALID_HANDLE_VALUE);
    return handle;
}
void checkUndeletable(const fs::path& work) {
    const auto at=fresh(work,L"undeletable");
    std::wstring error;
    auto package=open(at,packed(source(at.root,"1.0.0","one")));
    CHECK(installPluginPackage(package,at.profile,error));
    // Another program opens a file of the old version just after it was moved aside.
    package=open(at,packed(source(at.root,"2.0.0","two")));
    const auto old=package.work/L"previous"/L"plugin.json";
    HANDLE held{};
    CHECK(installPluginPackage(package,at.profile,error,[&](const char*){held=keepOpen(old);}));
    CHECK(installed(at).version==L"2.0.0"&&fs::exists(old));
    // Neither the next package nor the removal of the plugin brings the old version back.
    discardPluginPackage(open(at,packed(source(at.root,"2.0.0","two"))));
    CHECK(uninstallPlugin(at.plugins,at.staging,at.profile,L"test.package.sample",error));
    CHECK(restorePluginPackages(at.plugins,at.staging).empty()&&!fs::exists(at.plugins/L"test.package.sample"));
    CHECK(fs::exists(old));
    CloseHandle(held);
    discardPluginPackage(open(at,packed(source(at.root,"2.0.0","two"))));
    CHECK(!fs::exists(package.work));
}
// Another reader has a file of the folder open for a moment, as the settings page that reads every plugin.json or
// a virus scanner does: opened here, and let go of by another thread a little later.
struct Briefly {
    std::thread release;
    explicit Briefly(const fs::path& file) {
        const auto handle=keepOpen(file);
        release=std::thread([handle]{Sleep(200);CloseHandle(handle);});
    }
    ~Briefly() { release.join(); }
};
void checkBrieflyHeld(const fs::path& work) {
    const auto at=fresh(work,L"briefly-held");
    install(at,packed(source(at.root,"1.0.0","one")));
    const auto folder=at.plugins/L"test.package.sample";
    std::wstring error;
    { // The old folder is moved aside.
        const auto package=open(at,packed(source(at.root,"2.0.0","two")));
        const Briefly read(folder/L"plugin.json");
        CHECK(installPluginPackage(package,at.profile,error));
    }
    CHECK(installed(at).version==L"2.0.0");
    { // The old folder is put back after a failure.
        const auto package=open(at,packed(source(at.root,"3.0.0","three")));
        std::optional<Briefly> read;
        CHECK(!installPluginPackage(package,at.profile,error,[&](const char*){
            read.emplace(package.work/L"previous"/L"plugin.json");
            throw std::runtime_error("injected");
        }));
        CHECK(installed(at).version==L"2.0.0"&&error.find(package.work.wstring())==std::wstring::npos);
        discardPluginPackage(package);
    }
    { // Removal.
        const Briefly read(folder/L"plugin.json");
        CHECK(uninstallPlugin(at.plugins,at.staging,at.profile,L"test.package.sample",error));
    }
    CHECK(!fs::exists(folder)&&entries(at.staging)==0);
}
// Not let go of: nothing is replaced or removed, and what the user turned on stays so.
void checkStaysHeld(const fs::path& work) {
    const auto at=fresh(work,L"stays-held");
    install(at,packed(source(at.root,"1.0.0","one")));
    const auto folder=at.plugins/L"test.package.sample";
    const auto approved=installed(at);
    CHECK(approvePlugin(at.profile,approved,std::wstring(64,L'a')));
    const auto package=open(at,packed(source(at.root,"2.0.0","two")));
    const auto handle=keepOpen(folder/L"plugin.json");
    std::wstring replaced,removed;
    CHECK(!installPluginPackage(package,at.profile,replaced)&&replaced.find(L"使用中")!=std::wstring::npos);
    CHECK(!uninstallPlugin(at.plugins,at.staging,at.profile,L"test.package.sample",removed)&&
        removed.find(L"使用中")!=std::wstring::npos);
    // Asked to stop, it does not wait for the file: waiting for both would take well over this.
    std::stop_source stopped;
    stopped.request_stop();
    const auto before=GetTickCount64();
    CHECK(!installPluginPackage(package,at.profile,replaced,{},stopped.get_token()));
    CHECK(!uninstallPlugin(at.plugins,at.staging,at.profile,L"test.package.sample",removed,stopped.get_token()));
    CHECK(GetTickCount64()-before<900);
    CloseHandle(handle);
    CHECK(installed(at).version==L"1.0.0"&&get(folder/L"lib"/L"helper.dll")=="one");
    CHECK(pluginApproved(at.profile,approved,std::wstring(64,L'a')));
    discardPluginPackage(package);
    CHECK(entries(at.staging)==0);
}
// Asked to stop, it leaves nothing behind.
void checkStopped(const fs::path& work) {
    const auto at=fresh(work,L"stopped");
    const auto archive=packed(source(at.root,"1.0.0","one"));
    std::stop_source stop;
    stop.request_stop();
    std::wstring error;
    CHECK(!openPluginPackage(archive,at.plugins,at.staging,error,luardexPluginHost(),stop.get_token())&&!error.empty());
    CHECK(entries(at.staging)==0&&entries(at.plugins)==0);
}
template<class Condition> bool soon(Condition condition) {
    const auto until=GetTickCount64()+10000;
    while(!condition()){
        if(GetTickCount64()>until)return false;
        Sleep(1);
    }
    return true;
}
// Stands for what a piece of work holds: says when it is let go.
struct Freight {
    explicit Freight(std::function<void()> done):gone(std::move(done)){}
    Freight(const Freight&)=delete;
    Freight& operator=(const Freight&)=delete;
    ~Freight(){gone();}
    std::function<void()> gone;
};
void checkWork() {
    constexpr UINT ready=WM_APP+1;
    const HWND owner=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    CHECK(owner!=nullptr);
    const auto here=GetCurrentThreadId();
    const std::shared_ptr<void> go(CreateEventW(nullptr,TRUE,FALSE,nullptr),CloseHandle);
    PluginPackageWork work;
    CHECK(!work.busy()&&!work.answered()&&!work.take()&&work.finish(0));
    // It does not hold up this thread, takes one piece at a time, and answers here.
    std::atomic<DWORD> worked{},dropped{};
    int answers=0,failures=0;
    {
        auto files=std::make_shared<Freight>([&]{dropped=GetCurrentThreadId();});
        CHECK(work.start(owner,ready,[&,go,files=std::move(files)](std::stop_token)->PluginPackageWork::Answer{
            worked=GetCurrentThreadId();
            WaitForSingleObject(go.get(),INFINITE);
            return [&]{++answers;};
        },[&]{++failures;}));
    }
    CHECK(work.busy()&&!work.answered()&&!work.take()&&work.busy());
    CHECK(!work.start(owner,ready,[](std::stop_token){return PluginPackageWork::Answer{};},{}));
    SetEvent(go.get());
    MSG message{};
    CHECK(soon([&]{return PeekMessageW(&message,owner,ready,ready,PM_REMOVE)!=FALSE;}));
    CHECK(work.busy()&&work.answered()&&answers==0);
    work.stop(); // The page can be left while an answer waits: it is still here, to be released by its taker.
    const auto answer=work.take();
    CHECK(answer&&!work.busy()&&!work.answered());
    answer();
    CHECK(answers==1&&failures==0&&worked!=here);
    CHECK(dropped==worked); // What the work held may be thousands of files to remove.
    // Work that throws is answered by the other one.
    CHECK(work.start(owner,ready,[](std::stop_token)->PluginPackageWork::Answer{throw std::bad_alloc();},[&]{++failures;}));
    CHECK(soon([&]{return work.answered();}));
    work.take()();
    CHECK(failures==1&&answers==1);
    // The end of the program: work that sees the request ends in time, and its answer is dropped.
    CHECK(work.start(owner,ready,[&](std::stop_token stop)->PluginPackageWork::Answer{
        while(!stop.stop_requested())Sleep(1);
        return [&]{++answers;};
    },{}));
    CHECK(work.finish(10000)&&!work.busy()&&!work.take()&&answers==1);
    // Work that does not is left behind and still gives back what it holds.
    ResetEvent(go.get());
    std::atomic_bool gone{};
    {
        auto files=std::make_shared<Freight>([&]{gone=true;});
        CHECK(work.start(owner,ready,[&,go,files=std::move(files)](std::stop_token)->PluginPackageWork::Answer{
            WaitForSingleObject(go.get(),INFINITE);
            return [&]{++answers;};
        },{}));
    }
    while(PeekMessageW(&message,owner,ready,ready,PM_REMOVE)){}
    CHECK(!work.finish(20)&&!work.busy()&&!gone);
    SetEvent(go.get());
    CHECK(soon([&]{return gone.load();}));
    Sleep(20);
    CHECK(!PeekMessageW(&message,owner,ready,ready,PM_REMOVE)&&answers==1);
    DestroyWindow(owner);
}
}

int wmain(int argc,wchar_t** argv) {
    winrt::init_apartment();
    CHECK(argc==2);
    const fs::path work=argv[1];
    fs::create_directories(work);
    checkPackInstallUpdate(work);
    checkFailuresKeepTheOldOne(work);
    checkBroken(work);
    checkNoManifest(work);
    checkWhereItGoes(work);
    checkRefusals(work);
    checkUndeletable(work);
    checkHostileId(work);
    checkPacking(work);
    checkLeftovers(work);
    checkBrieflyHeld(work);
    checkStaysHeld(work);
    checkInterrupted(work);
    checkStopped(work);
    checkWork();
    std::puts("plugin packages: all checks passed");
    return 0;
}
