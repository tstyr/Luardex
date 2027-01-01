#pragma once
// What the windows of the debug menu keep. App owns one; the windows are closed by App::closeDebugWindows().
#include "app/debug/debug_cell.h"
#include "app/panels/plugin_view_pane.h"
#include "core/common.h"
#include <string>
#include <vector>

namespace dx {

struct DebugUi {
    // The animation window (app/debug/animation_window.cpp).
    HWND animation{};
    int replayKind{-1},replayStep{},lastReplay{-1};
    bool loop{};
    std::wstring replayNote;
    // The component window (app/debug/components_window.cpp).
    HWND components{};
    int category{},componentsScroll{};
    bool contrast{};
    std::vector<DebugCell> cells;
    // The plugin part window (app/debug/plugin_view_window.cpp).
    HWND views{};
    PluginViewPane viewPane;
    bool viewContrast{};
    double viewLevel{40},viewSeconds{15};
    bool viewOn{true};
    std::wstring viewChosen{L"notes"},viewNote,viewTyped;
    // The appearance editor (app/debug/appearance_window.cpp).
    HWND appearance{};
    bool editLight{};
    bool fontsPending{};
};

} // namespace dx
