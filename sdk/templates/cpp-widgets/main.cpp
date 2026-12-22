// Three desktop widgets in one process: a clock, the memory in use and a counter. Periodic work runs only
// while a widget that needs it is on screen, so hidden widgets cost nothing.
#include "luardex_plugin.h"
#include <windows.h>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace {
// Asks for a redraw at the times next() names.
class Refresher {
public:
    void start(std::function<std::chrono::milliseconds()> next) {
        stop();
        thread_ = std::jthread([next = std::move(next)](std::stop_token stop) {
            winrt::init_apartment();
            std::mutex mutex;
            std::condition_variable_any wake;
            std::unique_lock lock(mutex);
            for (;;) {
                wake.wait_for(lock, stop, next(), [] { return false; });
                if (stop.stop_requested()) return;
                luardex::invalidate();
            }
        });
    }
    void stop() { thread_ = {}; } // Asks the thread to end and waits for it.

private:
    std::jthread thread_;
};

std::wstring two(int value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); }

bool flag(const luardex::JsonObject& settings, const wchar_t* key, bool otherwise) {
    if (!settings.HasKey(L"values")) return otherwise;
    return settings.GetNamedObject(L"values").GetNamedBoolean(key, otherwise);
}
}

int main() {
    int count = 0;
    bool clockShown = false, seconds = false;
    Refresher clock, system;
    // Once a second with seconds shown, otherwise at the next full minute.
    const auto tick = [&] {
        clock.start([fine = seconds] {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            const int wait = fine ? 1000 - now.wMilliseconds : 60000 - now.wSecond * 1000 - now.wMilliseconds;
            return std::chrono::milliseconds(wait + 20);
        });
    };

    luardex::Plugin plugin;
    plugin.widget = [&](std::wstring_view widget, const luardex::JsonObject& settings) {
        luardex::View view;
        if (widget == L"clock") {
            const bool wanted = flag(settings, L"seconds", false);
            if (wanted != seconds) {
                seconds = wanted;
                if (clockShown) tick();
            }
            SYSTEMTIME now{};
            GetLocalTime(&now);
            auto text = two(now.wHour) + L":" + two(now.wMinute);
            if (seconds) text += L":" + two(now.wSecond);
            view.text(text, L"title");
            if (flag(settings, L"date", true)) {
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
            view.label(L"起動してから " + std::to_wstring(up / 60) + L" 時間 " + std::to_wstring(up % 60) + L" 分");
        } else if (widget == L"counter") {
            auto buttons = view.row();
            buttons.button(L"minus", L"減らす", 0, count == 0).number(count, L"回").button(L"plus", L"増やす");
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
            if (shown) system.start([] { return std::chrono::milliseconds(5000); });
            else system.stop();
        }
    };
    plugin.input = [&](const luardex::Input& input) {
        if (input.id == L"plus") ++count;
        else if (input.id == L"minus" && count > 0) --count;
        else if (input.id == L"reset") count = 0;
        else return;
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
