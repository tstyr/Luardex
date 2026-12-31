#pragma once
#include "plugins/github_store.h"
#include "plugins/plugin_registry.h"

// Where the plugin page gets the list and a listed package. The application is built with
// plugin_gallery_source.cpp, which uses the keys, addresses and hosts compiled into it. A build for checking the
// screens takes tests/gallery/GalleryStandIn.cpp instead, so that nothing in the application can point it
// elsewhere. They block; the caller runs them on a worker, one at a time (PluginGalleryFetch).
namespace dx {
// Whether there is a list to show at all. Without it the plugin page has no gallery. A build with a key shows the
// signed list and nothing else; one without shows the unsigned list of github_store.h, told as such.
bool pluginGalleryUsable();
PluginTrustTier pluginGalleryTier(); // Of that list. It never depends on what was read.
RegistryLoad pluginGalleryKept(const fs::path& data); // The kept copy. No network.
RegistryLoad pluginGalleryList(const fs::path& data,std::stop_token stop);
RegistryPackage pluginGalleryPackage(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop);
// A repository that the user named, which is in no list: what its release has, and one package of it.
GitHubInspection pluginGalleryRelease(const fs::path& data,const GitHubTarget& target,std::stop_token stop);
RegistryPackage pluginGalleryDirect(const fs::path& data,const GitHubAsset& asset,const fs::path& plugins,
    std::stop_token stop);
}
