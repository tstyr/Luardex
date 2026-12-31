// Unified AI usage monitor for Claude Code, Codex, and Antigravity, on the top bar and in a tabbed panel.
// Reads only token counts, timestamps, rate-limit percentages, message id hashes, and user-supplied quota.json.
// Conversation text and credential files are never opened, and nothing is sent, written or logged.
#include "ai_usage.h"
#include "luardex_data.h"
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace {
using namespace aiusage;

struct ServiceMeta {
    Service service;
    std::wstring_view id;
    std::wstring_view name;
    wchar_t glyph;
};

constexpr std::array<ServiceMeta, 3> services{{
    {Service::claude, L"claude", L"Claude", L'\uE99A'},
    {Service::codex, L"codex", L"Codex", L'\uE943'},
    {Service::antigravity, L"antigravity", L"Antigravity", L'\uE945'},
}};

constexpr std::wstring_view summaryId = L"open";
constexpr std::wstring_view summaryPanel = L"usage";
constexpr wchar_t summaryGlyph = L'\uE99A';
constexpr std::wstring_view summaryPrefix = L"AI";

enum class Tab { all, claude, codex, antigravity };

std::optional<Tab> tabForPanel(std::wstring_view panelId) {
    if (panelId == L"claude") return Tab::claude;
    if (panelId == L"codex") return Tab::codex;
    if (panelId == L"antigravity") return Tab::antigravity;
    return std::nullopt;
}

const ServiceMeta& metaFor(Tab tab) {
    if (tab == Tab::codex) return services[1];
    if (tab == Tab::antigravity) return services[2];
    return services[0];
}

// At most `limit` UTF-16 units, without half of a pair at the end.
std::wstring fit(std::wstring text, std::size_t limit) {
    if (text.size() <= limit) return text;
    text.resize(limit);
    if (!text.empty() && text.back() >= 0xD800 && text.back() <= 0xDBFF) text.pop_back();
    return text;
}

std::filesystem::path folderFrom(const wchar_t* variable) {
    std::wstring value(32768, L'\0');
    const DWORD length = GetEnvironmentVariableW(variable, value.data(), static_cast<DWORD>(value.size()));
    if (!length || length >= value.size()) return {};
    value.resize(length);
    const std::filesystem::path folder(value);
    return folder.is_absolute() ? folder : std::filesystem::path{};
}

std::filesystem::path homeFolder() { return folderFrom(L"USERPROFILE"); }

std::filesystem::path toolFolder(const wchar_t* variable, std::wstring_view usual) {
    if (auto named = folderFrom(variable); !named.empty()) return named;
    const auto home = homeFolder();
    return home.empty() ? home : home / usual;
}

Seconds clockNow() { return static_cast<Seconds>(_time64(nullptr)); }

std::wstring clockStamp() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t text[32]{};
    swprintf_s(text, L"%02u:%02u に更新", static_cast<unsigned>(time.wHour), static_cast<unsigned>(time.wMinute));
    return text;
}

std::uint64_t thousands(const luardex::Settings& values, std::wstring_view key) {
    const int count = values.whole(key);
    return count > 0 ? static_cast<std::uint64_t>(count) * 1000u : 0u;
}

std::filesystem::path namedFile(const luardex::Settings& values, std::wstring_view key) {
    const std::filesystem::path file(values.text(key));
    return file.is_absolute() ? file : std::filesystem::path{};
}

struct Options {
    TopbarMode topbarMode{TopbarMode::combined};
    ClaudeOptions claude;
    CodexOptions codex;
    AntigravityOptions antigravity;
    bool antigravityActivity{true};
    std::filesystem::path quotaFile;
};

struct Places {
    std::filesystem::path data;
};

Options readOptions(const luardex::Settings& values) {
    Options options;
    const auto mode = values.text(L"topbar-mode");
    options.topbarMode = mode == L"サービス別" ? TopbarMode::separate
        : mode == L"値があるもののみ" ? TopbarMode::activeOnly
        : TopbarMode::combined;

    const auto plan = values.text(L"claude-plan");
    options.claude.plan = plan == L"Max 5x" ? ClaudePlan::max5x
        : plan == L"Max 20x" ? ClaudePlan::max20x
        : plan == L"カスタム" ? ClaudePlan::custom
        : ClaudePlan::pro;
    // A limit of the user's own stands for the 5 hours only where the plan is the custom one.
    if (options.claude.plan == ClaudePlan::custom) options.claude.limit5h = thousands(values, L"claude-limit-5h");
    options.claude.limit7d = thousands(values, L"claude-limit-7d");

    options.codex.limit5h = thousands(values, L"codex-limit-5h");

    options.antigravity.windowHours = std::clamp(values.whole(L"antigravity-window-hours", 5), 1, 168);
    options.antigravityActivity = values.flag(L"antigravity-activity", true);

    options.quotaFile = namedFile(values, L"quota-file");
    return options;
}

void addServiceButton(luardex::Items& items, const ServiceMeta& meta, const std::optional<double>& percent, bool glyphs) {
    const auto figure = pill(percent);
    if (glyphs) items.panelButton(meta.id, figure.label, meta.id, meta.glyph, figure.color);
    else items.panelButton(meta.id, fit(std::wstring(meta.name) + L" " + figure.label, luardex::wire::labelUnits),
        meta.id, 0, figure.color);
}

void addSummaryButton(luardex::Items& items, const std::optional<double>& percent, bool glyphs) {
    const auto figure = pill(percent);
    if (glyphs) items.panelButton(summaryId, figure.label, summaryPanel, summaryGlyph, figure.color);
    else items.panelButton(summaryId, fit(std::wstring(summaryPrefix) + L" " + figure.label, luardex::wire::labelUnits),
        summaryPanel, 0, figure.color);
}

void drawTabs(luardex::View& view, Tab tab) {
    auto tabs = view.row();
    tabs.button(L"tab.all", L"すべて", 0, tab == Tab::all);
    tabs.button(L"tab.claude", L"Claude", 0, tab == Tab::claude);
    tabs.button(L"tab.codex", L"Codex", 0, tab == Tab::codex);
    tabs.button(L"tab.antigravity", L"Antigravity", 0, tab == Tab::antigravity);
}

luardex::View drawOverview(const AllShown& all, bool ready, bool reading, std::wstring_view stamp) {
    luardex::View view;
    drawTabs(view, Tab::all);
    for (const auto& meta : services) {
        const auto& current = all.of(meta.service);
        auto card = view.card();
        auto head = card.row();
        head.icon(meta.glyph).text(meta.name, L"strong").badge(percentText(current.percent), thresholdTone(current.percent));
        card.progress(share(current.percent), meta.name);
        if (!ready) {
            card.label(reading ? L"集計しています" : L"まだ集計していません");
        } else if (const auto line = overviewLine(current); !line.empty()) {
            card.label(fit(line, luardex::wire::textUnits));
        }
    }
    view.separator();
    view.label(privacyNote);
    view.label(unreadNote);
    if (!stamp.empty()) view.label(stamp);
    view.button(L"refresh", L"更新", L'\uE72C');
    return view;
}

luardex::View drawDetail(const ServiceMeta& meta, Tab tab, const Panel& panel, bool reading, std::wstring_view stamp) {
    luardex::View view;
    drawTabs(view, tab);
    auto heading = view.row();
    heading.icon(meta.glyph).text(meta.name, L"strong");
    if (panel.meters.empty()) view.label(reading ? L"集計しています" : L"まだ集計していません");
    for (const auto& meter : panel.meters) {
        const auto title = fit(meter.title, luardex::wire::labelUnits);
        auto head = view.row();
        head.text(title, L"strong").badge(percentText(meter.percent), thresholdTone(meter.percent));
        view.progress(share(meter.percent), title);
        if (!meter.detail.empty()) view.label(fit(meter.detail, luardex::wire::textUnits));
    }
    if (!panel.facts.empty()) {
        auto facts = view.group(L"内訳");
        for (const auto& fact : panel.facts) facts.label(fit(fact, luardex::wire::textUnits));
    }
    if (!panel.notes.empty()) view.separator();
    for (const auto& note : panel.notes) view.label(fit(note, luardex::wire::textUnits));
    if (!stamp.empty()) view.label(stamp);
    view.button(L"refresh", L"更新", L'\uE72C');
    return view;
}

AllShown collectAll(Logs& claudeLogs, Logs& codexLogs, const Options& options, const Places& places,
    const std::atomic<bool>& cancel) {
    const Seconds now = clockNow();
    const auto bundle = findQuotaBundle(options.quotaFile, places.data);
    AllShown result;

    Found claudeFound;
    if (const auto folder = toolFolder(L"CLAUDE_CONFIG_DIR", L".claude"); !folder.empty() && !cancel.load())
        claudeFound = claudeLogs.collect(folder / L"projects", now, cancel);
    result.claude = claudeShown(claudeFound.events, bundle ? bundle->quotas.claude : std::nullopt, options.claude, now,
        claudeFound.stats);
    if (cancel.load()) return result;

    Found codexFound;
    if (const auto folder = toolFolder(L"CODEX_HOME", L".codex"); !folder.empty() && !cancel.load())
        codexFound = codexLogs.collect(folder / L"sessions", now, cancel);
    result.codex = codexShown(codexFound.events, codexFound.limits, bundle ? bundle->quotas.codex : std::nullopt,
        options.codex, now, codexFound.stats);
    if (cancel.load()) return result;

    std::optional<Activity> activity;
    if (const auto home = homeFolder(); options.antigravityActivity && !home.empty() && !cancel.load())
        activity = countActivity(home / L".gemini", cancel);
    const std::optional<Quota> agQuota = bundle ? bundle->quotas.antigravity : std::nullopt;
    const std::optional<Seconds> agAge = agQuota ? std::optional<Seconds>(bundle->age) : std::nullopt;
    result.antigravity = antigravityShown(agQuota, agAge, activity, options.antigravity, now);
    return result;
}
}

int main() {
    struct State {
        std::mutex mutex;
        Options options{};
        Places places;
        AllShown shown;
        std::wstring stamp;
        bool ready{};
    };
    const auto state = std::make_shared<State>();
    const auto cancel = std::make_shared<std::atomic<bool>>(false);
    const auto open = std::make_shared<std::atomic<bool>>(false);
    const auto asked = std::make_shared<std::atomic<bool>>(false);
    const auto claudeLogs = std::make_shared<Logs>(Dialect::claude); // Read on the thread of the passes only.
    const auto codexLogs = std::make_shared<Logs>(Dialect::codex);   // Read on the thread of the passes only.
    auto* const ticking = new luardex::Refresher;                    // Never deleted, on purpose.

    bool glyphs = false;
    bool started = false;
    Tab selectedTab = Tab::all;
    std::wstring openPanel;
    std::wstring lastRenderedPanel;

    const auto pass = [state, cancel, asked, claudeLogs, codexLogs] {
        Options options;
        Places places;
        {
            const std::lock_guard lock(state->mutex);
            options = state->options;
            places = state->places;
        }
        auto next = collectAll(*claudeLogs, *codexLogs, options, places, *cancel);
        if (cancel->load()) return;
        bool changed = false;
        {
            const std::lock_guard lock(state->mutex);
            changed = !state->ready || !(state->shown == next);
            state->shown = std::move(next);
            state->stamp = clockStamp();
            state->ready = true;
        }
        // The time alone asks for no drawing: it is seen when the panel is next drawn.
        if (asked->exchange(false) || changed) luardex::invalidate();
    };

    const auto refresh = [&] {
        started = true;
        ticking->start(
            [open] { return luardex::Refresher::Delay(open->load() ? std::chrono::seconds(30) : std::chrono::minutes(5)); },
            pass, true);
    };

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) {
        glyphs = host.has(L"topbar-button-glyph");
        const std::lock_guard lock(state->mutex);
        state->places.data = host.dataFolder;
    };
    plugin.render = [&](std::wstring_view) {
        if (!started) refresh();
        AllShown shown;
        TopbarMode mode = TopbarMode::combined;
        {
            const std::lock_guard lock(state->mutex);
            shown = state->shown;
            mode = state->options.topbarMode;
        }
        luardex::Items items;
        if (mode == TopbarMode::combined) {
            addSummaryButton(items, summaryPercent(shown), glyphs);
        } else if (mode == TopbarMode::separate) {
            for (const auto& meta : services) addServiceButton(items, meta, shown.of(meta.service).percent, glyphs);
        } else {
            for (const auto& meta : services) {
                if (const auto& percent = shown.of(meta.service).percent; percent.has_value())
                    addServiceButton(items, meta, percent, glyphs);
            }
            if (items.list().Size() == 0) addSummaryButton(items, std::nullopt, glyphs);
        }
        return items;
    };
    plugin.panel = [&](std::wstring_view panelId) {
        if (panelId != lastRenderedPanel) {
            if (const auto mapped = tabForPanel(panelId)) selectedTab = *mapped;
            lastRenderedPanel = std::wstring(panelId);
        }
        AllShown shown;
        std::wstring stamp;
        bool ready = false;
        {
            const std::lock_guard lock(state->mutex);
            shown = state->shown;
            stamp = state->stamp;
            ready = state->ready;
        }
        if (selectedTab == Tab::all) return drawOverview(shown, ready, started, stamp);
        const auto& meta = metaFor(selectedTab);
        return drawDetail(meta, selectedTab, shown.of(meta.service).panel, started, stamp);
    };
    plugin.panelState = [&](std::wstring_view panelId, bool shown) {
        if (shown) {
            openPanel = std::wstring(panelId);
            open->store(true);
            if (const auto mapped = tabForPanel(panelId)) selectedTab = *mapped;
            lastRenderedPanel = std::wstring(panelId);
            refresh();
        } else if (openPanel == panelId) {
            openPanel.clear();
            open->store(false);
        }
    };
    plugin.input = [&](const luardex::Input& input) {
        if (input.id == L"tab.all") {
            selectedTab = Tab::all;
            luardex::invalidate();
        } else if (input.id == L"tab.claude") {
            selectedTab = Tab::claude;
            luardex::invalidate();
        } else if (input.id == L"tab.codex") {
            selectedTab = Tab::codex;
            luardex::invalidate();
        } else if (input.id == L"tab.antigravity") {
            selectedTab = Tab::antigravity;
            luardex::invalidate();
        } else if (input.id == L"refresh") {
            asked->store(true);
            refresh();
        }
    };
    plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) {
        {
            const std::lock_guard lock(state->mutex);
            state->options = readOptions(values);
        }
        refresh();
    }});
    const int result = luardex::run(plugin);
    cancel->store(true);
    std::quick_exit(result);
}
