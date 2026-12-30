// How much of Claude Code's allowance is used, on the top bar and in a panel. The numbers come from the usage that
// Claude Code writes into its own session logs on this PC (%USERPROFILE%\.claude\projects\**\*.jsonl, or below
// CLAUDE_CONFIG_DIR where that is set), or from a quota file the user writes. Of a log only the token counts, the
// times and the ids of the messages are taken: what was asked and answered is passed over, .credentials.json and every
// other file are never opened, and nothing is sent, written or logged. The limits of the plans are estimates.
#include "../ai-usage-common/ai_usage_plugin.h"

namespace {
struct Options {
    aiusage::ClaudeOptions budget;
    std::filesystem::path quotaFile;
};
}

int main() {
    using namespace aiusage;
    const auto logs = std::make_shared<Logs>(Dialect::claude); // Read on the thread of the passes only.
    return serve<Options>({L"Claude", L'\uE99A', L"usage"},
        [](const luardex::Settings& values) {
            Options options;
            const auto plan = values.text(L"plan");
            options.budget.plan = plan == L"Max 5x" ? ClaudePlan::max5x : plan == L"Max 20x" ? ClaudePlan::max20x :
                plan == L"カスタム" ? ClaudePlan::custom : ClaudePlan::pro;
            // A limit of the user's own stands for the 5 hours only where the plan is the custom one.
            if (options.budget.plan == ClaudePlan::custom) options.budget.limit5h = thousands(values, L"limit-5h");
            options.budget.limit7d = thousands(values, L"limit-7d");
            options.quotaFile = namedFile(values, L"quota-file");
            return options;
        },
        [logs](const Options& options, const Places& places, const std::atomic<bool>& cancel) {
            const Seconds now = clockNow();
            const auto folder = toolFolder(L"CLAUDE_CONFIG_DIR", L".claude");
            Found found;
            if (!folder.empty()) found = logs->collect(folder / L"projects", now, cancel);
            const auto file = findQuota(options.quotaFile, places.data);
            return claudeShown(found.events, file ? std::optional<Quota>(file->quota) : std::nullopt, options.budget, now,
                found.stats);
        });
}
