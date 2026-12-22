// A desktop clock. It wakes once a minute, or once a second with seconds shown, and only while it is on screen.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include <windows.h>

namespace {
std::wstring two(int value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); }

bool flag(const luardex::JsonObject& settings, const wchar_t* key, bool otherwise) {
    if (!settings.HasKey(L"values")) return otherwise;
    return settings.GetNamedObject(L"values").GetNamedBoolean(key, otherwise);
}
}

int main() {
    bool shown = false, seconds = false;
    luardex::Refresher clock;
    const auto tick = [&] {
        clock.start([fine = seconds] {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            const int wait = fine ? 1000 - now.wMilliseconds : 60000 - now.wSecond * 1000 - now.wMilliseconds;
            return std::chrono::milliseconds(wait + 20);
        });
    };

    luardex::Plugin plugin;
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject& settings) {
        const bool wanted = flag(settings, L"seconds", false);
        if (wanted != seconds) {
            seconds = wanted;
            if (shown) tick();
        }
        SYSTEMTIME now{};
        GetLocalTime(&now);
        const bool day = flag(settings, L"hour24", true);
        const int hour = day ? now.wHour : (now.wHour % 12 ? now.wHour % 12 : 12);
        auto text = two(hour) + L":" + two(now.wMinute);
        if (seconds) text += L":" + two(now.wSecond);
        luardex::View view;
        auto line = view.row();
        line.text(text, L"title");
        if (!day) line.label(now.wHour < 12 ? L"午前" : L"午後");
        if (flag(settings, L"date", true)) {
            wchar_t date[64]{};
            if (GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &now, nullptr, date, 64, nullptr))
                view.label(date);
        }
        return view;
    };
    plugin.widgetState = [&](std::wstring_view, bool visible) {
        shown = visible;
        if (visible) tick();
        else clock.stop();
    };
    return luardex::run(plugin);
}
