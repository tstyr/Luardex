#pragma once
#include "core/common.h"
#include <optional>

// "LuardexPluginTool new": a plugin of one's own from a template of the SDK.
namespace dx::tools {
struct ScaffoldRequest {
    fs::path templates;  // sdk/templates
    std::wstring kind;   // The folder of the template: "cpp-widgets".
    fs::path out;        // Must not exist, or be empty.
    std::wstring id;
    std::wstring name;   // Empty: made from the id.
};
struct Scaffold {
    std::wstring program,name;
    size_t files{};
};
// The names of the templates that are there.
std::vector<std::wstring> pluginTemplates(const fs::path& templates);
// "io.github.someone.my-clock": "MyClock". The name of the program, its CMake target and its file.
std::wstring programName(std::wstring_view id);
// Copies the template and gives the copy its id, name and program. Either the whole folder is there afterwards, or
// nothing is and `error` says why.
std::optional<Scaffold> createPlugin(const ScaffoldRequest& request,std::wstring& error);
}
