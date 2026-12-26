// Processor and memory use, as a desktop widget and as a panel under a top bar button. Windows is read every
// two seconds, and only while one of the two is on screen. The last 60 readings are drawn as a line; what each
// size shows is in view.h.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include "usage.h"
#include "view.h"
#include <windows.h>

namespace {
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
    usageview::Reading reading() {
        const std::lock_guard lock(mutex_);
        return reading_;
    }

private:
    void sample() {
        std::optional<double> share;
        const auto now = times();
        if (previous_) share = cpuUsage(*previous_, now);
        previous_ = now;
        double used = 0, total = 0; // Gigabytes.
        MEMORYSTATUSEX memory{sizeof(memory)};
        if (GlobalMemoryStatusEx(&memory)) {
            constexpr double gigabyte = 1024.0 * 1024 * 1024;
            total = static_cast<double>(memory.ullTotalPhys) / gigabyte;
            used = total - static_cast<double>(memory.ullAvailPhys) / gigabyte;
        }
        {
            const std::lock_guard lock(mutex_);
            reading_.take(share, used, total);
        }
        luardex::invalidate();
    }
    std::mutex mutex_;
    usageview::Reading reading_;
    std::optional<CpuTimes> previous_; // Used by the timer thread only.
    luardex::Refresher timer_;
};
}

int main() {
    bool widget = false, panel = false, charts = false;
    Monitor monitor;
    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) { charts = host.has(L"view-chart"); };
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"CPU", L"usage");
        return items;
    };
    // The panel is as wide as the host makes it and scrolls, so it shows everything.
    plugin.panel = [&](std::wstring_view) { return usageview::draw(monitor.reading(), {320, 300}, charts); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        const auto room = luardex::widgetSize().value_or(luardex::Size{232, 100}); // The declared size.
        return usageview::draw(monitor.reading(), room, charts);
    };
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
