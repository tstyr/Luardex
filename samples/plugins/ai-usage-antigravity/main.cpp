// How much of Antigravity's allowance is used, on the top bar and in a panel. Antigravity keeps no usage on this PC
// that may be read without its login, so the figures come from a file the user writes: quota.json in the folder of
// this plugin, or the file the settings name. Until there is one the button shows "--%" and the panel tells how to
// write it. Of %USERPROFILE%\.gemini only how many files were written lately is counted; no file there is opened.
// Nothing asks Antigravity or any service, and nothing is sent, written or logged.
#include "../ai-usage-common/ai_usage_plugin.h"

namespace {
struct Options {
    aiusage::AntigravityOptions budget;
    std::filesystem::path quotaFile;
    bool activity = true;
};
}

int main() {
    using namespace aiusage;
    return serve<Options>({L"Antigravity", L'\uE945', L"usage"},
        [](const luardex::Settings& values) {
            Options options;
            options.budget.limit = thousands(values, L"limit");
            options.budget.windowHours = std::clamp(values.whole(L"window-hours", 5), 1, 168);
            options.quotaFile = namedFile(values, L"quota-file");
            options.activity = values.flag(L"activity", true);
            return options;
        },
        [](const Options& options, const Places& places, const std::atomic<bool>& cancel) {
            const Seconds now = clockNow();
            const auto file = findQuota(options.quotaFile, places.data);
            std::optional<Activity> activity;
            if (const auto home = homeFolder(); options.activity && !home.empty()) activity = countActivity(home / L".gemini", cancel);
            return antigravityShown(file ? std::optional<Quota>(file->quota) : std::nullopt,
                file ? std::optional<Seconds>(file->age) : std::nullopt, activity, options.budget, now);
        });
}
