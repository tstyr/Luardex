// Per-plugin measurement: the counting itself, what the manager reports of running plugins, stopping one
// without turning it off, and the cap on a runaway one. Arguments: the test plugin and a scratch folder.
#include "plugins/plugin_manager.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace dx;

namespace {
void require(bool value, const char* message) {
    if (value) return;
    std::fprintf(stderr, "plugin metrics: %s\n", message);
    std::exit(1);
}

void checkCounting() {
    PluginTimings timings;
    require(!timings.count() && !timings.average() && !timings.percentile95(), "nothing measured yet");
    timings.add(10);
    require(timings.average() == 10 && timings.percentile95() == 10, "one value");
    for (uint32_t i = 1; i <= 200; ++i) timings.add(i);
    // Only the newest 64 are kept: 137 to 200, and the 61st of them in order is the 95th percentile.
    require(timings.count() == PluginTimings::kept && timings.average() == 168 && timings.percentile95() == 197,
        "the newest values");

    PluginLoadWatch load;
    for (int i = 1; i < PluginLoadWatch::lasting; ++i) require(!load.sample(100, 0), "a short burst is work");
    require(load.sample(100, 0) && load.sample(100, 0), "load that lasts");
    require(!load.sample(1, 0) && !load.sample(100, 0), "it ends with a quiet sample");
    for (int i = 1; i < PluginLoadWatch::lasting; ++i) load.sample(0, 100);
    require(load.sample(0, 100), "asking to be redrawn without end counts too");

    require(PluginLoadWatch::threshold(25, 8) == 50 && PluginLoadWatch::threshold(0, 1) == 50,
        "half a processor where the cap leaves room, or there is none");
    require(PluginLoadWatch::threshold(25, 2) == 35 && PluginLoadWatch::threshold(25, 1) == 17.5,
        "most of the share where the share is small");
    PluginLoadWatch capped(PluginLoadWatch::threshold(25, 1));
    for (int i = 1; i < PluginLoadWatch::lasting; ++i) capped.sample(24, 0);
    require(capped.sample(24, 0), "a plugin held at its cap on one processor is busy");

    PluginUsage usage;
    require(describePluginUsage(usage).starts_with(L"実行していません\n"), "a stopped plugin");
    usage.running = true;
    require(describePluginUsage(usage).starts_with(L"計測中\n"), "before the first sample");
    usage.cpuPercent = 12.34;
    usage.memory = 5 * 1024 * 1024 + 512 * 1024;
    usage.uptimeMs = 125000;
    usage.averageMicroseconds = 1500;
    usage.p95Microseconds = 20000;
    usage.messages = 42;
    usage.starts = 2;
    usage.timeouts = 1;
    require(describePluginUsage(usage) == L"CPU 12.3%（1 コア比） · メモリ 5.5 MB · 稼働 2 分\n"
        L"応答 1.5 / P95 20.0 ms · 通信 42 · 起動 2 · 時間切れ 1 · エラー 0", "the figures");
    require(describePluginUsage(usage, true) == L"CPU 12.3% (of one core) · Memory 5.5 MB · Up 2 min\n"
        L"Response 1.5 / P95 20.0 ms · Messages 42 · Starts 2 · Timeouts 1 · Errors 0", "the figures in English");
    usage.p95Microseconds = 0;
    require(describePluginUsage(usage).find(L"応答 未計測") != std::wstring::npos, "nothing asked yet");
    usage.busy = true;
    require(describePluginUsage(usage).starts_with(L"高負荷 · CPU"), "load is said first");
}

PluginManifest make(const fs::path& testPlugin, const fs::path& root, const std::string& id, const char* mode) {
    const auto folder = root / id;
    fs::create_directories(folder);
    fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
    std::ofstream(folder / "mode.txt") << mode;
    std::ofstream(folder / "plugin.json") << "{\"manifestVersion\":1,\"apiVersion\":0,\"name\":\"" << id <<
        "\",\"version\":\"1.0.0\",\"id\":\"" << id << "\",\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\"]}";
    const auto loaded = loadPluginManifest(folder);
    require(loaded.manifest.has_value(), "the fixture manifest");
    return *loaded.manifest;
}

PluginLimits limits() {
    PluginLimits value;
    value.startMs = 8000; // The busy fixture slows the others down.
    value.requestMs = 3000;
    value.stopMs = 300;
    value.restart = false; // The hung one is to stay failed; plugin-recovery checks the restarts.
    return value;
}

template <typename Ready>
bool within(DWORD ms, Ready ready) {
    const auto due = GetTickCount64() + ms;
    while (!ready()) {
        if (GetTickCount64() > due) return false;
        Sleep(50);
    }
    return true;
}

PluginUsage usageOf(const PluginManager& manager, const std::wstring& id) {
    for (const auto& usage : manager.usage())
        if (usage.id == id) return usage;
    return {};
}
PluginStatus statusOf(const PluginManager& manager, const std::wstring& id) {
    for (const auto& status : manager.status())
        if (status.id == id) return status;
    return {};
}

// However often a plugin asks, the top bar draws it at most every 250 ms, and the asking itself is noticed.
void checkStorm(const fs::path& root) {
    std::atomic<int> renders{0};
    PluginManager manager(root, [] {}, limits(), [&](const std::wstring&, const std::wstring& line) {
        if (line == L"render") ++renders;
    });
    const std::wstring storm = L"test.metrics.storm";
    manager.setEnabled({storm});
    require(within(15000, [&] { return statusOf(manager, storm).state == PluginState::running && renders > 0; }),
        "the asking fixture is drawn");
    const int before = renders;
    const auto from = GetTickCount64();
    Sleep(3000);
    const int drawn = renders - before;
    const auto most = static_cast<int>((GetTickCount64() - from) / 250) + 2;
    std::printf("plugin metrics: drawn %d times in three seconds of asking, at most %d allowed\n", drawn, most);
    require(drawn >= 2 && drawn <= most, "redraws are held to the interval");
    manager.setMonitoring(true);
    const bool noticed = within(30000, [&] { return usageOf(manager, storm).busy; });
    if (!noticed) std::printf("plugin metrics: the asking fixture: %ls\n", statusOf(manager, storm).error.c_str());
    require(noticed, "asking without end is load");
}

void checkCap(const PluginManifest& spinner) {
    auto capped = limits();
    capped.cpuPercent = 10;
    PluginProcess plugin(spinner, capped);
    require(plugin.start(), "the busy fixture starts");
    if (!plugin.cpuLimited()) {
        std::puts("plugin metrics: Windows refused the CPU cap here, so it was not checked");
        return;
    }
    Sleep(500);
    const double processors = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    // The fixture spins on every processor, so without the cap each of the measurements is far above it. With it a
    // single one can still be a little over on a busy machine.
    bool held = false;
    for (int attempt = 0; attempt < 3 && !held; ++attempt) {
        const auto before = plugin.resources();
        const auto from = GetTickCount64();
        Sleep(2000);
        const auto after = plugin.resources();
        const double seconds = static_cast<double>(GetTickCount64() - from) / 1000;
        if (after) std::printf("plugin metrics: %u processes, %llu bytes\n", after->processes, after->memory);
        require(before && after && after->memory > 0 && after->processes >= 1, "the job can be read");
        const double used = static_cast<double>(after->cpuTime - before->cpuTime) / 1e7 / seconds; // Processors.
        std::printf("plugin metrics: capped at 10%% of %.0f processors, used %.2f processors\n", processors, used);
        held = used <= processors * 0.16;
    }
    require(held, "a runaway plugin is held near the cap");
}

void checkManager(const fs::path& root) {
    PluginManager manager(root, [] {}, limits());
    const std::wstring busy = L"test.metrics.busy", calm = L"test.metrics.calm", hang = L"test.metrics.hang";
    manager.setEnabled({busy, calm, hang});
    require(within(15000, [&] {
        return statusOf(manager, busy).state == PluginState::running &&
            statusOf(manager, calm).state == PluginState::running && statusOf(manager, hang).state == PluginState::failed;
    }), "two run and the hanging one fails");
    require(usageOf(manager, calm).memory == 0 && usageOf(manager, calm).starts == 1, "not measured until asked");
    require(usageOf(manager, hang).timeouts == 1 && usageOf(manager, hang).errors == 0 && !usageOf(manager, hang).running,
        "a timeout is counted");

    manager.setMonitoring(true);
    require(within(5000, [&] {
        const auto usage = usageOf(manager, calm);
        return usage.memory > 0 && usage.messages > 0 && usage.processes >= 1 && usage.averageMicroseconds > 0 &&
            usage.p95Microseconds > 0 && usage.uptimeMs > 0;
    }), "a running plugin is measured, its drawing timed");
    require(within(15000, [&] { return usageOf(manager, busy).busy; }), "a plugin that keeps a processor busy");
    require(usageOf(manager, busy).cpuPercent >= PluginLoadWatch::threshold(PluginLimits{}.cpuPercent,
        std::thread::hardware_concurrency()) && !usageOf(manager, calm).busy,
        "only that one");

    const auto counted = usageOf(manager, calm).messages;
    manager.stop(calm);
    require(within(5000, [&] { return statusOf(manager, calm).phase == pluginStoppedPhase; }), "stopped");
    const auto stopped = usageOf(manager, calm);
    require(!stopped.running && !stopped.memory && !stopped.uptimeMs && !stopped.timeouts && !stopped.errors,
        "stopping is not a failure");
    require(statusOf(manager, busy).state == PluginState::running, "the others keep running");
    manager.restart(calm);
    require(within(10000, [&] {
        return statusOf(manager, calm).state == PluginState::running && usageOf(manager, calm).starts == 2 &&
            usageOf(manager, calm).messages > counted;
    }), "started again, and the count goes on");

    manager.setMonitoring(false);
    Sleep(300);
    const auto last = usageOf(manager, calm).messages;
    Sleep(1500);
    require(usageOf(manager, calm).messages == last, "nothing is measured after it is turned off");
}
}

int wmain(int argc, wchar_t** argv) {
    require(argc == 3, "arguments: test plugin, scratch folder");
    winrt::init_apartment();
    checkCounting();
    const fs::path testPlugin = argv[1], root = argv[2];
    std::error_code error;
    fs::remove_all(root, error);
    const auto spinner = make(testPlugin, root, "test.metrics.busy", "spin");
    make(testPlugin, root, "test.metrics.calm", "ok");
    make(testPlugin, root, "test.metrics.hang", "hang");
    make(testPlugin, root, "test.metrics.storm", "storm");
    checkCap(spinner);
    checkManager(root);
    checkStorm(root);
    return 0;
}
