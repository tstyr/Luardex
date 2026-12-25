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
    std::optional<std::wstring> text; // field: all of it
    bool committed{};                 // field: Enter was pressed; otherwise the typing in a live one paused
};
struct ViewPartState { bool hover{},pressed{},focused{}; };

struct PluginViewPane {
    HWND window{};
    ViewNode root;
    ViewLayout layout;
    std::vector<HWND> controls;       // One per layout part; null where the pane paints the part itself.
    std::function<void(const ViewEvent&)> act;
    int scroll{};
    ViewDrafts drafts;                // Typed in its fields and not entered yet.
    std::wstring typing;              // The live field whose text goes to the plugin once typing pauses.
    bool filling{};                   // The text of a field is being set by the app and not typed.
    bool arranging{};
    bool contrast{};                  // The gallery of the debug menu previews the high contrast drawing.
};
} // namespace dx
