#pragma once
// Turns the "GPU Engine" performance counters into the figures to show. Windows reports one instance per
// process and engine, named like pid_10_luid_0x00000000_0x0000C5E3_phys_0_eng_3_engtype_3D. As Task Manager
// does, the processes of one engine are added up and the busiest engine stands for the whole.
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct EngineSample {
    std::wstring instance;
    double value{};
};

struct GpuLoad {
    double busiest{};                                   // 0 to 100.
    std::vector<std::pair<std::wstring, double>> types; // The busiest first, such as {L"3D", 12.5}.
};

inline GpuLoad gpuLoad(const std::vector<EngineSample>& samples) {
    constexpr std::wstring_view engine = L"luid_", type = L"_engtype_";
    std::map<std::pair<std::wstring, std::wstring>, double> engines; // {adapter and engine, type}.
    for (const auto& sample : samples) {
        if (!std::isfinite(sample.value) || sample.value < 0) continue;
        const auto from = sample.instance.find(engine), mark = sample.instance.find(type);
        if (from == std::wstring::npos || mark == std::wstring::npos || mark < from) continue;
        engines[{sample.instance.substr(from, mark - from), sample.instance.substr(mark + type.size())}] +=
            sample.value;
    }
    GpuLoad load;
    std::map<std::wstring, double> types;
    for (const auto& [key, percent] : engines) {
        const double capped = std::min(percent, 100.0);
        load.busiest = std::max(load.busiest, capped);
        auto& best = types[key.second];
        best = std::max(best, capped);
    }
    load.types.assign(types.begin(), types.end());
    std::stable_sort(load.types.begin(), load.types.end(),
        [](const auto& a, const auto& b) { return a.second > b.second; });
    return load;
}
