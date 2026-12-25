#pragma once
#include "core/storage.h"
#include "plugins/plugin_package.h"
#include "plugins/registry_keys.h"
#include "update/http.h"

// The list of published plugins (docs/plugin-registry.md): checking and reading it, asking it questions and
// getting a package that it names. Nothing here makes a window or a thread, and nothing is installed. The
// calls that take a Transport block, so a program with windows makes them on a worker, one at a time for one
// profile. The limits on time of the transport are for each wait, not for a whole transfer, and cancel is seen
// between waits: a thread with windows must not wait for the worker to end.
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

struct RegistryEnvironment {
    fs::path data; // The folder of the profile (dataPath()). The record and the cache go in plugin-registry below.
    std::span<const update::PublicKey> keys=pluginRegistryKeys();
    update::Transport* index{};    // Made with pluginRegistryIndexHttp().
    update::Transport* packages{}; // Made with pluginRegistryPackageHttp().
    HANDLE cancel{};               // An event that stops a transfer when set; may be null.
    // Where it is noted that something could not be saved: what failed and the error code, no address or path.
    void (*report)(std::wstring_view){&dx::log};
};
// The hosts each transfer and each of its redirects may go to.
update::HttpOptions pluginRegistryIndexHttp();
update::HttpOptions pluginRegistryPackageHttp();

struct RegistryLoad {
    std::optional<RegistryIndex> index;
    bool cached{};      // The index is the kept copy: the server was not asked, or nothing came from it.
    bool unavailable{}; // This build trusts no key, so no list can be used.
    std::wstring error; // In Japanese. It can come with a kept index.
};
// The kept copy, checked again. No network.
RegistryLoad loadPluginRegistry(const RegistryEnvironment& environment);
// Asks the server, and keeps what verifies. When nothing comes from it, the kept copy is given with the reason.
// A list that comes and cannot be trusted gives the reason only. The list and its signature are two transfers,
// so just after a new list is published they may not match yet; that is such a case, and asking again helps.
RegistryLoad refreshPluginRegistry(const RegistryEnvironment& environment);

// https://github.com/<owner>/<repository>/releases/download/<tag>/<file>, with nothing to escape.
bool pluginRegistryPackageUrl(std::wstring_view url);
// A plain https address of up to 200 characters, with no user name and no port.
bool pluginRegistryHomepageUrl(std::wstring_view url);
struct RegistryDownload {
    fs::path file;      // Empty unless the bytes are the listed ones.
    std::wstring error;
};
// Gets one listed package into plugin-registry/downloads, removing what an earlier call left there, so only one
// call may run at a time. It is not opened or installed: the caller does that with openPluginPackage, compares
// with registryPackageMismatch, and deletes the file.
RegistryDownload downloadRegistryPackage(const RegistryEnvironment& environment,const RegistryVersion& version);
// Empty when the opened package is the listed one; otherwise why it must not be installed.
std::wstring registryPackageMismatch(const PluginPackage& package,const RegistryPlugin& plugin,
    const RegistryVersion& version);

// The categories a plugin can be listed under, as they are written in the list.
std::span<const std::wstring_view> pluginRegistryCategories();
// The plugins of the list that have every word of text in their name, author, summary, tags or id, without
// regard to case. An empty category is any. The pointers are into index.
std::vector<const RegistryPlugin*> searchPluginRegistry(const RegistryIndex& index,std::wstring_view text,
    std::wstring_view category={});

enum class RegistryAvailability { notInstalled, current, updateAvailable, unsupported };
struct RegistryStatus {
    RegistryAvailability availability{};
    const RegistryVersion* version{}; // The one to get; null when current or unsupported.
    std::wstring reason;              // Why the newest version cannot be used here, when it cannot.
};
// installed is the version in the installed plugin.json, or empty.
RegistryStatus registryPluginStatus(const RegistryPlugin& plugin,std::wstring_view installed,
    const PluginHostInfo& host=luardexPluginHost());
}
