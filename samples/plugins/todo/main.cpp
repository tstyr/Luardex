// Two to-do lists, on the desktop and in a panel: add, mark as done, reorder, remove, and hide what is done. Each
// change is saved at once; nothing runs between, and nothing is logged.
#include "todo.h"

int main() {
    const kept::Apartment apartment; // For the flush() after run().
    todo::Todo lists({}); // Its folder is set below, before anything asks for a drawing.

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) {
        lists.keepIn(kept::place(host.dataFolder, kept::programPath(), L"io.github.luardex.todo",
            {L"list.json", L"list2.json"}));
    };
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"やること", L"todo");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return lists.panel(); };
    plugin.widget = [&](std::wstring_view id, const luardex::JsonObject&) {
        // A host without "widget-size" does not start this (plugin.json); the declared size stands in all the same.
        return lists.widget(id, luardex::widgetSize().value_or(luardex::Size{252, 332}));
    };
    plugin.input = [&](const luardex::Input& input) {
        if (lists.use(input)) luardex::invalidate();
    };
    const int result = luardex::run(plugin);
    lists.flush(); // What could not be saved earlier.
    return result;
}
