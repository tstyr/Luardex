// The stars, open issues and pull requests, newest release and checks of main of one public repository, from the
// public API without a token. Nothing is asked until a repository is set, and nothing runs while neither the panel
// nor the widget is on screen. The name of the repository and the answers are not logged.
#include "http.h"
#include "luardex_data.h"
#include "view.h"
#include "watch.h"
#include <cstdlib>
#include <ctime>

int main() {
    const auto monitor = std::make_shared<gh::Monitor>(
        kept::dataFolder(kept::programPath(), L"io.github.luardex.github"), gh::request,
        [] { return static_cast<long long>(_time64(nullptr)); }, [] { luardex::invalidate(); });
    gh::Watch watch(monitor);

    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"GitHub", L"repo");
        return items;
    };
    // The panel scrolls, so everything has its place in it.
    plugin.panel = [&](std::wstring_view) { return gh::draw(monitor->shown(), {332, 100000}); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        // A host without "widget-size" does not start this (plugin.json); the declared size stands in all the same.
        return gh::draw(monitor->shown(), luardex::widgetSize().value_or(luardex::Size{252, 172}));
    };
    plugin.panelState = [&](std::wstring_view, bool open) { watch.panel(open); };
    plugin.widgetState = [&](std::wstring_view, bool shown) { watch.widget(shown); };
    // The host draws again after the settings, so there is nothing to ask it for here.
    plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) {
        if (monitor->choose(values.text(L"repo"))) watch.repoChanged();
    }});
    const int result = luardex::run(plugin);
    // A request may still be under way. Its thread uses what is here, so the process ends without tearing it down.
    std::quick_exit(result);
}
