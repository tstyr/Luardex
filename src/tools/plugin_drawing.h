#pragma once
#include "plugins/plugin_view.h"

// What a plugin has drawn, as text: one line for each part, and what a part holds two spaces further in. This is
// what the tool shows, and what "contains" and "lacks" in a script are looked for in.
namespace dx::tools {
std::wstring describeDrawing(const std::vector<PluginItem>& items);
std::wstring describeDrawing(const ViewNode& view);
std::wstring describeDrawing(const std::vector<PluginSearchResult>& results);
}
