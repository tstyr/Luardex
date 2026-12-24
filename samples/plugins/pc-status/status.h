#pragma once
// What the widget says about the drives, the power source and the network, kept apart from Windows and the SDK
// so that it can be checked on its own.
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct Drive {
    wchar_t letter{};
    unsigned long long total{}, free{}; // Bytes.
};

// Rounded to what can be seen, so that two readings that look the same are equal.
struct DriveRow {
    std::wstring text;
    double used{}; // 0 to 1, in hundredths.
    bool operator==(const DriveRow&) const = default;
};
struct DriveSummary {
    std::vector<DriveRow> rows;
    size_t others{};      // Drives without a row.
    std::wstring warning; // Names the fullest drive once less than a tenth of it is free.
    bool operator==(const DriveSummary&) const = default;
};

// In the units File Explorer uses: 1 GB is 1024 MB.
inline std::wstring sizeText(unsigned long long bytes) {
    constexpr double gigabyte = 1024.0 * 1024 * 1024;
    const double size = static_cast<double>(bytes) / gigabyte;
    const auto tenths = [](double value) {
        const auto count = std::llround(value * 10);
        auto text = std::to_wstring(count / 10);
        if (count % 10) text += L"." + std::to_wstring(count % 10);
        return text;
    };
    if (size >= 999.5) return tenths(size / 1024) + L" TB";
    if (size >= 9.95) return std::to_wstring(std::llround(size)) + L" GB";
    return tenths(size) + L" GB";
}

inline double freeShare(const Drive& drive) {
    return std::min(1.0, static_cast<double>(drive.free) / static_cast<double>(drive.total));
}

// Two rows at most, so that they fit the widget: the drive Windows is on, and of the others the fullest one.
inline DriveSummary summarize(std::vector<Drive> drives, wchar_t system) {
    std::erase_if(drives, [](const Drive& drive) { return !drive.total; });
    std::stable_sort(drives.begin(), drives.end(), [&](const Drive& left, const Drive& right) {
        if ((left.letter == system) != (right.letter == system)) return left.letter == system;
        return freeShare(left) < freeShare(right);
    });
    DriveSummary result;
    const Drive* fullest = nullptr;
    for (const auto& drive : drives) {
        if (!fullest || freeShare(drive) < freeShare(*fullest)) fullest = &drive;
        if (result.rows.size() == 2) {
            ++result.others;
            continue;
        }
        result.rows.push_back({std::wstring(1, drive.letter) + L": 空き " + sizeText(drive.free) + L" / " +
            sizeText(drive.total), std::round((1 - freeShare(drive)) * 100) / 100});
    }
    if (fullest && freeShare(*fullest) < 0.1)
        result.warning = std::wstring(1, fullest->letter) + L": 残り 10% 未満";
    return result;
}

// As in the "power.changed" event. It does not tell whether a battery is charging, so neither does this.
struct Power {
    std::wstring source;        // "ac", "battery" or "unknown"; empty until the host has said.
    std::optional<int> percent; // Not there without a battery.
    bool operator==(const Power&) const = default;
};
inline std::wstring powerText(const Power& power) {
    if (power.source.empty()) return L"確認中";
    const auto charge = power.percent ? std::to_wstring(*power.percent) + L"%" : std::wstring();
    if (power.source == L"ac") return charge.empty() ? L"電源に接続" : L"電源に接続・" + charge;
    if (power.source == L"battery") return charge.empty() ? L"バッテリー" : L"バッテリー " + charge;
    return charge.empty() ? L"不明" : charge;
}
inline bool powerLow(const Power& power) {
    return power.source == L"battery" && power.percent && *power.percent <= 20;
}

// As in the "network.changed" event. Kept short: a longer text would push the heading beside it onto two lines.
struct Network {
    std::wstring connectivity; // Empty until the host has said.
    bool metered{};
    bool operator==(const Network&) const = default;
};
inline std::wstring networkText(const Network& network) {
    if (network.connectivity.empty()) return L"確認中";
    if (network.connectivity == L"none") return L"未接続";
    if (network.connectivity == L"local") return L"インターネットなし";
    std::wstring text = L"不明";
    if (network.connectivity == L"internet") text = L"接続済み";
    else if (network.connectivity == L"constrained") text = L"制限あり";
    return network.metered ? text + L"・従量制" : text;
}
