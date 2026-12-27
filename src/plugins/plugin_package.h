#pragma once
#include "plugins/plugin_manifest.h"
#include <functional>
#include <stop_token>

// A plugin as one file, and putting it into or taking it out of the plugin folder. Nothing here starts a
// plugin or turns one on.
namespace dx {
inline constexpr wchar_t pluginPackageExtension[]=L".luardex-plugin";

// Writes every file of a plugin folder into archive. The manifest has to load, and the names have to be
// ones a package can carry: ASCII, at most 4 folders deep, at most 64 files.
bool packPlugin(const fs::path& folder,const fs::path& archive,std::wstring& error);

enum class PluginChange { install, update, reinstall, downgrade };
// A package unpacked beside the plugin folder and checked against this host.
struct PluginPackage {
    PluginManifest manifest;       // Its folder and entry are in the unpacked copy.
    std::wstring sha256;           // Of the package file: which bytes these are, not who made them.
    std::wstring installedVersion; // Empty when the id is not installed.
    PluginChange change{};
    fs::path work;                 // Holds the unpacked copy until it is installed or discarded.
    fs::path target;               // The folder it goes to; empty when there is no plugin folder to compare with.
};
// Why a package was not opened, for a caller that tells these apart: the file itself, something this host
// cannot use, or a folder that cannot be made or is in the way. What fails while unpacking counts as the file.
enum class PluginOpenFailure { package, unsupported, storage };
// Unpacks archive into a new folder under staging. plugins is the plugin folder, or empty to only look at
// the package. staging has to be outside plugins and on the same volume. The folders an earlier call left
// there are removed, so only one package is open at a time. A stop request is seen before each file.
std::optional<PluginPackage> openPluginPackage(const fs::path& archive,const fs::path& plugins,
    const fs::path& staging,std::wstring& error,const PluginHostInfo& host=luardexPluginHost(),
    std::stop_token stop={},PluginOpenFailure* why=nullptr);
void discardPluginPackage(const PluginPackage& package);
// What the user is asked before the package is installed.
std::wstring describePluginPackage(const PluginPackage& package);

// Named points of install and uninstall, where a test makes a step fail. Programs pass none.
using PluginFault=std::function<void(const char* point)>;

// Puts an opened package in place. The plugin must not be running. The approval of its id is removed
// first, so that it runs only after the user turns it on again; its settings stay. On failure the
// installed folder is as it was.
// A folder that another reader has open for a moment is waited for, under a second for each move; a stop asked
// for through stop ends the wait, except for putting the old folder back. The same for uninstallPlugin.
bool installPluginPackage(const PluginPackage& package,const fs::path& profile,std::wstring& error,
    const PluginFault& fault={},std::stop_token stop={});
// For the next start after a program stopped while it was replacing a folder: a plugin that was moved aside
// under staging goes back to plugins/<id> when no folder holds that id. Returns the ids put back. Nothing is
// deleted unless it was put back.
std::vector<std::wstring> restorePluginPackages(const fs::path& plugins,const fs::path& staging);
// Removes the folder of the plugin with this id and its approval. Its settings stay.
bool uninstallPlugin(const fs::path& plugins,const fs::path& staging,const fs::path& profile,
    std::wstring_view id,std::wstring& error,std::stop_token stop={});
}
