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
    const std::function<void()> redraw = [] { luardex::invalidate(); };
    Screen panel(search, act, redraw), widget(search, act, redraw);
    // A widget is drawn once a second at most, except right after it was used. A search that has just begun is not
    // drawn, so that a quick answer is; this says that one is still under way when it takes longer.
    luardex::Refresher late;

    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"ファイル検索", L"search");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return panel.draw(); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        if (!widget.searching()) late.stop();
        // A host without "widget-size" is not started (plugin.json); the declared size stands in all the same.
        return widget.draw(luardex::widgetSize().value_or(luardex::Size{292, 332}));
    };
    plugin.widgetState = [&](std::wstring_view, bool shown) {
        if (!shown) late.stop();
    };
    plugin.input = [&](const luardex::Input& input) {
        const bool onWidget = !input.widget.empty();
        const Redraw redrawn = (onWidget ? widget : panel).use(input);
        if (redrawn == Redraw::none) return;
        if (onWidget && redrawn == Redraw::later) {
            late.every(std::chrono::seconds(1));
            return;
        }
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
