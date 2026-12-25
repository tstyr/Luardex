// Processor and memory use, as a desktop widget and as a panel under a top bar button. Windows is read every
// two seconds, and only while one of the two is on screen.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include "usage.h"
#include <windows.h>
#include <cmath>

namespace {
struct Reading {
    std::optional<double> cpu;
    double used{}, total{}; // Gigabytes.
};

CpuTimes times() {
    const auto value = [](const FILETIME& time) {
        return static_cast<unsigned long long>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
    };
    FILETIME idle{}, kernel{}, user{};
    if (!GetSystemTimes(&idle, &kernel, &user)) return {};
    return {value(idle), value(kernel), value(user)};
}

class Monitor {
public:
    void show(bool visible) {
        if (visible == timer_.running()) return;
        if (!visible) {
            timer_.stop();
            return;
        }
        // The second reading comes sooner, so that a figure appears quickly.
        timer_.start([first = true]() mutable {
            const bool soon = std::exchange(first, false);
            return std::chrono::milliseconds(soon ? 500 : 2000);
        }, [this] { sample(); }, true, [this] {
            // A share is not taken over the time in between. The last figures stay until new ones are read: a
            // widget that a window hid comes back in a moment.
            previous_.reset();
        });
    }
    Reading reading() {
        const std::lock_guard lock(mutex_);
        return reading_;
    }

private:
    void sample() {
        Reading next;
        const auto now = times();
        if (previous_) next.cpu = cpuUsage(*previous_, now);
        previous_ = now;
        MEMORYSTATUSEX memory{sizeof(memory)};
        if (GlobalMemoryStatusEx(&memory)) {
            constexpr double gigabyte = 1024.0 * 1024 * 1024;
            next.total = static_cast<double>(memory.ullTotalPhys) / gigabyte;
            next.used = next.total - static_cast<double>(memory.ullAvailPhys) / gigabyte;
        }
        {
            const std::lock_guard lock(mutex_);
            if (!next.cpu) next.cpu = reading_.cpu; // The first reading after a pause has no share yet.
            reading_ = next;
        }
        luardex::invalidate();
    }
    std::mutex mutex_;
    Reading reading_;
    std::optional<CpuTimes> previous_; // Used by the timer thread only.
    luardex::Refresher timer_;
};

// Rounded to what can be seen: a view equal to the last one is not drawn again.
luardex::View draw(const Reading& reading) {
    luardex::View view;
    auto processor = view.row();
    processor.icon(L'\uE950', {}, L"プロセッサ").text(L"CPU", L"strong").spacer();
    if (reading.cpu) processor.number(std::round(*reading.cpu * 100), L"%");
    else processor.label(L"計測中");
    view.progress(reading.cpu ? std::round(*reading.cpu * 100) / 100 : 0);
    if (reading.total > 0) {
        view.progress(std::round(reading.used / reading.total * 100) / 100,
            L"メモリ " + std::to_wstring(std::lround(reading.used)) + L" / " +
            std::to_wstring(std::lround(reading.total)) + L" GB");
    }
    return view;
}
}

int main() {
    bool widget = false, panel = false;
    Monitor monitor;
    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"CPU", L"usage");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return draw(monitor.reading()); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) { return draw(monitor.reading()); };
    plugin.panelState = [&](std::wstring_view, bool open) {
        panel = open;
        monitor.show(panel || widget);
    };
    plugin.widgetState = [&](std::wstring_view, bool shown) {
        widget = shown;
        monitor.show(panel || widget);
    };
    return luardex::run(plugin);
}
