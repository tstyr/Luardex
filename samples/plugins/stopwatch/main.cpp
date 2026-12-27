#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include "stopwatch.h"

namespace {
using stopwatch::Stopwatch;

luardex::View draw(const Stopwatch& timer, Stopwatch::Time now, luardex::Size room) {
    const std::wstring toggle = timer.running() ? L"停止" : timer.hasRun() ? L"再開" : L"開始";
    luardex::View view;
    constexpr int gap = 8, titleHeight = 29, buttonHeight = 34, labelHeight = 18;
    int used = titleHeight + gap + buttonHeight;
    if (room.height < used) {
        view.button(L"toggle", toggle + L" " + stopwatch::timeText(timer.elapsed(now)));
        return view;
    }

    view.text(stopwatch::timeText(timer.elapsed(now), timer.hasRun() && !timer.running()), L"title");
    auto buttons = view.row();
    buttons.button(L"toggle", toggle);
    const auto lapControls = [&](luardex::View& row) {
        row.button(L"lap", L"ラップ", 0, !timer.running());
        row.button(L"reset", L"リセット", 0, !timer.hasRun());
    };
    if (room.width >= 244) {
        lapControls(buttons);
    } else if (room.width >= 184 && room.height >= used + gap + buttonHeight) {
        auto more = view.row();
        lapControls(more);
        used += gap + buttonHeight;
    }

    if (room.width >= 160) {
        for (const auto& lap : timer.laps()) {
            if (used + gap + labelHeight > room.height) break;
            view.label(L"ラップ " + std::to_wstring(lap.number) + L"  " + stopwatch::timeText(lap.split, true));
            used += gap + labelHeight;
        }
    }
    return view;
}
}

int main() {
    Stopwatch timer;
    bool panelVisible = false, widgetVisible = false;
    luardex::Refresher repaint;
    const auto schedule = [&] {
        if (timer.running() && (panelVisible || widgetVisible)) {
            if (!repaint.running()) repaint.every(std::chrono::seconds(1));
        } else {
            repaint.stop();
        }
    };

    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"ストップウォッチ", L"stopwatch");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return draw(timer, Stopwatch::Clock::now(), {328, 320}); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        return draw(timer, Stopwatch::Clock::now(), luardex::widgetSize().value_or(luardex::Size{260, 202}));
    };
    plugin.panelState = [&](std::wstring_view, bool visible) {
        panelVisible = visible;
        schedule();
    };
    plugin.widgetState = [&](std::wstring_view, bool visible) {
        widgetVisible = visible;
        schedule();
    };
    plugin.input = [&](const luardex::Input& input) {
        const auto now = Stopwatch::Clock::now();
        if (input.id == L"toggle") {
            if (timer.running()) timer.pause(now);
            else timer.start(now);
        } else if (input.id == L"lap") {
            if (!timer.recordLap(now)) return;
        } else if (input.id == L"reset") {
            timer.reset();
        } else {
            return;
        }
        schedule();
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
