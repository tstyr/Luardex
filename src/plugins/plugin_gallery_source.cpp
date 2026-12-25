#include "plugins/plugin_gallery_source.h"

namespace dx {
bool pluginGalleryUsable() { return pluginRegistryHasKey(); }
RegistryLoad pluginGalleryKept(const fs::path& data) { return keptPluginList(data); }
RegistryLoad pluginGalleryList(const fs::path& data,std::stop_token stop) { return fetchPluginList(data,stop); }
RegistryPackage pluginGalleryPackage(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop) {
    return fetchListedPlugin(data,id,version,plugins,stop);
}
}
