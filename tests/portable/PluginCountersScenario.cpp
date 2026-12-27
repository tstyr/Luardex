// The settings page counts only the newest 64 replies. No clock or child process is needed here.
#include "plugins/plugin_metrics.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "plugin counters: %s\n", what);
    std::exit(1);
}
}

int main() {
    dx::PluginTimings replies;
    for (unsigned i = 1; i <= 19; ++i) replies.add(i);
    require(replies.percentile95() == 19, "P95 of 19 replies includes the slowest");
    replies.add(20);
    require(replies.percentile95() == 19, "P95 of 20 replies excludes the slowest");

    constexpr auto slow = std::numeric_limits<std::uint32_t>::max();
    for (int i = 0; i < 64; ++i) replies.add(slow);
    require(replies.count() == 64 && replies.average() == slow, "a full window sums without overflow");
    for (int i = 0; i < 60; ++i) replies.add(0);
    require(replies.percentile95() == slow && replies.average() == slow / 16, "four slow replies remain");
    replies.add(0);
    require(replies.percentile95() == 0, "three slow replies are below five percent");

    dx::PluginLoadWatch load;
    for (int i = 0; i < 4; ++i)
        require(!load.sample(50, 0), "four samples at the CPU threshold");
    require(!load.sample(49, 19), "one quiet sample breaks the run");
    for (int i = 0; i < 4; ++i)
        require(!load.sample(0, 20), "four samples at the redraw threshold");
    require(load.sample(50, 0), "five consecutive busy samples may have different causes");
    require(!load.sample(0, 0), "the first quiet sample clears the warning");
}
