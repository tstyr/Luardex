#pragma once
#include "core/storage.h"
#include "plugins/plugin_package.h"
#include "plugins/registry_keys.h"
#include "update/http.h"

// The list of published plugins (docs/plugin-registry.md): checking and reading it, asking it questions and
// getting a package that it names. Nothing here makes a window or a thread, and nothing is installed. The
// calls that go to the server block, so a program with windows makes them on a worker, one at a time for one
// profile. A time limit and cancel are looked at between waits and as pieces arrive, not inside a wait of the
// transport (see update::HttpOptions): a thread with windows must not wait for the worker to end.
//
// Anything that cannot be shown to be what a trusted key signed is not used.
namespace dx {
inline constexpr wchar_t pluginRegistryUrl[]=L"https://tstyr.github.io/Luardex/index.json";
inline constexpr wchar_t pluginRegistrySignatureUrl[]=L"https://tstyr.github.io/Luardex/index.json.sig";
inline constexpr size_t pluginRegistryBytes=2*1024*1024;
inline constexpr size_t pluginRegistryLimit=500;       // Plugins in the list.
inline constexpr size_t pluginRegistryVersionLimit=32; // Versions of one plugin.

struct RegistryVersion {
    std::wstring version;                             // Three numbers.
    std::wstring minHostVersion;                      // Empty when none is asked for.
    std::vector<std::wstring> needs;                  // "requires"
    std::vector<std::wstring> permissions,contributes;
    std::wstring packageUrl,sha256,publishedAt;
    unsigned long long size{};
};
struct RegistryPlugin {
    std::wstring id,name,author,summary,description,category,homepage,license; // homepage may be empty.
    std::vector<std::wstring> tags;
    std::vector<RegistryVersion> versions;            // Newest first; never empty.
    // owner/repo of an entry of the unsigned list (github_store.h). Empty in a signed one, which has none.
    std::wstring repository;
};
// Entries that were left out, counted by why. The reasons are for the user.
struct RegistrySkipped {
    std::wstring reason;
    size_t count{};
};
struct RegistryIndex {
    unsigned long long sequence{};
    std::wstring generatedAt;
    std::vector<RegistryPlugin> plugins;              // In the order of the list.
    std::vector<RegistrySkipped> skipped;
};

// Why nothing was given. The text beside it says it to the user.
enum class RegistryFailure {
    none,
    notPrepared,  // No key in this build, or no list published or fetched yet. Not a fault.
    cancelled,
    network,      // Nothing came: no connection, no answer in time, an error from the server.
    refused,      // What came, or the kept copy, cannot be trusted or is not what the list says.
    storage,      // The data folder, the record or the place the package goes to cannot be used.
    notListed,    // The list has no such plugin or version.
    incompatible, // This app cannot use that version.
    unreadable,   // The package cannot be opened.
};

struct RegistryEnvironment {
    fs::path data; // The folder of the profile (dataPath()). The record and the cache go in plugin-registry below.
    std::span<const update::PublicKey> keys=pluginRegistryKeys();
    update::Transport* index{};    // Made with pluginRegistryIndexHttp().
    update::Transport* packages{}; // Made with pluginRegistryPackageHttp().
    HANDLE cancel{};               // An event that stops a transfer when set; may be null.
    // The longest a refresh, and the download of a package, may take; see the top of this file. A list is
    // two transfers.
    ULONGLONG listMs{60000},packageMs{600000};
    std::function<ULONGLONG()> clock{[]{return GetTickCount64();}};
    // Where it is noted that something could not be saved: what failed and the error code, no address or path.
    void (*report)(std::wstring_view){&dx::log};
    PluginFault fault; // Named points where a test acts. The application sets none.
};
// The hosts each transfer and each of its redirects may go to.
update::HttpOptions pluginRegistryIndexHttp();
update::HttpOptions pluginRegistryPackageHttp();

struct RegistryLoad {
    std::optional<RegistryIndex> index;
    bool cached{};      // The index is the kept copy: the server was not asked, or nothing new could be used.
    bool unavailable{}; // This build trusts no key, so no list can be used.
    std::wstring error; // In Japanese. It can come with a kept index.
    RegistryFailure failure{};
    bool bundled{};     // The index is the one that came with the application (github_store.h). cached is set too.
};
// Whether any list can be used: there is a key that was not retired.
bool pluginRegistryHasKey(std::span<const update::PublicKey> keys=pluginRegistryKeys());
// The kept copy, checked again. No network.
RegistryLoad loadPluginRegistry(const RegistryEnvironment& environment);
// Asks the server, and keeps what verifies. When nothing comes from it, the kept copy is given with the reason,
// and so it is when what came cannot be saved. A list that comes and cannot be trusted gives the reason only.
// The list and its signature are two transfers, so just after a new list is published they may not match yet;
// that is such a case, and asking again helps.
RegistryLoad refreshPluginRegistry(const RegistryEnvironment& environment);
// The same, stopped by a stop_token. environment.cancel is not looked at.
RegistryLoad refreshPluginRegistry(const RegistryEnvironment& environment,std::stop_token stop);

// https://github.com/<owner>/<repository>/releases/download/<tag>/<file>, with nothing to escape.
bool pluginRegistryPackageUrl(std::wstring_view url);
// A plain https address of up to 200 characters, with no user name and no port.
bool pluginRegistryHomepageUrl(std::wstring_view url);
struct RegistryDownload {
    fs::path file;      // Empty unless the bytes are the listed ones.
    std::wstring error;
    RegistryFailure failure{};
};
// Gets one listed package into plugin-registry/downloads, removing what an earlier call left there, so only one
// call may run at a time. It is not opened or installed: the caller does that with openPluginPackage, compares
// with registryPackageMismatch, and deletes the file.
RegistryDownload downloadRegistryPackage(const RegistryEnvironment& environment,const RegistryVersion& version);
// Empty when the opened package is the listed one; otherwise why it must not be installed.
std::wstring registryPackageMismatch(const PluginPackage& package,const RegistryPlugin& plugin,
    const RegistryVersion& version);

// A listed plugin, fetched and opened: what the confirmation and installPluginPackage of a package file take.
// Nothing is installed, turned on, approved or started by getting it.
struct RegistryPackage {
    std::optional<PluginPackage> package; // Discard it when it is not installed.
    RegistryFailure failure{};
    std::wstring error;
    bool undigested{}; // No SHA-256 was named to compare it with. Only from github_store.h.
};
// The plugin and version are taken from the kept list, checked again here, so that only what a trusted key
// signed is asked for, whatever the caller still holds. plugins and staging are as for openPluginPackage:
// no other download and no other open package may be under way. environment.cancel is not looked at; stop is.
RegistryPackage getRegistryPackage(const RegistryEnvironment& environment,std::wstring_view id,
    std::wstring_view version,const fs::path& plugins,const fs::path& staging,
    const PluginHostInfo& host=luardexPluginHost(),std::stop_token stop={});

// What a gallery calls, each only when the user asks. The keys, addresses and hosts are the ones compiled in,
// and nothing from outside can change them. They block. While no key is compiled in they ask for nothing.
RegistryLoad fetchPluginList(const fs::path& data,std::stop_token stop={});
RegistryLoad keptPluginList(const fs::path& data); // loadPluginRegistry with the same: no network.
RegistryPackage fetchListedPlugin(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop={});

// The categories a plugin can be listed under, as they are written in the list.
std::span<const std::wstring_view> pluginRegistryCategories();
// The plugins of the list that have every word of text in their name, author, summary, tags or id, without
// regard to case. An empty category is any. As the launcher orders what it finds: the name that was typed,
// then names that begin with it, then the rest, each in the order of the list. The pointers are into index.
std::vector<const RegistryPlugin*> searchPluginRegistry(const RegistryIndex& index,std::wstring_view text,
    std::wstring_view category={});

// unknown: the installed version cannot be read, so it cannot be told whether a listed one is newer.
enum class RegistryAvailability { notInstalled, current, updateAvailable, unsupported, unknown };
struct RegistryStatus {
    RegistryAvailability availability{};
    const RegistryVersion* version{}; // The one to get; null when current, unsupported or unknown.
    std::wstring reason;              // Why the newest version cannot be used here, when it cannot.
    bool installedNewer{};            // The installed one is newer than every listed version.
};
// installed is the version in the installed plugin.json, or empty.
RegistryStatus registryPluginStatus(const RegistryPlugin& plugin,std::wstring_view installed,
    const PluginHostInfo& host=luardexPluginHost());
}
