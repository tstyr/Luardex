// How much of Codex's allowance is used, on the top bar and in a panel. Codex records the share of its two windows
// and when they are reset in its own session logs on this PC (%USERPROFILE%\.codex\sessions\**\*.jsonl, or below
// CODEX_HOME where that is set); the newest of these records is shown. Of a log only these figures, the token counts
// and the times are taken: what was asked and answered is passed over, auth.json and every other file are never
// opened, and nothing is sent, written or logged. A quota file the user writes goes before the logs.
#include "../ai-usage-common/ai_usage_plugin.h"

namespace {
struct Options {
    aiusage::CodexOptions budget;
    std::filesystem::path quotaFile;
};
}

int main() {
    using namespace aiusage;
    const auto logs = std::make_shared<Logs>(Dialect::codex); // Read on the thread of the passes only.
    return serve<Options>({L"Codex", L'\uE943', L"usage"},
        [](const luardex::Settings& values) {
            Options options;
            options.budget.limit5h = thousands(values, L"limit-5h");
            options.budget.limit7d = thousands(values, L"limit-7d");
            options.quotaFile = namedFile(values, L"quota-file");
            return options;
        },
        [logs](const Options& options, const Places& places, const std::atomic<bool>& cancel) {
            const Seconds now = clockNow();
            const auto folder = toolFolder(L"CODEX_HOME", L".codex");
            Found found;
            if (!folder.empty()) found = logs->collect(folder / L"sessions", now, cancel);
            const auto file = findQuota(options.quotaFile, places.data);
            return codexShown(found.events, found.limits, file ? std::optional<Quota>(file->quota) : std::nullopt,
                options.budget, now, found.stats);
        });
}
