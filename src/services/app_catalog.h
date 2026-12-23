#pragma once
#include "core/common.h"
#include <unordered_map>
#include <stop_token>

namespace dx {
// plugin: a candidate a plugin offered for the search. Its target is a key, not something to open.
enum class AppKind { application,settings,file,folder,plugin };
struct AppItem {
    std::wstring name, target;
    AppKind kind{AppKind::application};
    std::wstring group;
};
struct StartMenuShortcut {
    AppItem item;
    std::wstring appId;
};
struct StartMenuScan {
    std::vector<StartMenuShortcut> shortcuts;
    std::vector<AppItem> folders;
};
// Reading the Start menu and listing installed apps do not depend on each other, so they can run together.
StartMenuScan scanStartMenu(std::stop_token stop={});
std::vector<AppItem> startMenuApps(StartMenuScan scan,std::vector<AppItem> apps);
std::vector<AppItem> installedApps(std::stop_token stop={});
// The applications a folder tile shows as its icon, up to four, for every folder that holds one.
// most: how many apps of a folder stand for it in its small picture.
std::unordered_map<std::wstring,std::vector<std::wstring>> folderIconTargets(const std::vector<AppItem>& menu,size_t most=4);
// The name Windows shows for an AppUserModelID, such as "Apple Music". Without a Start menu entry, a file name
// loses its path and .exe, and any other ID is returned as it is.
std::wstring appName(const std::wstring& appId);
bool launchTarget(const std::wstring& target);
HICON targetIcon(const std::wstring& target);
}
