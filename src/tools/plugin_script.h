#pragma once
#include "plugins/plugin_manifest.h"

// The script of "LuardexPluginTool test": what is done with a plugin, and what it must show. docs/plugin-development.md
// describes it for authors.
namespace dx::tools {
struct ScriptStep {
    enum class Kind { topbar,press,panel,closePanel,widget,hideWidget,use,settings,event,search,activate,quickAction,wait };
    Kind kind{};
    std::wstring name;                 // The step as the script writes it: "topbar", "press"...
    std::wstring id;                   // Of the button, part, panel, widget, result or quick action; the event.
    std::wstring surface;              // use: the panel or widget that has the part.
    bool onWidget{};                   // use: surface is a widget.
    std::wstring query;                // search
    winrt::Windows::Data::Json::JsonObject data{nullptr}; // settings: the values. event: its data.
    std::optional<double> number;      // use: slider
    std::optional<bool> on;            // use: toggle
    std::wstring item;                 // use: the row of a list
    std::optional<SIZE> size;          // widget: it is placed at this size, in DIP.
    std::wstring style;                // widget: the user picked this look.
    std::optional<std::wstring> text;  // use: all that a field holds
    bool committed{true};              // use: Enter is pressed; otherwise the typing in a live field pauses
    std::vector<std::wstring> contains,lacks; // Looked for in the text of the drawing (plugin_drawing.h).
    bool changes{};                    // The drawing differs from the one before, of the same surface.
    bool redraw{};                     // The plugin asks to be drawn again,
    DWORD within{};                    // in this many milliseconds.
    bool succeeds{true};               // quickAction
    DWORD ms{};                        // wait: 0 with redraw, which ends it
};
inline constexpr size_t scriptBytes=256*1024,scriptSteps=200;
inline constexpr DWORD scriptWait=500,scriptLongest=10000;

// What "do" can be. sdk/schemas/script.schema.json lists the same.
std::vector<std::wstring_view> scriptStepNames();
// Nothing is run before the whole script has been read: a key or a name that is not known is refused with the
// number of its step, so that a slip of the pen is not taken for a check that passed.
std::optional<std::vector<ScriptStep>> parsePluginScript(std::string_view bytes,const PluginManifest& manifest,std::wstring& error);
}
