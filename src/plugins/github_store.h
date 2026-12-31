#pragma once
#include "plugins/github_store_rules.h"
#include "plugins/plugin_registry.h"

// The store without a server and without a signing key: the list in registry/catalog.json of this repository, and
// packages from the releases of a repository that the user names (docs/plugin-registry.md). github_store_rules.h says
// what is accepted.
//
// Nothing here is signed, so nothing here is told as more than "the bytes are those that were named". No call installs
// or turns anything on: what is fetched is opened with openPluginPackage and goes through the same question as a
// package file that the user picks. As in plugin_registry.h the calls that go to a server block, one at a time for
// one profile.
namespace dx {
struct StoreEnvironment {
    fs::path data;                  // The folder of the profile. The kept list and the downloads go in github-store below.
    update::Transport* catalog{};   // Made with storeCatalogHttp().
    update::Transport* api{};       // Made with storeApiHttp().
    update::Transport* packages{};  // Made with pluginRegistryPackageHttp(), which has the same hosts as here.
    std::string bundled;            // The list that came with the application; empty when it has none.
    // The longest that a list or a release, and a package, may take.
    ULONGLONG answerMs{60000},packageMs{600000};
    std::function<ULONGLONG()> clock{[]{return GetTickCount64();}};
    void (*report)(std::wstring_view){&dx::log}; // What could not be saved; no address and no path.
};
update::HttpOptions storeCatalogHttp();
update::HttpOptions storeApiHttp();

// The kept or the bundled list, whichever is newer. No network.
RegistryLoad loadStoreCatalog(const StoreEnvironment& environment);
// Asks for the list and keeps it. When that fails, for whatever reason, the list that is here is given with the reason.
RegistryLoad refreshStoreCatalog(const StoreEnvironment& environment,std::stop_token stop={});
// A listed plugin, from the list that is here. As getRegistryPackage: opened and compared, not installed.
RegistryPackage getStorePackage(const StoreEnvironment& environment,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,const fs::path& staging,const PluginHostInfo& host=luardexPluginHost(),
    std::stop_token stop={});

// What was found in a repository that the user named. Nothing of it has been downloaded.
struct GitHubInspection {
    std::optional<GitHubRelease> release; // Also without a package in it; error says so then.
    RegistryFailure failure{};
    std::wstring error;
};
// The latest release, or the one with the tag. A repository that has only pre-releases gives the newest of those.
GitHubInspection inspectGitHubRelease(const StoreEnvironment& environment,const GitHubTarget& target,
    std::stop_token stop={});
// asset: one of a release that inspectGitHubRelease gave. When it has a .sha256 file, that is read first, and the
// package has to match it.
RegistryPackage getGitHubPackage(const StoreEnvironment& environment,const GitHubAsset& asset,const fs::path& plugins,
    const fs::path& staging,const PluginHostInfo& host=luardexPluginHost(),std::stop_token stop={});

// With the addresses and hosts that are compiled in. Nothing from outside can change them.
RegistryLoad keptStoreCatalog(const fs::path& data); // No network.
RegistryLoad fetchStoreCatalog(const fs::path& data,std::stop_token stop={});
RegistryPackage fetchStorePackage(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop={});
GitHubInspection fetchGitHubRelease(const fs::path& data,const GitHubTarget& target,std::stop_token stop={});
RegistryPackage fetchGitHubPackage(const fs::path& data,const GitHubAsset& asset,const fs::path& plugins,
    std::stop_token stop={});
}
