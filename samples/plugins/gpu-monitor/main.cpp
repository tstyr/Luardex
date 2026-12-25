// GPU use and dedicated video memory from the Windows performance counters, as a desktop widget and as a
// panel under a top bar button. The counters are open only while one of the two is on screen, and are read on
// the timer thread because the first reading can take longer than a reply may.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include "engines.h"
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

namespace {
struct Reading {
    bool waiting = true, failed = false;
    GpuLoad load;
    double memory{}; // Bytes of dedicated video memory in use, on all adapters.
};

// The instances of one counter with their values. Empty when there is nothing to read.
std::vector<EngineSample> values(PDH_HCOUNTER counter) {
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr) !=
        static_cast<PDH_STATUS>(PDH_MORE_DATA)) return {};
    std::vector<unsigned char> buffer(bytes);
    const auto items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, items) !=
        ERROR_SUCCESS) return {};
    std::vector<EngineSample> found;
    for (DWORD index = 0; index < count; ++index) {
        const auto status = items[index].FmtValue.CStatus;
        if (status == PDH_CSTATUS_VALID_DATA || status == PDH_CSTATUS_NEW_DATA)
            found.push_back({items[index].szName, items[index].FmtValue.doubleValue});
    }
    return found;
}

class Monitor {
public:
    void show(bool visible) {
        if (visible == timer_.running()) return;
        if (!visible) {
            timer_.stop();
            return;
        }
        timer_.every(std::chrono::seconds(2), [this] { sample(); }, true, [this] { close(); });
    }
    Reading reading() {
        const std::lock_guard lock(mutex_);
        return reading_;
    }

private:
    void close() {
        // The last figures stay until new ones are read: a widget that a window hid comes back in a moment.
        if (query_) PdhCloseQuery(query_);
        query_ = nullptr;
    }
    bool open() {
        if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS) {
            query_ = nullptr;
            return false;
        }
        // The English names work on every display language.
        if (PdhAddEnglishCounterW(query_, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engines_) != ERROR_SUCCESS) {
            PdhCloseQuery(query_);
            query_ = nullptr;
            return false;
        }
        if (PdhAddEnglishCounterW(query_, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &memory_) != ERROR_SUCCESS)
            memory_ = nullptr;
        PdhCollectQueryData(query_); // Utilization is a rate, so the first figure needs a second reading.
        return true;
    }
    void sample() {
        Reading next;
        if (!query_) {
            next.failed = !open();
            next.waiting = !next.failed;
        } else if (PdhCollectQueryData(query_) != ERROR_SUCCESS) {
            next.waiting = false;
            next.failed = true;
        } else {
            const auto found = values(engines_);
            next.waiting = false;
            next.failed = found.empty();
            next.load = gpuLoad(found);
            if (memory_)
                for (const auto& adapter : values(memory_)) next.memory += adapter.value;
        }
        {
            const std::lock_guard lock(mutex_);
            if (next.waiting && !reading_.waiting) return; // Counters opened again have no figure yet.
            reading_ = next;
        }
        luardex::invalidate();
    }
    std::mutex mutex_;
    Reading reading_;
    PDH_HQUERY query_{}; // Used by the timer thread only.
    PDH_HCOUNTER engines_{}, memory_{};
    luardex::Refresher timer_;
};

luardex::View draw(const Reading& reading) {
    luardex::View view;
    auto head = view.row();
    head.icon(L'\uE7F4', {}, L"画面").text(L"GPU", L"strong").spacer();
    if (reading.waiting) {
        head.label(L"計測中");
        return view;
    }
    if (reading.failed) {
        view.label(L"この PC では GPU の使用量を読み取れません");
        return view;
    }
    const double busiest = std::round(reading.load.busiest);
    head.number(busiest, L"%");
    view.progress(busiest / 100);
    // The three busiest kinds of engine, with the names Windows gives them.
    for (size_t index = 0; index < reading.load.types.size() && index < 3; ++index) {
        const auto& [name, percent] = reading.load.types[index];
        auto line = view.row();
        line.label(name.empty() ? L"その他" : name.substr(0, 32)).spacer().number(std::round(percent), L"%");
    }
    if (reading.memory > 0)
        view.label(L"専用メモリ " + std::to_wstring(std::lround(reading.memory / (1024.0 * 1024))) + L" MB");
    return view;
}
}

int main() {
    bool widget = false, panel = false;
    Monitor monitor;
    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"GPU", L"gpu");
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
    const int code = luardex::run(plugin);
    // Opening the counters cannot be interrupted, and it can take longer than the host waits for a plugin to
    // end. There is nothing to save, so the process ends without waiting for the timer thread.
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
    return code;
}
