#pragma once
#include "core/common.h"
#include "plugins/plugin_values.h"

// plugin.json, the description of one plugin folder. Reading it starts nothing.
namespace dx {
inline constexpr int pluginApiVersion=luardex::wire::apiVersion; // Unstable: may change without keeping old plugins working.
inline constexpr size_t pluginManifestBytes=64*1024;

struct PluginManifest {
    std::wstring id,name,version;
    fs::path folder;                       // Canonical plugin folder.
    fs::path entry;                        // Canonical path of the program inside it.
    std::vector<std::wstring> contributes; // "topbar", "widget"
    std::vector<std::wstring> permissions; // "events:theme", "events:media", "events:window"
    std::optional<PluginSettings> settings;
    bool has(std::wstring_view permission) const;
    bool offers(std::wstring_view target) const;
};
struct PluginManifestResult {
    std::optional<PluginManifest> manifest;
    std::wstring error; // Empty when manifest is set.
    fs::path folder;
};
// What the manifest declares, in the words the user is asked to approve. An approval records the same.
std::wstring describePluginDeclaration(const PluginManifest& manifest);
PluginManifestResult parsePluginManifest(std::string_view json,const fs::path& folder);
PluginManifestResult loadPluginManifest(const fs::path& folder);
// One result for every folder directly under root, in name order. A second folder with the same id is refused.
std::vector<PluginManifestResult> discoverPlugins(const fs::path& root);
}
