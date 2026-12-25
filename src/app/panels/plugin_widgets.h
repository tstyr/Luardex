// Display lookups shared by the widget windows and their arranging, so that both read a place the same way.
#pragma once
#include <windows.h>
#include <string>

namespace dx {
// The device interface path of a display, which stays the same when displays are renumbered.
std::wstring displayDevicePath(HMONITOR monitor);
// Where a widget saved for the display with that path is shown now.
struct WidgetDisplay {
    RECT work{};
    UINT dpi{};     // Of that display when it is not the primary one; 0 stands for the primary one.
    bool found{};   // False while the display is not connected: the widget is on the primary one meanwhile.
};
// An empty path is the primary display, whose work area is primaryWork.
WidgetDisplay widgetDisplay(const std::wstring& path,const RECT& primaryWork);
// A one-shot timer of a widget window or the arranging bar: the widgets are placed again a moment after the
// displays change, when the other windows and Explorer have heard of it too.
inline constexpr UINT_PTR deskPlacementTimer=0x5750;
inline constexpr UINT deskPlacementDelay=500; // ms
} // namespace dx
