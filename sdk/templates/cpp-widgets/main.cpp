// Three desktop widgets in one process: a clock, the memory in use and a counter. Periodic work runs only
// while a widget that needs it is on screen, so hidden widgets cost nothing.
#include "luardex_data.h"
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include <windows.h>
#include <cmath>
#include <fstream>

namespace {
std::wstring two(int value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); }
// The counter stops here. A view refuses a number beyond a billion, and a file can say anything.
constexpr int countLimit = 1000000;
}

int main() {
    int count = 0;
    bool clockShown = false, seconds = false;
    luardex::Refresher clock, system;
    // Once a second with seconds shown, otherwise at the next full minute.
    const auto tick = [&] {
        clock.start([fine = seconds] {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            const int wait = fine ? 1000 - now.wMilliseconds : 60000 - now.wSecond * 1000 - now.wMilliseconds;
            return std::chrono::milliseconds(wait + 20);
        });
    };

    // The count outlives the process: it is kept in the folder that the host gives this plugin, and only while the
    // plugin runs where it gives none. Read and write your own files there.
    std::filesystem::path kept;
    const auto keep = [&] {
        if (kept.empty()) return;
        std::error_code error;
        std::filesystem::create_directories(kept.parent_path(), error); // The host does not make it.
        const auto draft = std::filesystem::path(kept) += L".new"; // Ending half way leaves the old file.
        std::ofstream file(draft);
        file << count;
        file.close();
        if (file) std::filesystem::rename(draft, kept, error); // Replaces the old one.
        if (!file || error) luardex::log(L"The count could not be saved."); // The path names the user: do not log it.
    };

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) {
        if (host.dataFolder.empty()) return;
        kept = host.dataFolder / L"count.txt";
        std::ifstream file(kept);
        if (int saved = 0; file >> saved && saved >= 0 && saved <= countLimit) count = saved;
    };
    plugin.widget = [&](std::wstring_view widget, const luardex::JsonObject& settings) {
        luardex::View view;
        if (widget == L"clock") {
            const luardex::Settings chosen(settings); // Those of this widget, as the user set them.
            const bool wanted = chosen.flag(L"seconds");
            if (wanted != seconds) {
                seconds = wanted;
                if (clockShown) tick();
            }
            SYSTEMTIME now{};
            GetLocalTime(&now);
            auto text = two(now.wHour) + L":" + two(now.wMinute);
            if (seconds) text += L":" + two(now.wSecond);
            view.text(text, L"title");
            if (chosen.flag(L"date", true)) {
                wchar_t date[64]{};
                GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &now, nullptr, date, 64, nullptr);
                view.label(date);
            }
        } else if (widget == L"system") {
            MEMORYSTATUSEX memory{sizeof(memory)};
            GlobalMemoryStatusEx(&memory);
            constexpr double gigabyte = 1024.0 * 1024 * 1024;
            const double total = static_cast<double>(memory.ullTotalPhys) / gigabyte;
            const double used = total - static_cast<double>(memory.ullAvailPhys) / gigabyte;
            const auto up = GetTickCount64() / 60000;
            auto head = view.row();
            head.icon(L'\uE950', {}, L"パソコン").text(L"システム").spacer().badge(L"自動更新");
            // Rounded to what can be seen: a view equal to the last one is not drawn again.
            view.progress(total > 0 ? std::round(used / total * 100) / 100 : 0,
                L"メモリ " + std::to_wstring(static_cast<int>(std::lround(used))) + L" / " +
                std::to_wstring(static_cast<int>(std::lround(total))) + L" GB");
            // Placed low, it keeps what matters. A host that tells no size gets all of it.
            if (const auto room = luardex::widgetSize(); !room || room->height >= 96)
                view.label(L"起動してから " + std::to_wstring(up / 60) + L" 時間 " + std::to_wstring(up % 60) + L" 分");
        } else if (widget == L"counter") {
            auto buttons = view.row();
            buttons.button(L"minus", L"減らす", 0, count == 0).number(count, L"回").button(L"plus", L"増やす", 0, count == countLimit);
            view.button(L"reset", L"0 に戻す", 0, count == 0);
        }
        return view;
    };
    plugin.widgetState = [&](std::wstring_view widget, bool shown) {
        if (widget == L"clock") {
            clockShown = shown;
            if (shown) tick();
            else clock.stop();
        } else if (widget == L"system") {
            if (shown) system.every(std::chrono::seconds(5));
            else system.stop();
        }
    };
    plugin.input = [&](const luardex::Input& input) {
        if (input.id == L"plus" && count < countLimit) ++count;
        else if (input.id == L"minus" && count > 0) --count;
        else if (input.id == L"reset") count = 0;
        else return;
        keep();
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
