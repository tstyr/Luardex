// A panel that uses every part a view can have. It reads only the memory in use and the date, and keeps a counter and
// one note while it runs.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include <windows.h>
#include <chrono>
#include <cmath>

namespace {
double rounded(double bytes, double unit) { return std::round(bytes / unit * 10) / 10; }

// This month in columns from Sunday, with today marked.
std::vector<luardex::Cell> month() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    const std::chrono::year_month_day today{std::chrono::year(now.wYear), std::chrono::month(now.wMonth), std::chrono::day(now.wDay)};
    const std::chrono::weekday first{std::chrono::sys_days(today.year() / today.month() / 1)};
    const auto last = static_cast<unsigned>(std::chrono::year_month_day_last(today.year() / today.month() / std::chrono::last).day());
    std::vector<luardex::Cell> cells;
    for (const auto* name : {L"日", L"月", L"火", L"水", L"木", L"金", L"土"}) cells.push_back({name, {}, true});
    cells.resize(cells.size() + first.c_encoding()); // Empty days before the first.
    for (unsigned day = 1; day <= last; ++day)
        cells.push_back({std::to_wstring(day), day == now.wDay ? L"accent" : L"", day == now.wDay});
    return cells;
}
}

int main() {
    bool open = false, automatic = true;
    int count = 0, seconds = 2;
    std::wstring unit = L"gb", note;
    std::vector<double> history; // The share of the memory in use each time the panel was drawn, the oldest first.
    luardex::Refresher refresher; // Asks for a redraw now and then, and only while the panel is open.
    const auto schedule = [&] {
        if (open && automatic) refresher.every(std::chrono::seconds(seconds));
        else refresher.stop();
    };

    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"状態", L"status");
        return items;
    };
    plugin.panel = [&](std::wstring_view) {
        MEMORYSTATUSEX memory{sizeof(memory)};
        GlobalMemoryStatusEx(&memory);
        const double total = static_cast<double>(memory.ullTotalPhys);
        const double used = total - static_cast<double>(memory.ullAvailPhys);
        const double size = unit == L"gb" ? 1024.0 * 1024 * 1024 : 1024.0 * 1024;
        const auto suffix = unit == L"gb" ? L"GB" : L"MB";

        const double share = total > 0 ? used / total : 0;
        if (history.size() >= 60) history.erase(history.begin());
        history.push_back(share);
        if (history.size() == 1) history.push_back(share); // A line needs two points.

        luardex::View view;
        auto card = view.card();
        auto head = card.row();
        head.icon(L'\uE950', {}, L"パソコン").text(L"システムの状態", L"title").spacer()
            .badge(automatic ? L"自動更新" : L"手動", automatic ? L"accent" : L"neutral");
        auto use = view.group(L"メモリ");
        use.number(rounded(used, size), suffix)
            .progress(share, L"使用率")
            .chart(history, L"使用率の推移")
            .label(L"合計 " + std::to_wstring(static_cast<long long>(std::llround(rounded(total, size)))) + L" " + suffix);
        view.separator();
        auto counter = view.column();
        auto buttons = counter.row();
        buttons.button(L"minus", L"減らす", 0, count == 0).number(count, L"回").button(L"plus", L"増やす");
        view.toggle(L"auto", L"自動更新", automatic)
            .slider(L"seconds", L"更新の間隔（秒）", seconds, 1, 10, 1, !automatic)
            .list(L"unit", L"表示の単位", {{L"gb", L"ギガバイト", L"GB"}, {L"mb", L"メガバイト", L"MB"}}, unit)
            .spacer(4)
            .button(L"reset", L"カウンターを 0 に戻す", L'\uE777', count == 0);
        // The host draws the art of what plays; this plugin learns nothing about it.
        view.row().image(L"media.artwork", 48, L"再生中の曲の画像").text(note.empty() ? L"メモはありません" : note);
        view.field(L"note", L"メモ", {}, L"入力して Enter") // Drawn empty again: the note is shown above.
            .grid(7, month());
        return view;
    };
    // The plugin is told when its panel opens and closes; this is where periodic work starts and stops.
    plugin.panelState = [&](std::wstring_view, bool now) {
        open = now;
        schedule();
    };
    plugin.input = [&](const luardex::Input& input) {
        if (input.id == L"plus") ++count;
        else if (input.id == L"minus" && count > 0) --count;
        else if (input.id == L"reset") count = 0;
        else if (input.id == L"auto" && input.on) { automatic = *input.on; schedule(); }
        else if (input.id == L"seconds" && input.number) { seconds = static_cast<int>(*input.number); schedule(); }
        else if (input.id == L"unit" && !input.item.empty()) unit = input.item;
        else if (input.id == L"note" && input.text && input.committed) note = *input.text;
        else return;
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
