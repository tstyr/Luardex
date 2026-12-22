#pragma once
// A scrolled area of the app that shows a view a plugin described. Parts that take input are real Windows
// controls, so that Tab, Space, the arrow keys and screen readers work as they do elsewhere; all of them are
// drawn by App::drawViewPart from the part and its state alone, which other surfaces can use without controls.
#include "core/common.h"
#include "plugins/plugin_view.h"

namespace dx {
struct ViewEvent {                    // What the user did with a part.
    std::wstring id;
    std::optional<double> number;     // slider
    std::optional<bool> on;           // toggle
    std::wstring item;                // list: the chosen row
};
struct ViewPartState { bool hover{},pressed{},focused{}; };

struct PluginViewPane {
    HWND window{};
    ViewNode root;
    ViewLayout layout;
    std::vector<HWND> controls;       // One per layout part; null where the pane paints the part itself.
    std::function<void(const ViewEvent&)> act;
    int scroll{};
    bool arranging{};
    bool contrast{};                  // The gallery of the debug menu previews the high contrast drawing.
};
} // namespace dx
