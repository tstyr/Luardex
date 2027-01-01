#pragma once
#include "core/common.h"
#include "luardex_version.h"
#include "plugins/plugin_values.h"
#include <span>
#include <stop_token>

// plugin.json, the description of one plugin folder. Reading it starts nothing.
namespace dx {
inline constexpr int pluginApiVersion=luardex::wire::apiVersion; // Unstable: may change without keeping old plugins working.
inline constexpr size_t pluginManifestBytes=64*1024;

// An event that a plugin receives when its manifest asks for the permission. One line for each: the manifest
// is checked against it, the confirmation says what is told, and LuardexPluginTool sends an example. A new one
// also needs its name and a reader in the SDK (luardex_plugin.h, luardex_data.h), the schema and the table in
// docs/plugin-protocol.md; the test plugin-authoring compares them with this list.
struct PluginPermissionWords { std::wstring_view name,detail; };
struct PluginEventKind {
    std::wstring_view permission,event;
    std::wstring_view told; // For the user who is asked to approve it.
    PluginPermissionWords english; // For the English interface.
};
std::span<const PluginEventKind> pluginEventKinds();

// What Config::pluginStops holds: a permission of one plugin whose information the user stopped.
std::wstring pluginStopKey(std::wstring_view plugin,std::wstring_view permission);
// The permissions of this plugin among them.
std::vector<std::wstring> pluginStoppedPermissions(const std::vector<std::wstring>& stops,std::wstring_view plugin);
// What a permission hands to a plugin, as a name and, for under it, the details.
struct PluginPermissionText { std::wstring name,detail; };
PluginPermissionText describePluginPermission(std::wstring_view permission,bool english=false);

// A desktop widget a manifest declares. The size is what it starts out with, in DIP.
// Sizes and looks a widget offers for the user to pick from while arranging. A size is only a shortcut; a look is told
// to the plugin, which draws the widget accordingly.
struct PluginWidgetSize { std::wstring name; int width{},height{}; };
struct PluginWidgetStyle { std::wstring id,name; };
inline constexpr size_t pluginWidgetChoices=4; // Of each.
struct PluginWidget {
    std::wstring id,name;
    int width{},height{};
    std::optional<PluginSettings> settings; // Values are kept for each placed widget.
    std::vector<PluginWidgetSize> sizes{};
    std::vector<PluginWidgetStyle> styles{};
    // The look to draw: the one that was picked while it is still offered, otherwise the first. Empty without any.
    std::wstring styled(std::wstring_view picked) const {
        for(const auto& each:styles)if(each.id==picked)return each.id;
        return styles.empty()?std::wstring{}:styles.front().id;
    }
};
inline constexpr size_t pluginWidgetLimit=4; // For one plugin.
inline constexpr int widgetMinWidth=120,widgetMaxWidth=480,widgetMinHeight=48,widgetMaxHeight=480;

// A command the plugin offers without drawing anything: the host shows the label and names the id back.
inline constexpr size_t pluginQuickActionMax=4;
struct PluginQuickActionDeclaration {
    std::wstring id,label,description;
    std::wstring written; // The label as plugin.json has it, only where it is shown otherwise: an approval records that.
    wchar_t glyph{}; // Of the Windows icon fonts; 0 when none.
};
struct PluginManifest {
    std::wstring id,name,version;
    std::wstring minHostVersion;           // Empty when the manifest asks for none.
    std::vector<std::wstring> needs;       // "requires": feature names the plugin cannot do without.
    fs::path folder;                       // Canonical plugin folder.
    fs::path entry;                        // Canonical path of the program inside it.
    std::vector<std::wstring> contributes; // "topbar", "widget", "panel", "search"
    std::vector<std::wstring> permissions; // Those of pluginEventKinds() and "launcher:query".
    std::optional<PluginSettings> settings;
    std::vector<PluginWidget> widgets;     // Empty unless contributes has "widget".
    std::vector<PluginQuickActionDeclaration> quickActions;
    std::wstring preview;                  // "preview" as JSON text, not yet checked (parsePluginPreview).
    // The names, labels and descriptions above are as they are shown: without the symbols plugin_text.h refuses.
    // What was wrong with the first of them, or empty. Adding or making such a plugin is refused.
    std::wstring textProblem;
    // Only quick actions are offered, so nothing has to run until one is used.
    bool onDemand() const { return !quickActions.empty()&&!offers(L"topbar")&&!offers(L"search")&&widgets.empty(); }
    const PluginWidget* widget(std::wstring_view id) const;
    bool has(std::wstring_view permission) const;
    bool offers(std::wstring_view target) const;
};
struct PluginManifestResult {
    std::optional<PluginManifest> manifest;
    std::wstring error; // Empty when manifest is set.
    fs::path folder;
};
// True where no manifest with this id is given, so that a saved place of its widget has nothing to ask with: its
// folder is gone, its plugin.json cannot be read, or two folders claim the id, which discoverPlugins then gives to
// neither. A plugin that is there without that widget is not that.
inline bool pluginNotFound(const std::vector<PluginManifestResult>& found,std::wstring_view id) {
    for(const auto& entry:found)if(entry.manifest&&entry.manifest->id==id)return false;
    return true;
}
// What a host tells each plugin at initialize, and what a manifest's requirements are checked against.
struct PluginHostInfo {
    std::wstring version;              // The app's file version, four numbers.
    std::vector<std::wstring> features;
};
// This build of Luardex. A feature is listed only once the application really provides it.
inline PluginHostInfo luardexPluginHost() { return {LUARDEX_VERSION_NUMBERS_WIDE,{L"topbar",L"theme",L"settings",L"panel",L"native-ui",L"widget",L"search",L"media-events",L"window-events",L"quick-actions",L"power-events",L"display-events",L"network-events",L"app-events",
    L"view-image",L"view-field",L"view-grid",L"view-chart",L"widget-size",L"events-weather",L"data-folder",
    L"view-slider-value",L"view-row-height",L"widget-style",L"topbar-button-glyph"}}; }
// Empty when the host meets what the manifest asks for; otherwise why not, in words for the user.
std::wstring pluginUnmetRequirement(const PluginManifest& manifest,const PluginHostInfo& host=luardexPluginHost());
// The names "contributes" can hold in a plugin.json this build reads.
std::span<const std::wstring_view> pluginContributions();
// Whether the host has a use for the plugin: a top bar item, widgets it can put on screen, candidates for the
// launcher search or quick actions.
bool pluginRunnable(const PluginManifest& manifest,const PluginHostInfo& host=luardexPluginHost());
// What the manifest declares, in the words the user is asked to approve. An approval records the same.
std::wstring describePluginDeclaration(const PluginManifest& manifest);
// Two or more dot-separated parts of a-z, 0-9 and inner hyphens. Only such an id names a folder or a file.
bool validPluginId(std::wstring_view id);
// Where a plugin may keep files of its own: <profile>\plugin-data\<id>, which an update or the removal of the plugin
// leaves. It is told to the plugin at initialize ("data-folder"), and the plugin makes it when it first writes.
// Empty without a profile or a valid id, and where either of the two parts is a junction or a link, which could lead
// anywhere. It keeps no plugin out of other folders: a plugin runs with the rights of the user.
fs::path pluginDataFolder(const fs::path& profile,std::wstring_view id);
PluginManifestResult parsePluginManifest(std::string_view json,const fs::path& folder);
PluginManifestResult loadPluginManifest(const fs::path& folder);
// In name order. All folders sharing an id are refused. Cancellation or an incomplete
// directory listing returns no candidates: a partial list cannot establish uniqueness.
std::vector<PluginManifestResult> discoverPlugins(const fs::path& root,std::stop_token stop={});
}
