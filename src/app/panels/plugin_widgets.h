// What the files of the desktop widgets share: display lookups, so that the windows and their arranging read a place the same
// way, the declaration of a widget and the timers.
#pragma once
#include "plugins/plugin_manifest.h"
#include <windows.h>
#include <string>
#include <vector>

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
// Null unless exactly one installed plugin has this id and declares this widget.
const PluginWidget* declaredWidget(const std::vector<PluginManifestResult>& found,const std::wstring& plugin,
    const std::wstring& widget);
// A one-shot timer of a widget window or the arranging bar: the widgets are placed again a moment after the
// displays change, when the other windows and Explorer have heard of it too.
inline constexpr UINT_PTR deskPlacementTimer=0x5750;
inline constexpr UINT deskPlacementDelay=500; // ms
inline constexpr UINT_PTR stackMarkTimer=0x5751; // Also one-shot: the marks of a stack go.
} // namespace dx
