#pragma once
// What the page of the plugins in the settings lists, and what is open, typed and got on it.
#include "core/common.h"
#include "plugins/plugin_gallery.h"
#include "plugins/plugin_values.h"
#include "plugins/plugin_view.h"
#include <optional>
#include <utility>

namespace dx {
struct PluginPageUi {
    std::vector<std::wstring> rows; // Ids listed on the plugin page, in the order of their toggles.
    std::vector<bool> rowListed; // Beside rows: a folder gave the manifest when the page was made.
    std::wstring editId;
    std::wstring detailId;                     // The listed plugin whose information and preview are open.
    std::vector<std::wstring> permissionRows;  // Its permissions, in the order of their toggles.
    std::optional<ViewNode> sample;            // Its preview, once read.
    HWND sampleWindow{};                       // Where that is drawn. It takes no input.
    std::wstring editWidget; // Empty while editing the settings of the plugin itself.
    std::vector<std::pair<std::wstring,std::wstring>> widgetRows; // Plugin and widget of each listed one.
    std::optional<PluginSettings> editDefinition;
    std::wstring filter; // Narrows the plugin page to matching names and ids.
    // What stands in its box once something was typed there: it need not be applied yet, and the page can be built
    // again, as after a question, before it is.
    std::optional<std::wstring> filterDraft;
    // Of App::packageWork.
    std::wstring packageWorkNote; // What it is doing, on the plugin page; empty when nothing.
    std::wstring packageChanging; // The plugin whose folder it is replacing or removing.
    PluginGalleryState gallery;
    bool stale{}; // The plugin page still lists the files from before.
};
} // namespace dx
