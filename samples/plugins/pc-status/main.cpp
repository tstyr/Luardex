// Free disk space, the power source and the network on one desktop widget. The host sends the power source and
// the network as events, so only the drives are read here: every 30 seconds, and only while the widget is on
// screen. Nothing is sent over the network.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include "status.h"
#include <windows.h>

namespace {
wchar_t systemDrive() {
    wchar_t folder[MAX_PATH]{};
    return GetSystemWindowsDirectoryW(folder, MAX_PATH) ? folder[0] : L'C';
}

// Built-in and external hard drives that have a letter. One that cannot be read, such as a locked one, is left out.
std::vector<Drive> readDrives() {
    std::vector<Drive> drives;
    const DWORD letters = GetLogicalDrives();
    for (int index = 0; index < 26; ++index) {
        if (!(letters & 1u << index)) continue;
        const wchar_t letter = static_cast<wchar_t>(L'A' + index);
        const wchar_t root[]{letter, L':', L'\\', 0};
        ULARGE_INTEGER available{}, total{};
        if (GetDriveTypeW(root) == DRIVE_FIXED && GetDiskFreeSpaceExW(root, &available, &total, nullptr))
            drives.push_back({letter, total.QuadPart, available.QuadPart});
    }
    return drives;
}

class Drives {
public:
    void show(bool visible) {
        if (visible == timer_.running()) return;
        if (visible) timer_.every(std::chrono::seconds(30), [this] { sample(); }, true);
        else timer_.stop();
    }
    std::optional<DriveSummary> summary() { // Empty until the first reading.
        const std::lock_guard lock(mutex_);
        return summary_;
    }

private:
    void sample() {
        auto next = summarize(readDrives(), system_);
        {
            const std::lock_guard lock(mutex_);
            if (summary_ == next) return; // It would look the same.
            summary_ = std::move(next);
        }
        luardex::invalidate();
    }
    const wchar_t system_ = systemDrive();
    std::mutex mutex_;
    std::optional<DriveSummary> summary_;
    luardex::Refresher timer_;
};

luardex::View draw(const std::optional<DriveSummary>& drives, const Power& power, const Network& network) {
    luardex::View view;
    auto disk = view.row();
    disk.icon(L'\uEDA2').text(L"ディスク", L"strong").spacer();
    if (!drives) disk.label(L"確認中");
    else if (drives->rows.empty()) disk.label(L"読み取れません");
    else if (!drives->warning.empty()) disk.badge(drives->warning, L"warning");
    else if (drives->others) disk.label(L"ほか " + std::to_wstring(drives->others) + L" 台");
    if (drives)
        for (const auto& row : drives->rows) {
            // Not as the bar's own label: the host adds the bar's percentage to that, and the share in use
            // beside the free space would read as the share that is free.
            view.label(row.text);
            view.progress(row.used);
        }

    auto supply = view.row();
    supply.icon(L'\uE945').text(L"電源", L"strong").spacer();
    if (powerLow(power)) supply.badge(powerText(power), L"warning");
    else supply.label(powerText(power));

    auto connection = view.row();
    connection.icon(L'\uE774').text(L"ネットワーク", L"strong").spacer().label(networkText(network));
    return view;
}
}

int main() {
    // A drive that is not ready must not bring up a dialog.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    bool shown = false;
    Power power;
    Network network;
    Drives drives;
    luardex::Plugin plugin;
    plugin.event = [&](std::wstring_view name, const luardex::JsonObject& data) {
        // Kept while hidden too: the host draws the widget again when it comes back.
        const auto keep = [&](auto& current, auto next) {
            if (current == next) return;
            current = std::move(next);
            if (shown) luardex::invalidate();
        };
        if (name == L"power.changed") {
            Power next{std::wstring(data.GetNamedString(L"source", L"unknown")), {}};
            if (data.HasKey(L"percent")) next.percent = static_cast<int>(data.GetNamedNumber(L"percent"));
            keep(power, std::move(next));
        } else if (name == L"network.changed") {
            keep(network, Network{std::wstring(data.GetNamedString(L"connectivity", L"unknown")),
                data.GetNamedBoolean(L"metered", false)});
        }
    };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        return draw(drives.summary(), power, network);
    };
    plugin.widgetState = [&](std::wstring_view, bool visible) {
        shown = visible;
        drives.show(visible);
    };
    return luardex::run(plugin);
}
