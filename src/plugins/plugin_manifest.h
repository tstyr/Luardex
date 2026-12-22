#pragma once
#include "core/common.h"
#include "plugins/plugin_values.h"

// plugin.json, the description of one plugin folder. Reading it starts nothing.
namespace dx {
inline constexpr int pluginApiVersion=luardex::wire::apiVersion; // Unstable: may change without keeping old plugins working.
inline constexpr size_t pluginManifestBytes=64*1024;

// A desktop widget a manifest declares. The size is what it starts out with, in DIP.
struct PluginWidget {
    std::wstring id,name;
    int width{},height{};
    std::optional<PluginSettings> settings; // Values are kept for each placed widget.
};
inline constexpr size_t pluginWidgetLimit=4; // For one plugin.
inline constexpr int widgetMinWidth=120,widgetMaxWidth=480,widgetMinHeight=48,widgetMaxHeight=480;

struct PluginManifest {
    std::wstring id,name,version;
    std::wstring minHostVersion;           // Empty when the manifest asks for none.
    std::vector<std::wstring> needs;       // "requires": feature names the plugin cannot do without.
    fs::path folder;                       // Canonical plugin folder.
    fs::path entry;                        // Canonical path of the program inside it.
    std::vector<std::wstring> contributes; // "topbar", "widget", "panel", "search"
    std::vector<std::wstring> permissions; // "events:theme", "events:media", "events:window"
    std::optional<PluginSettings> settings;
    std::vector<PluginWidget> widgets;     // Empty unless contributes has "widget".
    const PluginWidget* widget(std::wstring_view id) const;
    bool has(std::wstring_view permission) const;
    bool offers(std::wstring_view target) const;
};
struct PluginManifestResult {
    std::optional<PluginManifest> manifest;
    std::wstring error; // Empty when manifest is set.
    fs::path folder;
};
// What a host tells each plugin at initialize, and what a manifest's requirements are checked against.
struct PluginHostInfo {
    std::wstring version;              // The app's file version, four numbers.
    std::vector<std::wstring> features;
};
// This build of Luardex. A feature is listed only once the application really provides it.
inline PluginHostInfo luardexPluginHost() { return {L"0.1.0.6",{L"topbar",L"theme",L"settings",L"panel",L"native-ui",L"widget",L"search"}}; }
// Empty when the host meets what the manifest asks for; otherwise why not, in words for the user.
std::wstring pluginUnmetRequirement(const PluginManifest& manifest,const PluginHostInfo& host=luardexPluginHost());
// What the manifest declares, in the words the user is asked to approve. An approval records the same.
// Whether the host has somewhere to show the plugin: a top bar item, or widgets it can put on screen.
bool pluginRunnable(const PluginManifest& manifest,const PluginHostInfo& host=luardexPluginHost());
std::wstring describePluginDeclaration(const PluginManifest& manifest);
// The form a manifest id has to have. It names files and folders, so what comes from elsewhere is checked too.
bool validPluginId(std::wstring_view id);
PluginManifestResult parsePluginManifest(std::string_view json,const fs::path& folder);
PluginManifestResult loadPluginManifest(const fs::path& folder);
// One result for every folder directly under root, in name order. A second folder with the same id is refused.
std::vector<PluginManifestResult> discoverPlugins(const fs::path& root);
}
