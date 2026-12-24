// A panel that uses every part a view can have. It reads only the memory in use and keeps a counter.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include <windows.h>
#include <cmath>

namespace {
double rounded(double bytes, double unit) { return std::round(bytes / unit * 10) / 10; }
}

int main() {
    bool open = false, automatic = true;
    int count = 0, seconds = 2;
    std::wstring unit = L"gb";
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

        luardex::View view;
        auto card = view.card();
        auto head = card.row();
        head.icon(L'\uE950', {}, L"パソコン").text(L"システムの状態", L"title").spacer()
            .badge(automatic ? L"自動更新" : L"手動", automatic ? L"accent" : L"neutral");
        auto use = view.group(L"メモリ");
        use.number(rounded(used, size), suffix)
            .progress(total > 0 ? used / total : 0, L"使用率")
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
        else return;
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
