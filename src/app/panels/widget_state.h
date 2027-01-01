#pragma once
// What App keeps about the desktop widgets: those on screen, their stacks and the arranging. The types are in desk_widgets.h.
#include "app/panels/desk_widgets.h"
#include "plugins/plugin_manifest.h"
#include "plugins/widget_history.h"
#include "plugins/widget_place.h"
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dx {
// A picture of a built-in widget, in front of the other windows for a while. app/panels/widget_raise.cpp.
struct RaisedPicture { std::wstring id; HWND window{}; };
// The windows are closed by App, the last of them in App::closeDeskWidgets(), and not by this.
struct WidgetUi {
    std::vector<std::unique_ptr<DeskWidget>> deskWidgets;
    std::vector<std::unique_ptr<DeskWidget>> deskBehind; // Those of plugins behind another. They keep their last view for their return.
    std::optional<StackMembers> stacksShown;   // As updateWidgets() showed them; empty before its first time.
    std::wstring stackCycled;                  // Its marks are shown for a moment.
    int stackWheel{};                          // What is left of a notch.
    std::vector<std::unique_ptr<StackCover>> stackCovers;
    WidgetKey stackDrop;                       // What the dragged one would be put on, if it were let go now.
    // The installed manifests, read once and again when the plugins are reloaded or their choice changes.
    std::optional<std::vector<PluginManifestResult>> deskPlugins;
    HWND toolbar{};                            // Set while arranging.
    HWND panel{};                              // The looks and the numbers of the selected widget. app/panels/widget_panel.cpp.
    std::vector<WidgetDraft> draft;
    std::vector<AddableWidget> offers;         // As the panel lists them.
    size_t selected{};                         // The one the keys move.
    WidgetHistory history;                     // Undo and redo, kept only while arranging.
    WidgetPlaces dragBefore;                   // The places when the drag began.
    std::vector<HWND> guides;                  // Thin windows that show what the arranged widget lines up with.
    int panelPage{};                           // The tab of the panel that was used last.
    // Where a widget can go, by the path its place is saved with: the display of the bar first, which has none.
    std::vector<std::pair<std::wstring,std::wstring>> screens; // And their names, while the panel is open.
    std::wstring home;                         // The path of the first, which a place may have been saved with, too.
    std::vector<HWND> namedCovers;             // Windows the log has named for hiding a widget.
    std::vector<std::unique_ptr<DeskFonts>> deskFonts;
    WidgetDisplayChange displayChange;         // Set while a new placement for other displays is on its way.
    WidgetField field;
    HWND backdrop{};                           // Set while the widgets are in front of the other windows.
    HWND beforeRaise{};                        // The window that had the keyboard until then.
    ULONGLONG raisedAt{};
    std::vector<RaisedPicture> raised;
    bool keyAsked{},keyHeld{};                 // The key for it: wanted, and got from Windows.
};
} // namespace dx
