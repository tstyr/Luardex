#pragma once
#include "core/common.h"

namespace dx {
enum class AppKind { application,settings,file,folder };
struct AppItem {
    std::wstring name, target;
    AppKind kind{AppKind::application};
    std::wstring group;
};
std::vector<AppItem> startMenuApps(std::vector<AppItem> apps);
std::vector<AppItem> installedApps();
bool launchTarget(const std::wstring& target);
HICON targetIcon(const std::wstring& target);
}
