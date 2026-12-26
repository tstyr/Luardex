// Two memo sheets, on the desktop and in a panel. What is typed is saved at each pause and at Enter; nothing runs
// between, and nothing is logged.
#include "notes.h"

int main() {
    const kept::Apartment apartment; // For the flush() after run().
    notes::Notes memo({}); // Its folder is set below, before anything asks for a drawing.

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) {
        memo.keepIn(kept::place(host.dataFolder, kept::programPath(), L"io.github.luardex.notes",
            {L"note.json", L"note2.json"}));
    };
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"メモ", L"notes");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return memo.panel(); };
    plugin.widget = [&](std::wstring_view id, const luardex::JsonObject&) {
        // A host without "widget-size" does not start this (plugin.json); the declared size stands in all the same.
        return memo.widget(id, luardex::widgetSize().value_or(luardex::Size{252, 248}));
    };
    // Saved here, before the next message is read, so that an end of the plugin finds nothing left to save.
    plugin.input = [&](const luardex::Input& input) {
        if (memo.use(input)) luardex::invalidate();
    };
    const int result = luardex::run(plugin);
    memo.flush(); // What could not be saved earlier.
    return result;
}
