#include "plugins/plugin_gallery_source.h"

namespace dx {
// With a key only the signed list is used: when it cannot be had, or is refused, the unsigned one does not stand in.
bool pluginGalleryUsable() { return true; }
PluginTrustTier pluginGalleryTier() {
    return pluginRegistryHasKey()?PluginTrustTier::officialSigned:PluginTrustTier::githubCatalog;
}
RegistryLoad pluginGalleryKept(const fs::path& data) {
    return pluginRegistryHasKey()?keptPluginList(data):keptStoreCatalog(data);
}
RegistryLoad pluginGalleryList(const fs::path& data,std::stop_token stop) {
    return pluginRegistryHasKey()?fetchPluginList(data,stop):fetchStoreCatalog(data,stop);
}
RegistryPackage pluginGalleryPackage(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop) {
    return pluginRegistryHasKey()?fetchListedPlugin(data,id,version,plugins,stop):
        fetchStorePackage(data,id,version,plugins,stop);
}
GitHubInspection pluginGalleryRelease(const fs::path& data,const GitHubTarget& target,std::stop_token stop) {
    return fetchGitHubRelease(data,target,stop);
}
RegistryPackage pluginGalleryDirect(const fs::path& data,const GitHubAsset& asset,const fs::path& plugins,
    std::stop_token stop) {
    return fetchGitHubPackage(data,asset,plugins,stop);
}
}
