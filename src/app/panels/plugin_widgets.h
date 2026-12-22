// Display lookups shared by the widget windows and their arranging, so that both read a place the same way.
#pragma once
#include <windows.h>
#include <string>

namespace dx {
// The device interface path of a display, which stays the same when displays are renumbered.
std::wstring displayDevicePath(HMONITOR monitor);
// The work area of the display with that path, or fallback when the path is empty or the display is gone.
RECT widgetWork(const std::wstring& path,const RECT& fallback);
} // namespace dx
