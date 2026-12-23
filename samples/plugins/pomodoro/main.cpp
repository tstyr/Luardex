// A Pomodoro timer on the top bar, in a panel and as a desktop widget, with its own settings. Nothing runs
// while the timer is stopped. While it runs, the top bar is redrawn once a minute, and once a second only
// while the panel or the widget is on screen.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include "pomodoro.h"

namespace {
std::wstring two(long long value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); }

// Rounded up, so that "0" appears only when the phase is over.
long long seconds(Pomodoro::Span span) { return (span.count() + 999) / 1000; }
}

int main() {
    Pomodoro timer;
    bool widget = false, panel = false;
    luardex::Refresher ticking;
    // Wakes at the next change of what is shown: each second with the panel or widget, else each minute.
    const auto schedule = [&] {
        if (!timer.running()) {
            ticking.stop();
            return;
        }
        ticking.start([end = timer.end(), step = std::chrono::milliseconds(widget || panel ? 1000 : 60000)] {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Pomodoro::Clock::now());
            if (left.count() <= 0) return std::chrono::milliseconds(1000);
            const auto part = left % step;
            return (part.count() ? part : step) + std::chrono::milliseconds(20);
        });
    };
    // A phase that ended while nothing was drawn is noticed here.
    const auto settle = [&] {
        if (timer.advance(Pomodoro::Clock::now())) schedule();
    };
    const auto draw = [&] {
        settle();
        const auto left = seconds(timer.left(Pomodoro::Clock::now()));
        const auto total = seconds(timer.length());
        luardex::View view;
        auto head = view.row();
        head.text(timer.resting() ? L"休憩" : L"作業", L"strong").spacer()
            .badge(timer.running() ? L"実行中" : L"停止中", timer.running() ? L"accent" : L"neutral");
        view.text(two(left / 60) + L":" + two(left % 60), L"title");
        view.progress(total > 0 && left <= total ? static_cast<double>(total - left) / total : 0);
        auto buttons = view.row();
        buttons.button(L"toggle", timer.running() ? L"一時停止" : L"開始").button(L"reset", L"最初から")
            .button(L"skip", L"次へ");
        view.label(L"終えた作業 " + std::to_wstring(timer.finished()) + L" 回");
        return view;
    };

    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        settle();
        std::wstring label = timer.resting() ? L"休憩" : L"作業";
        if (timer.running())
            label += L" " + std::to_wstring((seconds(timer.left(Pomodoro::Clock::now())) + 59) / 60) + L"分";
        luardex::Items items;
        items.panelButton(L"open", label, L"timer");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return draw(); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) { return draw(); };
    plugin.panelState = [&](std::wstring_view, bool open) {
        panel = open;
        schedule();
    };
    plugin.widgetState = [&](std::wstring_view, bool shown) {
        widget = shown;
        schedule();
    };
    plugin.input = [&](const luardex::Input& input) {
        settle();
        const auto now = Pomodoro::Clock::now();
        if (input.id == L"toggle") timer.running() ? timer.pause(now) : timer.start(now);
        else if (input.id == L"reset") timer.reset();
        else if (input.id == L"skip") timer.skip();
        else return;
        schedule();
        luardex::invalidate();
    };
    // Run by the host without opening the panel. A host without quick actions never calls this.
    plugin.quickAction = [&](std::wstring_view id) {
        settle();
        const auto now = Pomodoro::Clock::now();
        std::wstring done;
        if (id == L"toggle") {
            const bool was = timer.running();
            was ? timer.pause(now) : timer.start(now);
            done = was ? L"一時停止しました" : L"開始しました";
        } else if (id == L"reset") {
            timer.reset();
            done = L"最初に戻しました";
        } else return luardex::ActionResult{false, L"この操作はありません"};
        schedule();
        luardex::invalidate();
        return luardex::ActionResult{true, done};
    };
    // The settings the user saved for this plugin, sent before the first render and after each change.
    plugin.event = [&](std::wstring_view name, const luardex::JsonObject& data) {
        if (name != luardex::settingsChanged || !data.HasKey(L"values")) return;
        const auto values = data.GetNamedObject(L"values");
        timer.lengths(std::chrono::minutes(static_cast<int>(values.GetNamedNumber(L"work", 25))),
            std::chrono::minutes(static_cast<int>(values.GetNamedNumber(L"rest", 5))));
    };
    return luardex::run(plugin);
}
