#pragma once
// The part of the AI usage samples that talks to the application: the button on the top bar, the panel, and the
// thread that reads the files. ai_usage.h holds what is read and what is shown of it.
//
// Nothing is read on the thread that answers the application. The files are read on a thread of their own, every
// five minutes and every half minute while the panel is open, and the answers come from what was read last. A log
// that did not grow is not opened again, so a pass over unchanged logs lists folders and no more.
#include "ai_usage.h"
#include "luardex_data.h"
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include <cstdlib>
#include <ctime>
#include <memory>
#include <mutex>

namespace aiusage {
// At most `limit` UTF-16 units, without half of a pair at the end.
inline std::wstring fit(std::wstring text, std::size_t limit) {
    if (text.size() <= limit) return text;
    text.resize(limit);
    if (text.back() >= 0xD800 && text.back() <= 0xDBFF) text.pop_back();
    return text;
}

// The panel: a bar with its figure for each window, the counts, and what is read.
inline luardex::View draw(const Panel& panel, bool reading, std::wstring_view stamp) {
    luardex::View view;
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

// A folder an environment variable names, where it names one in full.
inline std::filesystem::path folderFrom(const wchar_t* variable) {
    std::wstring value(32768, L'\0');
    const DWORD length = GetEnvironmentVariableW(variable, value.data(), static_cast<DWORD>(value.size()));
    if (!length || length >= value.size()) return {};
    value.resize(length);
    const std::filesystem::path folder(value);
    return folder.is_absolute() ? folder : std::filesystem::path{};
}
// The folder of the user's own files, in which the tools keep theirs. Empty where Windows names none.
inline std::filesystem::path homeFolder() { return folderFrom(L"USERPROFILE"); }
// The folder a tool keeps its files in: the one its own variable names, or the usual one in the home folder.
inline std::filesystem::path toolFolder(const wchar_t* variable, std::wstring_view usual) {
    if (auto named = folderFrom(variable); !named.empty()) return named;
    const auto home = homeFolder();
    return home.empty() ? home : home / usual;
}

inline Seconds clockNow() { return static_cast<Seconds>(_time64(nullptr)); }
inline std::wstring clockStamp() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t text[32]{};
    swprintf_s(text, L"%02u:%02u に更新", static_cast<unsigned>(time.wHour), static_cast<unsigned>(time.wMinute));
    return text;
}

struct Identity {
    std::wstring name;  // Before the figure, where the application shows no glyph on a button.
    wchar_t glyph{};    // Of the Windows icon fonts.
    std::wstring panel; // The id of the panel.
};
// Where the files of the plugin are, as the application told it.
struct Places {
    std::filesystem::path data;
};

// Serves the application. read turns the settings into the options of the service; collect reads the files and is
// only ever called on one thread, one call after the other. cancel becomes true when the application has gone.
template <class Options>
int serve(const Identity& identity, std::function<Options(const luardex::Settings&)> read,
    std::function<Shown(const Options&, const Places&, const std::atomic<bool>& cancel)> collect) {
    struct State {
        std::mutex mutex;
        Options options{};
        Places places;
        Shown shown;
        std::wstring stamp; // When the files were last read.
        bool ready{};
    };
    // Shared with a thread that is never waited for: a pass over many files may take longer than the application
    // allows a plugin for closing, so the process ends under it (as in the github sample).
    const auto state = std::make_shared<State>();
    const auto cancel = std::make_shared<std::atomic<bool>>(false);
    const auto open = std::make_shared<std::atomic<bool>>(false);
    const auto asked = std::make_shared<std::atomic<bool>>(false); // The user pressed the button: answer in any case.
    auto* const ticking = new luardex::Refresher; // Never deleted, on purpose.
    bool glyphs = false, started = false;

    const auto pass = [state, cancel, asked, collect] {
        Options options;
        Places places;
        {
            const std::lock_guard lock(state->mutex);
            options = state->options;
            places = state->places;
        }
        auto next = collect(options, places, *cancel);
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
    // Reads now and then at the usual pace. A pass that is under way finishes first.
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
        // The settings arrive before the first drawing. A host that sends none is served from here.
        if (!started) refresh();
        Pill figure;
        {
            const std::lock_guard lock(state->mutex);
            figure = pill(state->shown.percent);
        }
        luardex::Items items;
        // A host that draws no glyph ignores it; the name then says whose figure it is.
        if (glyphs) items.panelButton(L"open", figure.label, identity.panel, identity.glyph, figure.color);
        else items.panelButton(L"open", fit(identity.name + L" " + figure.label, luardex::wire::labelUnits), identity.panel, 0,
            figure.color);
        return items;
    };
    plugin.panel = [&](std::wstring_view) {
        const std::lock_guard lock(state->mutex);
        return draw(state->shown.panel, started, state->stamp);
    };
    plugin.panelState = [&](std::wstring_view, bool shown) {
        open->store(shown);
        if (shown) refresh();
    };
    plugin.input = [&](const luardex::Input& input) {
        if (input.id != L"refresh") return;
        asked->store(true);
        refresh();
    };
    plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) {
        {
            const std::lock_guard lock(state->mutex);
            state->options = read(values);
        }
        refresh();
    }});
    const int result = luardex::run(plugin);
    cancel->store(true);
    std::quick_exit(result);
}

// A whole number of the settings as a count of thousands of tokens.
inline std::uint64_t thousands(const luardex::Settings& values, std::wstring_view key) {
    const int count = values.whole(key);
    return count > 0 ? static_cast<std::uint64_t>(count) * 1000u : 0u;
}
// The path of the settings, where it is a full one.
inline std::filesystem::path namedFile(const luardex::Settings& values, std::wstring_view key) {
    const std::filesystem::path file(values.text(key));
    return file.is_absolute() ? file : std::filesystem::path{};
}
}
