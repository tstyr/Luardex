#pragma once
#include "plugins/plugin_host.h"
#include "tools/plugin_report.h"
#include "tools/plugin_script.h"

// Runs a plugin the way the application does (PluginProcess), and reports each step. Both return the exit code
// of the tool: 0, or 4 where something failed. smokePlugin() returns 2 for a quick action that is not declared.
namespace dx::tools {
struct SmokeOptions {
    std::wstring action,query,quickAction;
    bool expectChange{};
    bool show{}; // The report has the drawings, and what the plugin logged.
    fs::path data; // The folder the plugin is told to keep its files in; none when empty.
};
int smokePlugin(const PluginManifest& manifest,const SmokeOptions& options,Report& report);
int runPluginScript(const PluginManifest& manifest,const std::vector<ScriptStep>& steps,bool show,Report& report,
    const fs::path& folder={});
// The example that is sent for an event of pluginEventKinds(). Null for one that has none.
winrt::Windows::Data::Json::JsonObject samplePluginEvent(std::wstring_view event);
}
