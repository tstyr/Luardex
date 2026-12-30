#pragma once
// What can be known of OBS Studio without talking to it. No Windows headers here: tests/portable builds this file.
//
// The title of its main window names the version, the profile and the scene collection, but not whether it records
// or streams. That comes only from a status file which something in OBS writes, in the names obs-websocket 5 gives
// GetStreamStatus and GetRecordStatus:
//   {"stream": {"outputActive": true, "outputDuration": 61000},
//    "record": {"outputActive": true, "outputPaused": false, "outputDuration": 5000}}
// outputDuration is in milliseconds; "outputTimecode": "00:01:01.000" may stand in its place. Nothing else in
// the file is read.
#include "../workspace-bridge/json.h"
#include <algorithm>

namespace obs {
using bridge::Json;

inline constexpr std::size_t textUnits = 128;
inline constexpr std::uint64_t longest = 1000ull * 3600 * 1000; // A thousand hours, in milliseconds.

struct Title {
    std::u16string version, profile, scenes; // Empty where the title does not say.
};
// "OBS 31.0.0 - Profile: A - Scenes: B", with the words in the language of OBS. Nothing for any other window.
inline std::optional<Title> parseTitle(std::u16string_view title) {
    if (title.substr(0, 4) != u"OBS ") return std::nullopt;
    std::vector<std::u16string_view> parts;
    for (std::size_t from = 0;;) {
        const std::size_t end = title.find(u" - ", from);
        parts.push_back(title.substr(from, end == std::u16string_view::npos ? end : end - from));
        if (end == std::u16string_view::npos) break;
        from = end + 3;
    }
    std::u16string_view version = parts.front().substr(4);
    if (version.substr(0, 7) == u"Studio ") version.remove_prefix(7);
    if (version.empty() || version.front() < u'0' || version.front() > u'9') return std::nullopt;
    Title result;
    result.version = bridge::clipped(version.substr(0, version.find(u' ')), 32);
    int named = 0; // The first "name: value" is the profile and the second the scenes.
    for (std::size_t i = 1; i < parts.size(); ++i) {
        const std::size_t colon = parts[i].find(u": ");
        if (colon == std::u16string_view::npos) continue;
        const auto value = bridge::clipped(parts[i].substr(colon + 2), 48);
        if (named == 0) result.profile = value;
        else if (named == 1) result.scenes = value;
        ++named;
    }
    return result;
}

struct Output {
    bool active = false, paused = false;
    std::uint64_t milliseconds = 0;
};
struct Status {
    Output stream, record;
};

// "HH:MM:SS", with more hour digits past 99 hours.
inline std::u16string clockText(std::uint64_t milliseconds) {
    const std::uint64_t seconds = std::min(milliseconds, longest) / 1000;
    const auto two = [](std::uint64_t value) { return (value < 10 ? u"0" : u"") + bridge::digits(value); };
    return two(seconds / 3600) + u":" + two(seconds / 60 % 60) + u":" + two(seconds % 60);
}

// Milliseconds of "HH:MM:SS" or "HH:MM:SS.mmm"; nothing for another shape.
inline std::optional<std::uint64_t> timecode(std::string_view text) {
    text = text.substr(0, text.find('.'));
    std::uint64_t fields[3]{};
    int field = 0, digit = 0;
    for (const char c : text) {
        if (c == ':') {
            if (!digit) return std::nullopt;
            ++field;
            if (field > 2) return std::nullopt;
            digit = 0;
        } else if (c >= '0' && c <= '9' && digit < 4) {
            fields[field] = fields[field] * 10 + static_cast<std::uint64_t>(c - '0');
            ++digit;
        } else return std::nullopt;
    }
    if (field != 2 || !digit || fields[1] > 59 || fields[2] > 59) return std::nullopt;
    return (fields[0] * 3600 + fields[1] * 60 + fields[2]) * 1000;
}

inline std::optional<Output> output(const Json& given) {
    if (given["outputActive"].type() != Json::Type::boolean) return std::nullopt;
    Output result;
    result.active = given["outputActive"].boolean();
    result.paused = result.active && given["outputPaused"].boolean();
    if (!result.active) return result;
    const double duration = given["outputDuration"].number(-1);
    if (duration >= 0 && duration <= static_cast<double>(longest))
        result.milliseconds = static_cast<std::uint64_t>(duration);
    else result.milliseconds = std::min(timecode(given["outputTimecode"].text()).value_or(0), longest);
    return result;
}

// Nothing for a text that is not such a file. One of the two parts may be left out: it counts as stopped.
inline std::optional<Status> parseStatus(std::string_view text) {
    const auto root = bridge::parseJson(text);
    if (!root) return std::nullopt;
    const auto stream = output((*root)["stream"]), record = output((*root)["record"]);
    if (!stream && !record) return std::nullopt;
    Status status;
    status.stream = stream.value_or(Output{});
    status.record = record.value_or(Output{});
    return status;
}

enum class State {
    notRunning, // No OBS.
    unknown,    // OBS runs, and nothing says what it does.
    idle, live, recording, paused,
};
struct Summary {
    State state = State::notRunning;
    std::u16string headline;       // "LIVE", "REC", "PAUSED", "IDLE" or why there is none of them.
    std::u16string elapsed;        // Of the headline, "HH:MM:SS"; empty where nothing is timed.
    std::u16string stream, record; // A line each while the state is known.
    bool operator==(const Summary&) const = default;
};

// age: milliseconds since the file was written, added to what still runs. A file from before OBS started is not
// given here; see main.cpp.
inline Summary summarize(bool running, const std::optional<Status>& status, std::uint64_t age) {
    Summary result;
    if (!running) {
        result.headline = u"OBS は起動していません";
        return result;
    }
    if (!status) {
        result.state = State::unknown;
        result.headline = u"起動中（録画・配信の状態は不明）";
        return result;
    }
    const auto now = [age](const Output& output) {
        return output.active && !output.paused ? std::min(longest, output.milliseconds + std::min(age, longest))
            : output.milliseconds;
    };
    const auto& stream = status->stream;
    const auto& record = status->record;
    result.stream = stream.active ? u"配信中 " + clockText(now(stream)) : std::u16string(u"配信は停止中");
    result.record = !record.active ? std::u16string(u"録画は停止中")
        : (record.paused ? u"録画は一時停止 " : u"録画中 ") + clockText(now(record));
    if (stream.active) {
        result.state = State::live;
        result.headline = u"LIVE";
        result.elapsed = clockText(now(stream));
    } else if (record.active) {
        result.state = record.paused ? State::paused : State::recording;
        result.headline = record.paused ? u"PAUSED" : u"REC";
        result.elapsed = clockText(now(record));
    } else {
        result.state = State::idle;
        result.headline = u"IDLE";
    }
    return result;
}
}
