#pragma once
// What several of the Dock's files need: whether a window still belongs to an app, and the files of the apps.
#include "core/common.h"
#include "services/system_data.h"
#include <string>
#include <string_view>

namespace dx {
// A menu can outlive one of its windows. A recycled HWND alone is not enough to act on another app.
inline bool matchesDockWindow(HWND window,const std::wstring& exe) {
    return IsWindowVisible(window)&&equal(processPath(window),exe);
}

struct FileStamp {
    bool valid{}, exists{};
    ULONGLONG writeTime{}, fileSize{};
};

bool isLocalFixedPath(std::wstring_view path);
FileStamp readLocalFileStamp(const std::wstring& path);
std::wstring dockAppName(const std::wstring& path);
std::wstring resolveMissingVersionedPin(const std::wstring& pin);
} // namespace dx
