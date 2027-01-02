#pragma once
// What the desktop widgets of App are made of: their windows, stacks, drafts while they are arranged, fonts and open field.
#include "core/common.h"
#include "desktop/widget_stack_group.h"
#include "plugins/plugin_manager.h"
#include "plugins/plugin_typing.h"
#include "plugins/plugin_view.h"
#include "services/config.h"
#include <memory>
#include <utility>

namespace dx {
// A widget of a plugin on the desktop. app/panels/plugin_widgets.cpp.
struct DeskWidget {
    std::wstring plugin,widget,name;       // Without a plugin: stands in for the built-in widget of this id.
    bool builtIn() const { return plugin.empty(); }
    HWND window{};
    std::shared_ptr<const ViewNode> shown; // What view was copied from.
    ViewNode view;                         // Shows the user's input until the plugin draws again.
    ViewLayout layout;                     // Points into view.
    std::wstring message;                  // Shown instead of the view: loading, or why it stopped.
    std::wstring hover,pressed;            // Ids of the parts under the pointer and being pressed.
    ViewDrafts drafts;                     // Typed in its fields and not entered yet.
    std::wstring wanted;                   // The field pressed last, until openWidgetFieldLater arrives.
    uint64_t generation{},sent{},reflected{}; // The process, the last input given it and the one drawn.
    bool moving{},sizing{};                // Being dragged while the widgets are arranged.
    POINT dragFrom{};                      // Where the drag began, on screen.
    RECT dragBox{};                        // Where the window was then.
    UINT dragScale{};                      // And the scale it was drawn at.
    bool dragged{};                        // The pointer has moved since.
    UINT dpi{};                            // Of its display when that is another than the primary one; else 0.
    UINT placedDpi{};                      // Of the display it was last placed on, the primary one included.
    RECT placedWork{};                     // That display's work area then, which its place is counted from.
    PluginWidgetRequest request;           // What the plugin is asked for while the widget can be seen.
    bool undeclared{};                     // Placed while no declaration of it could be read.
    bool hidden{};                         // It cannot be: nothing is asked for.
    HWND coveredBy{};                      // While hidden: the window that is why; null for the desktop as a whole.
    HWND seenUnder{};                      // The window it was taken to be behind when the pointer reached it.
    std::wstring stackId;                  // The stack it is in front of, and
    WidgetStackInfo stack;                 // which of how many it is there.
    bool over{};                           // The pointer is on it: the marks of the stack are shown.
    bool shielded{};                       // The privacy shield hides what it shows, as syncWidgetShield() left it.
};
struct StackMember {
    std::wstring plugin,widget;            // As in DeskWidget.
    std::wstring stackId;
    int stackOrder{};
    bool stackActive{true};
    bool operator==(const StackMember&) const=default;
};
using StackMembers=std::vector<StackMember>;
using WidgetKey=std::pair<std::wstring,std::wstring>; // The plugin, if any, and the widget.
// The built-in widgets let the pointer through to the desktop. One in front of a stack, or a media widget with
// active transport buttons, has a clear window over it for the wheel, the marks, and clicks on its controls.
struct StackCover {
    std::wstring stackId;
    std::wstring widgetId;
    HWND window{};
    RECT box{};
    UINT dpi{};
    WidgetStackInfo stack;
    bool over{};
    bool marked{};                         // As it was drawn.
    bool media{},mediaActive{};
    WidgetSize mediaSize{};
    bool mediaCover{};
    int hoveredButton{};
    ULONGLONG retry{};
};
// The places being tried out. The settings keep the old ones until they are confirmed.
struct WidgetDraft : PluginWidgetPlacement {
    bool automatic{};                  // Of a built-in one, as these.
    int corner{};
    BuiltInWidget kind{};
    std::wstring size;                 // Its name, as in the settings. So is the style, which those of plugins have too.
    int opacity{94};
    bool kept{};                       // It is in the settings, and not only tried out.
    bool shownThere{};                 // And whether it was shown there.
    bool mediaLeftAlign{};
    bool mediaShowAlbum{};
    bool mediaCover{};
    WidgetLook look() const { return widgetStyleNamed(style); }
    WidgetSize sized() const { return widgetSizeNamed(size); }
    bool operator==(const WidgetDraft&) const=default;
};
struct AddableWidget { std::wstring plugin,widget,name; };
// Widgets on displays of another scale are measured and drawn with that scale. app/panels/widget_view.cpp.
struct DeskFonts {                     // The fonts of one such scale, made like those of the primary display.
    static constexpr size_t count=12;
    UINT scale{};
    std::array<LOGFONTW,count> from{}; // The primary display's, to tell when they have changed.
    std::array<HFONT,count> fonts{};
    DeskFonts()=default;
    DeskFonts(const DeskFonts&)=delete;
    DeskFonts& operator=(const DeskFonts&)=delete;
    ~DeskFonts(){for(const auto handle:fonts)if(handle)DeleteObject(handle);}
};
// The window over a field of a widget is open while the user types in it; a panel has the controls in its view.
// app/panels/plugin_field.cpp.
struct WidgetField {
    HWND window{},edit{};
    DeskWidget* widget{};                  // Its window closes this one before it goes.
    std::wstring id;
    HWND previous{};                       // The window that had the keyboard before.
    std::wstring opened;                   // What the field held then, for Esc.
    LiveTyping live;                       // What the plugin has not been told of a live field.
    HFONT font{};                          // Of the control alone, so that none it still uses is deleted.
    bool typed{};
    bool filling{};                        // The text is being set by the app and not typed.
};
// The answer of App::widgetFieldPlace().
struct WidgetFieldPlace { RECT face{},line{}; int radius{}; LOGFONTW font{}; };
} // namespace dx
