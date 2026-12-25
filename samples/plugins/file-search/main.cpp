// Finds files and folders by a part of their name, with Everything where it runs and with Windows Search
// otherwise. Nothing is searched until something is typed, and nothing runs afterwards. What is typed and what is
// found stays in memory only: it is not logged, and not written to a setting or a file.
#include "everything_client.h"
#include "luardex_refresher.h"
#include "open.h"
#include "screen.h"
#include "windows_search.h"

namespace {
// Both run on threads of their own that may outlive main(), so neither uses anything of it.
Answer search(const std::vector<std::wstring>& words, HANDLE cancel) {
    return choose(askEverything(words, cancel), [&] { return askWindowsSearch(words, cancel); });
}
bool act(bool open, const std::wstring& path) {
    // Gone since it was found: said here, so that Explorer does not bring up its own dialog.
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    return open ? openItem(path) : showInFolder(path);
}
}

int main() {
    // A drive that is not ready must not bring up a dialog.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    luardex::Refresher late; // Runs only while a search of the widget is waited for.
    const std::function<void()> redraw = [] { luardex::invalidate(); };
    Screens screens(search, act, redraw, {redraw, [&late] { late.every(std::chrono::seconds(1)); },
        [&late] { late.stop(); }});

    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"ファイル検索", L"search");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return screens.panel(); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        // A host without "widget-size" does not start this (plugin.json); the declared size stands in all the same.
        return screens.widget(luardex::widgetSize().value_or(luardex::Size{292, 332}));
    };
    plugin.widgetState = [&](std::wstring_view, bool shown) { screens.widgetShown(shown); };
    plugin.input = [&](const luardex::Input& input) { screens.use(input); };
    return luardex::run(plugin);
}
