#pragma once
// Shared logic for the unified AI usage sample (ai-usage: Claude, Codex, Antigravity): the numbers of a usage log
// or of a quota file, the sums of the last 5 hours and 7 days, and the words that are shown for them.
//
// Only numbers, times and the ids of messages are taken from a file. The reader below passes over every other text
// without keeping or copying it, so what was asked and answered never leaves the line it stands in. Files are opened
// for reading only, and a file whose name tells of a credential is not opened at all. Nothing here logs, and no path
// is kept: a file is remembered by a number made from its path.
//
// No Windows header is used, so that tests/portable builds this on Linux too.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace aiusage {
using Seconds = std::int64_t; // Since 1970-01-01 UTC, or a length of time.
inline constexpr Seconds minute = 60, hour = 60 * minute, day = 24 * hour;
inline constexpr Seconds fiveHours = 5 * hour, sevenDays = 7 * day;
// A time this far ahead of the clock is still taken as now; one further ahead is not counted.
inline constexpr Seconds clockSkew = 5 * minute;

// ---- Time ----

inline constexpr std::int64_t daysFromCivil(std::int64_t year, unsigned month, unsigned dayOfMonth) {
    year -= month <= 2;
    const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
    const unsigned dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + dayOfMonth - 1;
    const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + static_cast<std::int64_t>(dayOfEra) - 719468;
}

// "2026-01-31T12:34:56.789Z", with Z or an offset such as +09:00. A time without a zone, a date that does not exist
// and a time before 1970 are refused.
inline std::optional<Seconds> parseTime(std::string_view text) {
    const auto digits = [&](std::size_t at, std::size_t count) -> int {
        if (at + count > text.size()) return -1;
        int value = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const char c = text[at + i];
            if (c < '0' || c > '9') return -1;
            value = value * 10 + (c - '0');
        }
        return value;
    };
    if (text.size() < 20 || text.size() > 40) return std::nullopt;
    const int year = digits(0, 4), month = digits(5, 2), dayOfMonth = digits(8, 2);
    const int hours = digits(11, 2), minutes = digits(14, 2), seconds = digits(17, 2);
    if (year < 1970 || month < 1 || month > 12 || dayOfMonth < 1 || hours < 0 || hours > 23 || minutes < 0 ||
        minutes > 59 || seconds < 0 || seconds > 60)
        return std::nullopt;
    if (text[4] != '-' || text[7] != '-' || (text[10] != 'T' && text[10] != 't' && text[10] != ' ') ||
        text[13] != ':' || text[16] != ':')
        return std::nullopt;
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    static constexpr std::array<int, 12> lengths{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (dayOfMonth > lengths[static_cast<std::size_t>(month - 1)] + (month == 2 && leap ? 1 : 0)) return std::nullopt;

    std::size_t at = 19;
    if (text[at] == '.' || text[at] == ',') {
        const std::size_t first = ++at;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9') ++at;
        if (at == first) return std::nullopt;
    }
    if (at >= text.size()) return std::nullopt;
    Seconds offset = 0;
    if (text[at] == 'Z' || text[at] == 'z') {
        if (at + 1 != text.size()) return std::nullopt;
    } else if (text[at] == '+' || text[at] == '-') {
        const bool west = text[at] == '-';
        const int offsetHours = digits(at + 1, 2);
        at += 3;
        int offsetMinutes = 0;
        if (at < text.size()) {
            if (text[at] == ':') ++at;
            offsetMinutes = digits(at, 2);
            at += 2;
        }
        if (offsetHours < 0 || offsetHours > 23 || offsetMinutes < 0 || offsetMinutes > 59 || at != text.size())
            return std::nullopt;
        offset = (offsetHours * hour + offsetMinutes * minute) * (west ? -1 : 1);
    } else {
        return std::nullopt;
    }
    const Seconds result = daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(dayOfMonth)) * day +
        hours * hour + minutes * minute + seconds - offset;
    if (result < 0) return std::nullopt;
    return result;
}

// ---- Reading JSON for its numbers ----

// The names that are looked for. Any other name is `other`, and what stands under it is passed over.
enum class Key : std::uint8_t {
    other, item, // item: a member of a list.
    timestamp, message, usage, id, requestId,
    inputTokens, outputTokens, cacheReadInputTokens, cacheCreationInputTokens, cachedInputTokens,
    lastTokenUsage, rateLimits, primary, secondary, usedPercentSnake, resetsAt, resetsInSeconds, windowMinutes,
    usedPercent, secondaryUsedPercent, usedTokens, limitTokens, resetAt, secondaryResetAt, sessions, models, name,
    claude, codex, antigravity,
};

namespace detail {
struct KeyName {
    std::string_view text;
    Key key;
};
inline constexpr std::array<KeyName, 30> keyNames{{
    {"timestamp", Key::timestamp}, {"message", Key::message}, {"usage", Key::usage}, {"id", Key::id},
    {"requestId", Key::requestId}, {"input_tokens", Key::inputTokens}, {"output_tokens", Key::outputTokens},
    {"cache_read_input_tokens", Key::cacheReadInputTokens},
    {"cache_creation_input_tokens", Key::cacheCreationInputTokens}, {"cached_input_tokens", Key::cachedInputTokens},
    {"last_token_usage", Key::lastTokenUsage}, {"rate_limits", Key::rateLimits}, {"primary", Key::primary},
    {"secondary", Key::secondary}, {"used_percent", Key::usedPercentSnake}, {"resets_at", Key::resetsAt},
    {"resets_in_seconds", Key::resetsInSeconds}, {"window_minutes", Key::windowMinutes},
    {"usedPercent", Key::usedPercent}, {"secondaryUsedPercent", Key::secondaryUsedPercent},
    {"usedTokens", Key::usedTokens}, {"limitTokens", Key::limitTokens}, {"resetAt", Key::resetAt},
    {"secondaryResetAt", Key::secondaryResetAt}, {"sessions", Key::sessions}, {"models", Key::models},
    {"name", Key::name}, {"claude", Key::claude}, {"codex", Key::codex}, {"antigravity", Key::antigravity},
}};
inline Key keyOf(std::string_view name) {
    for (const auto& known : keyNames)
        if (known.text == name) return known.key;
    return Key::other;
}
}

// A number, or a short text that stands under one of the names above: a time, an id or the name of a model.
struct Scalar {
    bool isNumber{};
    double number{};       // Finite.
    std::string_view text; // Without escapes, at most textLimit bytes. Valid while the line is.
};
inline constexpr std::size_t textLimit = 64;
// How deep the names are followed, and how deep a line may be nested at all.
inline constexpr int pathDepth = 12, nestingLimit = 64;

// Where a value stands: the names from the outside in, and for a member of a list its place in the list.
struct Path {
    const Key* keys{};
    const std::uint32_t* places{};
    int depth{};

    Key leaf() const { return depth > 0 ? keys[depth - 1] : Key::other; }
    bool is(std::initializer_list<Key> wanted) const {
        return static_cast<std::size_t>(depth) == wanted.size() && endsWith(wanted);
    }
    bool endsWith(std::initializer_list<Key> wanted) const {
        if (static_cast<std::size_t>(depth) < wanted.size()) return false;
        return std::equal(wanted.begin(), wanted.end(), keys + depth - static_cast<int>(wanted.size()));
    }
    // The place in the list that is `back` levels above the value.
    std::uint32_t place(int back) const { return depth > back ? places[depth - 1 - back] : 0; }
};

namespace detail {
template <class Visit>
class Walker {
public:
    Walker(std::string_view json, Visit& visit) : json_(json), visit_(visit) {}
    bool run() {
        space();
        if (!value()) return false;
        space();
        return at_ == json_.size();
    }

private:
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    static bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
    bool more() const { return at_ < json_.size(); }
    void space() {
        while (more() && (json_[at_] == ' ' || json_[at_] == '\t' || json_[at_] == '\n' || json_[at_] == '\r')) ++at_;
    }
    bool enter(Key key, std::uint32_t place) {
        if (depth_ >= nestingLimit) return false;
        if (depth_ < pathDepth) {
            keys_[static_cast<std::size_t>(depth_)] = key;
            places_[static_cast<std::size_t>(depth_)] = place;
        }
        ++depth_;
        return true;
    }
    void tell(const Scalar& scalar) {
        if (depth_ < 1 || depth_ > pathDepth) return;
        const Key leaf = keys_[static_cast<std::size_t>(depth_ - 1)];
        if (leaf == Key::other || leaf == Key::item) return;
        visit_(Path{keys_.data(), places_.data(), depth_}, scalar);
    }
    // On the opening quote. Nothing of the text is copied: raw is the part of the line between the quotes.
    bool string(std::string_view& raw, bool& plain) {
        plain = true;
        for (std::size_t i = at_ + 1; i < json_.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(json_[i]);
            if (c == '"') {
                raw = json_.substr(at_ + 1, i - at_ - 1);
                at_ = i + 1;
                return true;
            }
            if (c < 0x20) return false;
            if (c != '\\') continue;
            plain = false;
            if (++i >= json_.size()) return false;
            const char escaped = json_[i];
            if (escaped == 'u') {
                if (json_.size() - i < 5) return false;
                for (std::size_t k = 1; k <= 4; ++k)
                    if (!hex(json_[i + k])) return false;
                i += 4;
            } else if (std::string_view("\"\\/bfnrt").find(escaped) == std::string_view::npos) {
                return false;
            }
        }
        return false;
    }
    bool number(double& result) {
        std::size_t i = at_;
        const bool negative = json_[i] == '-';
        if (negative) ++i;
        if (i >= json_.size() || !digit(json_[i])) return false;
        double value = 0;
        if (json_[i] == '0') {
            ++i;
        } else {
            for (; i < json_.size() && digit(json_[i]); ++i) value = value * 10 + (json_[i] - '0');
        }
        int scale = 0;
        if (i < json_.size() && json_[i] == '.') {
            if (++i >= json_.size() || !digit(json_[i])) return false;
            for (; i < json_.size() && digit(json_[i]); ++i) {
                if (scale <= -30) continue; // Further digits change nothing that is shown.
                value = value * 10 + (json_[i] - '0');
                --scale;
            }
        }
        if (i < json_.size() && (json_[i] == 'e' || json_[i] == 'E')) {
            ++i;
            bool down = false;
            if (i < json_.size() && (json_[i] == '+' || json_[i] == '-')) down = json_[i++] == '-';
            if (i >= json_.size() || !digit(json_[i])) return false;
            int exponent = 0;
            for (; i < json_.size() && digit(json_[i]); ++i)
                if (exponent < 1000) exponent = exponent * 10 + (json_[i] - '0');
            scale += down ? -exponent : exponent;
        }
        if (scale) value *= std::pow(10.0, static_cast<double>(std::clamp(scale, -400, 400)));
        result = negative ? -value : value;
        at_ = i;
        return true;
    }
    bool word(std::string_view expected) {
        if (json_.substr(at_, expected.size()) != expected) return false;
        at_ += expected.size();
        return true;
    }
    bool value() {
        if (!more()) return false;
        const char c = json_[at_];
        if (c == '{') return object();
        if (c == '[') return list();
        if (c == '"') {
            std::string_view raw;
            bool plain = false;
            if (!string(raw, plain)) return false;
            if (plain && raw.size() <= textLimit) tell(Scalar{false, 0, raw});
            return true;
        }
        if (c == '-' || digit(c)) {
            double read = 0;
            if (!number(read)) return false;
            if (std::isfinite(read)) tell(Scalar{true, read, {}});
            return true;
        }
        return word("true") || word("false") || word("null");
    }
    bool object() {
        ++at_;
        space();
        if (more() && json_[at_] == '}') {
            ++at_;
            return true;
        }
        for (;;) {
            if (!more() || json_[at_] != '"') return false;
            std::string_view name;
            bool plain = false;
            if (!string(name, plain)) return false;
            space();
            if (!more() || json_[at_] != ':') return false;
            ++at_;
            space();
            if (!enter(plain ? keyOf(name) : Key::other, 0) || !value()) return false;
            --depth_;
            space();
            if (!more()) return false;
            const char next = json_[at_++];
            if (next == '}') return true;
            if (next != ',') return false;
            space();
        }
    }
    bool list() {
        ++at_;
        space();
        if (more() && json_[at_] == ']') {
            ++at_;
            return true;
        }
        for (std::uint32_t place = 0;; ++place) {
            if (!enter(Key::item, place) || !value()) return false;
            --depth_;
            space();
            if (!more()) return false;
            const char next = json_[at_++];
            if (next == ']') return true;
            if (next != ',') return false;
            space();
        }
    }

    std::string_view json_;
    Visit& visit_;
    std::size_t at_{};
    int depth_{};
    std::array<Key, pathDepth> keys_{};
    std::array<std::uint32_t, pathDepth> places_{};
};
}

// Calls visit(path, scalar) for each number and each short text under a known name. False for what is not JSON;
// what was visited until then is to be dropped by the caller.
template <class Visit>
bool walk(std::string_view json, Visit&& visit) {
    return detail::Walker<Visit>(json, visit).run();
}

// A number made from a text, to tell two ids or two files apart without keeping the text.
inline std::uint64_t mark(std::string_view text, std::uint64_t seed = 14695981039346656037ull) {
    for (const char c : text) seed = (seed ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return seed;
}

// ---- What a line of a log tells ----

struct Tokens {
    // input: not from the cache. cacheRead and cacheWrite: read from and written to the cache.
    std::uint64_t input{}, output{}, cacheRead{}, cacheWrite{};
    // What is held against a limit of tokens here: input and output. No service has published how it counts, so
    // this is the reading that the plan estimates below were made for.
    std::uint64_t counted() const { return input + output; }
    std::uint64_t cached() const { return cacheRead + cacheWrite; }
    bool any() const { return input || output || cacheRead || cacheWrite; }
    Tokens& operator+=(const Tokens& more) {
        input += more.input;
        output += more.output;
        cacheRead += more.cacheRead;
        cacheWrite += more.cacheWrite;
        return *this;
    }
    bool operator==(const Tokens&) const = default;
};

// A count of tokens. Nothing for a number that cannot be one.
inline std::optional<std::uint64_t> tokenCount(double number) {
    if (!(number >= 0) || number > 1e15) return std::nullopt;
    return static_cast<std::uint64_t>(number);
}
// A share in percent as a file gives it. Nothing for a number that cannot be one.
inline std::optional<double> percentValue(double number) {
    if (!(number >= 0) || number > 1000) return std::nullopt;
    return number;
}
// A time given as seconds or milliseconds since 1970, or as text.
inline std::optional<Seconds> timeValue(const Scalar& scalar) {
    if (!scalar.isNumber) return parseTime(scalar.text);
    if (!(scalar.number > 0) || scalar.number >= 1e14) return std::nullopt;
    return static_cast<Seconds>(scalar.number >= 1e11 ? scalar.number / 1000 : scalar.number);
}

// One of the two windows a service counts in, as it says itself.
struct RateWindow {
    std::optional<double> usedPercent;
    std::optional<Seconds> resetsAt;
    std::optional<double> windowMinutes;
    bool operator==(const RateWindow&) const = default;
};
struct RateLimits {
    RateWindow primary, secondary;
    Seconds seen{}; // The time of the line that told them.
    bool operator==(const RateLimits&) const = default;
};

struct Sample {
    Seconds at{};
    Tokens tokens;
    std::uint64_t id{}; // Of the message, 0 where the line names none. The same message may stand in several lines.
    std::optional<RateLimits> limits;
};

enum class Dialect {
    claude, // {"timestamp":…,"requestId":…,"message":{"id":…,"usage":{"input_tokens":…,…}}}
    codex,  // {"timestamp":…,"payload":{"info":{"last_token_usage":{…}},"rate_limits":{"primary":{…},…}}}
};

// What one line of a log tells, or nothing: for a line that is not JSON, has no time, or has neither tokens nor limits.
inline std::optional<Sample> readLine(std::string_view line, Dialect dialect) {
    // Most lines are what was said, and hold nothing that is counted.
    if (line.find("tokens") == std::string_view::npos && line.find("rate_limits") == std::string_view::npos)
        return std::nullopt;
    Sample sample;
    std::optional<Seconds> at;
    std::uint64_t request = 0, message = 0;
    std::uint64_t input = 0, cachedInput = 0;
    RateLimits limits;
    std::array<std::optional<double>, 2> resetsIn;
    bool limited = false;
    const auto visit = [&](const Path& path, const Scalar& scalar) {
        const Key leaf = path.leaf();
        if (path.is({Key::timestamp})) {
            if (!scalar.isNumber) at = parseTime(scalar.text);
            return;
        }
        if (dialect == Dialect::claude) {
            if (!scalar.isNumber) {
                if (path.is({Key::requestId})) request = mark(scalar.text);
                else if (path.is({Key::message, Key::id})) message = mark(scalar.text, mark("message"));
                return;
            }
            if (path.depth != 3 || !path.endsWith({Key::message, Key::usage, leaf})) return;
            const auto count = tokenCount(scalar.number);
            if (!count) return;
            if (leaf == Key::inputTokens) sample.tokens.input = *count;
            else if (leaf == Key::outputTokens) sample.tokens.output = *count;
            else if (leaf == Key::cacheReadInputTokens) sample.tokens.cacheRead = *count;
            else if (leaf == Key::cacheCreationInputTokens) sample.tokens.cacheWrite = *count;
            return;
        }
        if (path.endsWith({Key::lastTokenUsage, leaf})) {
            const auto count = scalar.isNumber ? tokenCount(scalar.number) : std::nullopt;
            if (!count) return;
            if (leaf == Key::inputTokens) input = *count;
            else if (leaf == Key::cachedInputTokens) cachedInput = *count;
            else if (leaf == Key::outputTokens) sample.tokens.output = *count;
            return;
        }
        for (const bool second : {false, true}) {
            if (!path.endsWith({Key::rateLimits, second ? Key::secondary : Key::primary, leaf})) continue;
            auto& window = second ? limits.secondary : limits.primary;
            if (leaf == Key::resetsAt) {
                if (const auto time = timeValue(scalar)) window.resetsAt = time, limited = true;
            } else if (!scalar.isNumber) {
                return;
            } else if (leaf == Key::usedPercentSnake) {
                if (const auto percent = percentValue(scalar.number)) window.usedPercent = percent, limited = true;
            } else if (leaf == Key::resetsInSeconds) {
                if (scalar.number >= 0 && scalar.number <= 1e8) resetsIn[second ? 1 : 0] = scalar.number;
            } else if (leaf == Key::windowMinutes) {
                if (scalar.number > 0 && scalar.number <= 1e6) window.windowMinutes = scalar.number;
            }
        }
    };
    if (!walk(line, visit) || !at) return std::nullopt;
    sample.at = *at;
    sample.id = request ^ message; // In whichever order the line names the two.
    if (dialect == Dialect::codex) {
        // The cached part is counted within the input there.
        sample.tokens.cacheRead = std::min(cachedInput, input);
        sample.tokens.input = input - sample.tokens.cacheRead;
        for (const bool second : {false, true}) {
            auto& window = second ? limits.secondary : limits.primary;
            const auto& in = resetsIn[second ? 1 : 0];
            if (!window.resetsAt && in) window.resetsAt = *at + static_cast<Seconds>(*in), limited = true;
        }
        if (limited) {
            limits.seen = *at;
            sample.limits = limits;
        }
    }
    if (!sample.tokens.any() && !sample.limits) return std::nullopt;
    return sample;
}

// ---- Sums over the last hours and days ----

struct Event {
    Seconds at{};
    Tokens tokens;
    std::uint64_t id{};
    bool operator==(const Event&) const = default;
};
struct WindowSum {
    Tokens tokens;
    std::size_t events{};
    Seconds oldest{}; // Of what was counted; 0 with nothing.
    bool operator==(const WindowSum&) const = default;
};
// What lies in the `length` before now. An event exactly that old has left the window.
inline WindowSum sumWindow(const std::vector<Event>& events, Seconds now, Seconds length) {
    WindowSum sum;
    for (const auto& event : events) {
        if (event.at <= now - length || event.at > now + clockSkew) continue;
        sum.tokens += event.tokens;
        if (!sum.events++ || event.at < sum.oldest) sum.oldest = event.at;
    }
    return sum;
}
// Each message once: of the lines that name the same one, the one that counts the most.
inline std::vector<Event> distinct(std::vector<Event> events) {
    std::unordered_map<std::uint64_t, std::size_t> seen;
    std::vector<Event> kept;
    kept.reserve(events.size());
    const auto weight = [](const Event& event) { return event.tokens.counted() + event.tokens.cached(); };
    for (auto& event : events) {
        if (!event.id) {
            kept.push_back(event);
            continue;
        }
        const auto [found, added] = seen.emplace(event.id, kept.size());
        if (added) kept.push_back(event);
        else if (weight(event) > weight(kept[found->second])) kept[found->second] = event;
    }
    return kept;
}

// ---- A quota file the user writes ----

struct Gauge {
    std::optional<double> usedPercent;
    std::optional<Seconds> resetAt;
    bool operator==(const Gauge&) const = default;
};
struct ModelGauge {
    std::wstring name; // May be empty.
    Gauge gauge;
    bool operator==(const ModelGauge&) const = default;
};
inline constexpr std::size_t quotaModels = 4, modelNameUnits = 24;
// {"usedPercent":42,"secondaryUsedPercent":10,"usedTokens":1200,"limitTokens":5000,"resetAt":"2026-01-01T05:00:00Z",
//  "secondaryResetAt":…,"sessions":3,"models":[{"name":"…","usedPercent":12,"resetAt":…}]} — every key may be left out.
struct Quota {
    Gauge primary, secondary;
    std::optional<std::uint64_t> usedTokens, limitTokens, sessions;
    std::vector<ModelGauge> models;
    bool operator==(const Quota&) const = default;
};

// The name of a model for showing: UTF-8 without what cannot be seen, cut to a few characters. Empty for bytes that
// are not UTF-8.
inline std::wstring shownName(std::string_view utf8, std::size_t limit = modelNameUnits) {
    std::wstring name;
    for (std::size_t i = 0; i < utf8.size();) {
        const unsigned char lead = static_cast<unsigned char>(utf8[i]);
        const std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 6 ? 2 : (lead >> 4) == 14 ? 3 : (lead >> 3) == 30 ? 4 : 0;
        if (!length || i + length > utf8.size()) return {};
        std::uint32_t code = length == 1 ? lead : lead & (0xFFu >> (length + 1));
        for (std::size_t k = 1; k < length; ++k) {
            const unsigned char next = static_cast<unsigned char>(utf8[i + k]);
            if ((next >> 6) != 2) return {};
            code = code << 6 | (next & 0x3Fu);
        }
        i += length;
        const bool hidden = code < 0x20 || (code >= 0x7F && code < 0xA0) || (code >= 0x200B && code <= 0x200F) ||
            (code >= 0x2028 && code <= 0x202E) || (code >= 0x2060 && code <= 0x206F) || code == 0xFEFF ||
            (code >= 0xD800 && code <= 0xDFFF) || code > 0xFFFD;
        if (hidden || name.size() >= limit) continue;
        name.push_back(static_cast<wchar_t>(code));
    }
    while (!name.empty() && name.back() == L' ') name.pop_back();
    while (!name.empty() && name.front() == L' ') name.erase(name.begin());
    return name;
}

namespace detail {
inline void takeQuotaField(Quota& quota, bool& any, const Path& path, int baseDepth, const Scalar& scalar) {
    const Key leaf = path.leaf();
    const auto percent = scalar.isNumber ? percentValue(scalar.number) : std::nullopt;
    const auto count = scalar.isNumber ? tokenCount(scalar.number) : std::nullopt;
    if (path.depth == baseDepth + 1) {
        if (leaf == Key::usedPercent && percent) {
            quota.primary.usedPercent = percent;
            any = true;
        } else if (leaf == Key::secondaryUsedPercent && percent) {
            quota.secondary.usedPercent = percent;
            any = true;
        } else if (leaf == Key::usedTokens && count) {
            quota.usedTokens = count;
            any = true;
        } else if (leaf == Key::limitTokens && count) {
            quota.limitTokens = count;
            any = true;
        } else if (leaf == Key::sessions && count) {
            quota.sessions = count;
            any = true;
        } else if (leaf == Key::resetAt) {
            quota.primary.resetAt = timeValue(scalar);
        } else if (leaf == Key::secondaryResetAt) {
            quota.secondary.resetAt = timeValue(scalar);
        }
        return;
    }
    if (path.depth != baseDepth + 3 || !path.endsWith({Key::models, Key::item, leaf})) return;
    const std::size_t place = path.place(1);
    if (place >= quotaModels) return;
    if (quota.models.size() <= place) quota.models.resize(place + 1);
    auto& model = quota.models[place];
    if (leaf == Key::name && !scalar.isNumber) {
        model.name = shownName(scalar.text);
    } else if (leaf == Key::usedPercent && percent) {
        model.gauge.usedPercent = percent;
        any = true;
    } else if (leaf == Key::resetAt) {
        model.gauge.resetAt = timeValue(scalar);
    }
}
inline void pruneQuotaModels(Quota& quota) {
    std::erase_if(quota.models, [](const ModelGauge& model) { return !model.gauge.usedPercent; });
}
}

// Nothing for what is not JSON and for a file without any of the keys.
inline std::optional<Quota> parseQuota(std::string_view json) {
    if (json.substr(0, 3) == "\xEF\xBB\xBF") json.remove_prefix(3);
    Quota quota;
    bool any = false;
    const auto visit = [&](const Path& path, const Scalar& scalar) {
        detail::takeQuotaField(quota, any, path, 0, scalar);
    };
    if (!walk(json, visit) || !any) return std::nullopt;
    detail::pruneQuotaModels(quota);
    return quota;
}

// Per-service overrides in one quota.json: {"claude":{...},"codex":{...},"antigravity":{...}}.
// Flat legacy keys apply to Antigravity only so Claude/Codex automatic log reading is not clobbered.
struct QuotaBundle {
    std::optional<Quota> claude;
    std::optional<Quota> codex;
    std::optional<Quota> antigravity;
    bool operator==(const QuotaBundle&) const = default;
};

inline std::optional<QuotaBundle> parseQuotaBundle(std::string_view json) {
    if (json.substr(0, 3) == "\xEF\xBB\xBF") json.remove_prefix(3);
    Quota claude, codex, antigravity, flat;
    bool hasClaude = false, hasCodex = false, hasAntigravity = false, hasFlat = false;
    const auto visit = [&](const Path& path, const Scalar& scalar) {
        if (path.depth >= 2 && path.keys[0] == Key::claude)
            detail::takeQuotaField(claude, hasClaude, path, 1, scalar);
        else if (path.depth >= 2 && path.keys[0] == Key::codex)
            detail::takeQuotaField(codex, hasCodex, path, 1, scalar);
        else if (path.depth >= 2 && path.keys[0] == Key::antigravity)
            detail::takeQuotaField(antigravity, hasAntigravity, path, 1, scalar);
        else
            detail::takeQuotaField(flat, hasFlat, path, 0, scalar);
    };
    if (!walk(json, visit)) return std::nullopt;
    QuotaBundle bundle;
    if (hasClaude) {
        detail::pruneQuotaModels(claude);
        bundle.claude = std::move(claude);
    }
    if (hasCodex) {
        detail::pruneQuotaModels(codex);
        bundle.codex = std::move(codex);
    }
    if (hasAntigravity) {
        detail::pruneQuotaModels(antigravity);
        bundle.antigravity = std::move(antigravity);
    } else if (hasFlat) {
        detail::pruneQuotaModels(flat);
        bundle.antigravity = std::move(flat);
    }
    if (!bundle.claude && !bundle.codex && !bundle.antigravity) return std::nullopt;
    return bundle;
}

// ---- Words ----

// What is written for a share: the whole percent from 0 to 100, or nothing while it is not known.
inline std::optional<int> shownPercent(const std::optional<double>& percent) {
    if (!percent || !std::isfinite(*percent)) return std::nullopt;
    return static_cast<int>(std::lround(std::clamp(*percent, 0.0, 100.0)));
}
inline std::wstring percentText(const std::optional<double>& percent) {
    const auto shown = shownPercent(percent);
    return shown ? std::to_wstring(*shown) + L"%" : std::wstring(L"--%");
}
// For a progress bar: 0 to 1.
inline double share(const std::optional<double>& percent) {
    const auto shown = shownPercent(percent);
    return shown ? *shown / 100.0 : 0.0;
}
inline std::optional<double> percentOf(std::uint64_t used, std::uint64_t limit) {
    if (!limit) return std::nullopt;
    return static_cast<double>(used) / static_cast<double>(limit) * 100.0;
}

inline constexpr int warningFrom = 75, dangerFrom = 90;
inline constexpr std::wstring_view warningColor = L"#E5A93C", dangerColor = L"#E05A5A";
// The colour of the figure on the top bar: the text colour of the theme below 75%, amber from there and coral
// from 90%. Empty stands for the theme's own colour, which is readable in a light and in a dark theme alike.
inline std::wstring_view thresholdColor(const std::optional<double>& percent) {
    const int shown = shownPercent(percent).value_or(0);
    return shown >= dangerFrom ? dangerColor : shown >= warningFrom ? warningColor : std::wstring_view{};
}
// The same steps as the tone of a badge in a view.
inline std::wstring_view thresholdTone(const std::optional<double>& percent) {
    const int shown = shownPercent(percent).value_or(0);
    return shown >= dangerFrom ? L"danger" : shown >= warningFrom ? L"warning" : L"";
}

// "まもなく" below a minute, then "14分", "2時間14分" and "3日5時間".
inline std::wstring countdownText(Seconds remaining) {
    if (remaining < minute) return L"まもなく";
    const Seconds days = remaining / day, hours = remaining % day / hour, minutes = remaining % hour / minute;
    if (days > 9999) return L"9999日以上";
    if (days) return std::to_wstring(days) + L"日" + (hours ? std::to_wstring(hours) + L"時間" : std::wstring{});
    if (hours) return std::to_wstring(hours) + L"時間" + (minutes ? std::to_wstring(minutes) + L"分" : std::wstring{});
    return std::to_wstring(minutes) + L"分";
}

// 999, 1.2K, 12K, 3.4M, 5.6B: cut, not rounded up, so that a count never reads as the next unit.
inline std::wstring compactCount(std::uint64_t count) {
    std::uint64_t size = 0;
    wchar_t letter = L'\0';
    if (count >= 1000000000ull) { size = 1000000000ull; letter = L'B'; }
    else if (count >= 1000000ull) { size = 1000000ull; letter = L'M'; }
    else if (count >= 1000ull) { size = 1000ull; letter = L'K'; }
    else return std::to_wstring(count);
    const std::uint64_t whole = count / size;
    const std::uint64_t tenth = count % size * 10 / size;
    std::wstring text = std::to_wstring(whole);
    if (whole < 10 && tenth) text += L"." + std::to_wstring(tenth);
    return text + letter;
}
inline std::wstring tokensText(const Tokens& tokens) {
    std::wstring text = L"入力 " + compactCount(tokens.input) + L"・出力 " + compactCount(tokens.output);
    if (tokens.cached()) text += L"・キャッシュ " + compactCount(tokens.cached());
    return text;
}

// ---- What is shown ----

// The button on the top bar: the figure, and its colour or nothing for the colour of the theme.
struct Pill {
    std::wstring label;
    std::wstring color;
    bool operator==(const Pill&) const = default;
};
inline Pill pill(const std::optional<double>& percent) {
    return {percentText(percent), std::wstring(thresholdColor(percent))};
}

// One bar of the panel with its figure, and a line under it.
struct Meter {
    std::wstring title;
    std::optional<double> percent;
    std::wstring detail;
    bool operator==(const Meter&) const = default;
};
struct Panel {
    std::vector<Meter> meters;
    std::vector<std::wstring> facts; // Counts and the plan.
    std::vector<std::wstring> notes; // What to do, and what is read.
    bool operator==(const Panel&) const = default;
};
struct Shown {
    std::optional<double> percent; // On the top bar.
    Panel panel;
    bool operator==(const Shown&) const = default;
};

inline constexpr std::wstring_view privacyNote = L"ローカルの数値集計のみ表示";
inline constexpr std::wstring_view unreadNote = L"会話の本文と認証情報は読みません";
inline constexpr std::wstring_view partialNote = L"記録が多いため、新しいものだけを集計しました";
inline constexpr std::wstring_view quotaSourceNote = L"quota.json の値を表示しています";
inline constexpr std::wstring_view noLogNote = L"使用の記録が見つかりません";

// What a scan left out.
struct ScanStats {
    std::size_t files{}; // Log files that were looked at.
    bool partial{};      // Not everything: there was more than one pass reads.
    bool operator==(const ScanStats&) const = default;
};

namespace detail {
inline std::wstring resetLine(const std::optional<Seconds>& resetAt, Seconds now) {
    if (!resetAt) return {};
    return *resetAt <= now ? std::wstring(L"リセット済み") : L"リセットまで " + countdownText(*resetAt - now);
}
// A window that has been reset since the file told of it starts from nothing.
inline std::optional<double> afterReset(const std::optional<double>& percent, const std::optional<Seconds>& resetAt, Seconds now) {
    return percent && resetAt && *resetAt <= now ? std::optional<double>(0.0) : percent;
}
inline std::wstring rollingLine(const WindowSum& sum, Seconds now, Seconds length) {
    if (!sum.events) return L"この間の使用はありません";
    return L"最も古い使用が外れるまで " + countdownText(sum.oldest + length - now);
}
inline void closing(Panel& panel, bool fromQuota, const ScanStats& stats) {
    if (fromQuota) panel.notes.emplace_back(quotaSourceNote);
    if (stats.partial) panel.notes.emplace_back(partialNote);
    panel.notes.emplace_back(privacyNote);
    panel.notes.emplace_back(unreadNote);
}
// The share of a quota file's first window: as written, or from its tokens and a limit.
inline std::optional<double> quotaPercent(const Quota& quota, std::uint64_t fallbackLimit) {
    if (quota.primary.usedPercent) return quota.primary.usedPercent;
    if (!quota.usedTokens) return std::nullopt;
    return percentOf(*quota.usedTokens, quota.limitTokens.value_or(0) ? *quota.limitTokens : fallbackLimit);
}
}

// Claude. The plans are estimates: Anthropic publishes no number of tokens for them. They are the figures that
// community tools have used for the 5 hours, counted as input and output without the cache.
enum class ClaudePlan { pro, max5x, max20x, custom };
inline constexpr std::uint64_t claudePlanLimit(ClaudePlan plan) {
    return plan == ClaudePlan::pro ? 19000u : plan == ClaudePlan::max5x ? 88000u : plan == ClaudePlan::max20x ? 220000u : 0u;
}
inline constexpr std::wstring_view claudePlanName(ClaudePlan plan) {
    return plan == ClaudePlan::pro ? L"Pro" : plan == ClaudePlan::max5x ? L"Max 5x" : plan == ClaudePlan::max20x ? L"Max 20x" : L"カスタム";
}
struct ClaudeOptions {
    ClaudePlan plan{ClaudePlan::pro};
    std::uint64_t limit5h{}, limit7d{}; // Tokens; 0: none set.
    bool operator==(const ClaudeOptions&) const = default;
};
inline Shown claudeShown(const std::vector<Event>& events, const std::optional<Quota>& quota, const ClaudeOptions& options,
    Seconds now, const ScanStats& stats = {}) {
    const auto recent = sumWindow(events, now, fiveHours), week = sumWindow(events, now, sevenDays);
    const std::uint64_t limit5h = options.limit5h ? options.limit5h : claudePlanLimit(options.plan);
    Shown shown;
    Meter first{L"直近 5 時間", percentOf(recent.tokens.counted(), limit5h), detail::rollingLine(recent, now, fiveHours)};
    Meter second{L"直近 7 日", percentOf(week.tokens.counted(), options.limit7d), detail::rollingLine(week, now, sevenDays)};
    bool fromQuota = false;
    if (quota) {
        if (const auto percent = detail::quotaPercent(*quota, limit5h)) {
            first.percent = detail::afterReset(percent, quota->primary.resetAt, now);
            first.detail = detail::resetLine(quota->primary.resetAt, now); // Nothing where the file names no reset.
            fromQuota = true;
        }
        if (quota->secondary.usedPercent) {
            second.percent = detail::afterReset(quota->secondary.usedPercent, quota->secondary.resetAt, now);
            second.detail = detail::resetLine(quota->secondary.resetAt, now);
            fromQuota = true;
        }
    }
    if (!stats.files && !fromQuota) {
        // No log at all: nothing is known, which is not the same as nothing used.
        first.percent = second.percent = std::nullopt;
        first.detail = second.detail = L"";
        shown.panel.notes.emplace_back(noLogNote);
    }
    shown.percent = first.percent;
    shown.panel.meters = {first, second};
    if (stats.files) {
        shown.panel.facts.push_back(L"5 時間: " + tokensText(recent.tokens));
        shown.panel.facts.push_back(L"7 日: " + tokensText(week.tokens));
    }
    std::wstring plan = L"プラン: " + std::wstring(claudePlanName(options.plan));
    if (options.limit5h) plan += L"（5 時間の上限 " + compactCount(options.limit5h) + L"）";
    else if (limit5h) plan += L"（非公式の目安 " + compactCount(limit5h) + L"）";
    else plan += L"（5 時間の上限は未設定）";
    shown.panel.facts.push_back(std::move(plan));
    if (stats.files && !options.limit7d && !second.percent) shown.panel.notes.emplace_back(L"7 日の割合は、設定で上限を入れると表示します");
    detail::closing(shown.panel, fromQuota, stats);
    return shown;
}

// Codex. The service's own figures stand in the log; where a log has none, the tokens are held against the limits set.
struct CodexOptions {
    std::uint64_t limit5h{}, limit7d{}; // Tokens; 0: none set.
    bool operator==(const CodexOptions&) const = default;
};
namespace detail {
inline std::wstring windowTitle(const std::optional<double>& windowMinutes, std::wstring_view otherwise) {
    if (!windowMinutes) return std::wstring(otherwise);
    const auto hours = static_cast<long long>(std::llround(*windowMinutes / 60.0));
    if (hours >= 24 && hours % 24 == 0) return std::to_wstring(hours / 24) + L" 日の枠";
    return std::to_wstring(std::max(1LL, hours)) + L" 時間の枠";
}
}
inline Shown codexShown(const std::vector<Event>& events, const std::optional<RateLimits>& limits,
    const std::optional<Quota>& quota, const CodexOptions& options, Seconds now, const ScanStats& stats = {}) {
    const auto recent = sumWindow(events, now, fiveHours), week = sumWindow(events, now, sevenDays);
    Shown shown;
    Meter first{L"5 時間の枠", percentOf(recent.tokens.counted(), options.limit5h), detail::rollingLine(recent, now, fiveHours)};
    Meter second{L"7 日の枠", percentOf(week.tokens.counted(), options.limit7d), detail::rollingLine(week, now, sevenDays)};
    const auto take = [&](Meter& meter, const RateWindow& window, std::wstring_view title) {
        if (!window.usedPercent) return false;
        meter.title = detail::windowTitle(window.windowMinutes, title);
        meter.percent = detail::afterReset(window.usedPercent, window.resetsAt, now);
        meter.detail = detail::resetLine(window.resetsAt, now);
        return true;
    };
    bool reported = false;
    if (limits) {
        reported = take(first, limits->primary, first.title);
        reported = take(second, limits->secondary, second.title) || reported;
    }
    bool fromQuota = false;
    if (quota) {
        if (const auto percent = detail::quotaPercent(*quota, options.limit5h)) {
            first.percent = detail::afterReset(percent, quota->primary.resetAt, now);
            first.detail = detail::resetLine(quota->primary.resetAt, now); // Nothing where the file names no reset.
            fromQuota = true;
        }
        if (quota->secondary.usedPercent) {
            second.percent = detail::afterReset(quota->secondary.usedPercent, quota->secondary.resetAt, now);
            second.detail = detail::resetLine(quota->secondary.resetAt, now);
            fromQuota = true;
        }
    }
    const bool nothing = !stats.files && !fromQuota && !reported;
    if (nothing) {
        first.percent = second.percent = std::nullopt;
        first.detail = second.detail = L"";
        shown.panel.notes.emplace_back(noLogNote);
    }
    shown.percent = first.percent;
    shown.panel.meters = {first, second};
    if (stats.files) {
        shown.panel.facts.push_back(L"5 時間: " + tokensText(recent.tokens));
        shown.panel.facts.push_back(L"7 日: " + tokensText(week.tokens));
    }
    if (reported && limits->seen <= now)
        shown.panel.facts.push_back(L"Codex が記録した値（" + (now - limits->seen < minute ? std::wstring(L"たった今") :
            countdownText(now - limits->seen) + L"前") + L"）");
    else if (!nothing && !reported && !fromQuota && !first.percent)
        shown.panel.notes.emplace_back(L"記録に上限の値がありません。設定で上限を入れると割合を表示します");
    detail::closing(shown.panel, fromQuota, stats);
    return shown;
}

// Antigravity. It keeps no usage that may be read, so the figures come from a file the user writes. Of its own
// folder only how many files were written lately is counted; none of them is opened.
struct Activity {
    std::size_t recent{}, week{}; // Files written in the last 5 hours and 7 days.
    bool partial{};
    bool operator==(const Activity&) const = default;
};
struct AntigravityOptions {
    std::uint64_t limit{};  // Tokens, for a file with usedTokens and no limitTokens; 0: none set.
    int windowHours{5};     // How long a window of the plan is: an older file tells of a window that is over.
    bool operator==(const AntigravityOptions&) const = default;
};
inline constexpr std::array<std::wstring_view, 3> quotaGuide{
    L"quota.json をこのプラグインのデータフォルダーに置くか、設定でパスを指定すると表示します",
    L"例: {\"usedPercent\": 42, \"resetAt\": \"2026-01-01T05:00:00Z\"}",
    L"任意: usedTokens, limitTokens, sessions, models[{name, usedPercent, resetAt}]",
};
// quotaAge: how long ago the file was written, where that is known.
inline Shown antigravityShown(const std::optional<Quota>& quota, const std::optional<Seconds>& quotaAge,
    const std::optional<Activity>& activity, const AntigravityOptions& options, Seconds now) {
    Shown shown;
    Meter first{L"使用量", std::nullopt, L"quota.json がありません"};
    if (quota) {
        first.percent = detail::quotaPercent(*quota, options.limit);
        if (!first.percent)
            for (const auto& model : quota->models)
                if (!first.percent || *model.gauge.usedPercent > *first.percent) first.percent = model.gauge.usedPercent;
        first.percent = detail::afterReset(first.percent, quota->primary.resetAt, now);
        first.detail = quota->primary.resetAt ? detail::resetLine(quota->primary.resetAt, now)
            : L"枠は " + std::to_wstring(options.windowHours) + L" 時間（設定）";
        if (!first.percent) first.detail = L"quota.json に割合を出せる値がありません";
    }
    shown.percent = first.percent;
    shown.panel.meters.push_back(first);
    if (quota) {
        if (quota->secondary.usedPercent)
            shown.panel.meters.push_back({L"2 つ目の枠", detail::afterReset(quota->secondary.usedPercent, quota->secondary.resetAt, now),
                detail::resetLine(quota->secondary.resetAt, now)});
        for (std::size_t i = 0; i < quota->models.size(); ++i) {
            const auto& model = quota->models[i];
            shown.panel.meters.push_back({model.name.empty() ? L"モデル " + std::to_wstring(i + 1) : model.name,
                detail::afterReset(model.gauge.usedPercent, model.gauge.resetAt, now), detail::resetLine(model.gauge.resetAt, now)});
        }
        if (quota->usedTokens) {
            std::wstring tokens = L"トークン: " + compactCount(*quota->usedTokens);
            if (const auto limit = quota->limitTokens.value_or(0) ? *quota->limitTokens : options.limit)
                tokens += L" / " + compactCount(limit);
            shown.panel.facts.push_back(std::move(tokens));
        }
        if (quota->sessions) shown.panel.facts.push_back(L"セッション: " + std::to_wstring(*quota->sessions));
        if (quotaAge && *quotaAge > static_cast<Seconds>(options.windowHours) * hour)
            shown.panel.notes.push_back(L"quota.json は " + countdownText(*quotaAge) + L"前の値です。枠の " +
                std::to_wstring(options.windowHours) + L" 時間より古いため、今の使用量とは違うことがあります");
    }
    if (activity)
        shown.panel.facts.push_back(L"更新されたファイル: 5 時間 " + std::to_wstring(activity->recent) + L" 件・7 日 " +
            std::to_wstring(activity->week) + (activity->partial ? L" 件以上" : L" 件"));
    if (!quota)
        for (const auto line : quotaGuide) shown.panel.notes.emplace_back(line);
    detail::closing(shown.panel, false, {});
    return shown;
}

// Unified multi-service display state and helpers.
enum class Service : std::size_t { claude = 0, codex = 1, antigravity = 2 };
enum class TopbarMode { combined, separate, activeOnly };
struct AllShown {
    Shown claude, codex, antigravity;
    const Shown& of(Service service) const {
        return service == Service::claude ? claude : service == Service::codex ? codex : antigravity;
    }
    bool operator==(const AllShown&) const = default;
};

inline std::optional<double> summaryPercent(const AllShown& all) {
    std::optional<double> highest;
    for (const auto& candidate : {all.claude.percent, all.codex.percent, all.antigravity.percent}) {
        if (!candidate || !std::isfinite(*candidate)) continue;
        if (!highest || *candidate > *highest) highest = *candidate;
    }
    return highest;
}

inline std::wstring overviewLine(const Shown& shown) {
    if (shown.panel.meters.empty()) return {};
    const auto& first = shown.panel.meters[0];
    std::vector<std::wstring> parts;
    if (!first.detail.empty()) {
        parts.push_back(first.detail);
    } else if (std::find(shown.panel.notes.begin(), shown.panel.notes.end(), std::wstring(noLogNote)) !=
        shown.panel.notes.end()) {
        parts.emplace_back(noLogNote);
    }
    if (shown.panel.meters.size() >= 2 && shown.panel.meters[1].percent) {
        parts.push_back(shown.panel.meters[1].title + L" " + percentText(shown.panel.meters[1].percent));
    }
    std::wstring line;
    for (const auto& part : parts) {
        if (!line.empty()) line += L"・";
        line += part;
    }
    if (line.size() > 128) {
        line.resize(128);
        if (!line.empty() && line.back() >= 0xD800 && line.back() <= 0xDBFF) line.pop_back();
    }
    return line;
}

// ---- Files ----

namespace fs = std::filesystem;

struct ScanLimits {
    std::size_t entries = 20000;           // Files and folders looked at in one pass.
    std::size_t files = 400;               // Logs kept, the most recently written first.
    int depth = 6;                         // Folders below the one given.
    std::uintmax_t bytes = 256ull << 20;   // Read in one pass. What is left is read in the next.
    std::size_t line = std::size_t{1} << 20; // A longer line is passed over.
    std::size_t events = 200000;
};

namespace detail {
template <class Text>
bool nameHolds(const Text& name, std::string_view word) {
    if (name.size() < word.size()) return false;
    for (std::size_t at = 0; at + word.size() <= name.size(); ++at) {
        std::size_t matched = 0;
        while (matched < word.size()) {
            auto c = name[at + matched];
            if (c >= 'A' && c <= 'Z') c = static_cast<decltype(c)>(c - 'A' + 'a');
            if (c != static_cast<decltype(c)>(word[matched])) break;
            ++matched;
        }
        if (matched == word.size()) return true;
    }
    return false;
}
template <class Text>
bool nameEnds(const Text& name, std::string_view ending) {
    if (name.size() < ending.size()) return false;
    const Text tail(name.end() - static_cast<std::ptrdiff_t>(ending.size()), name.end());
    return nameHolds(tail, ending);
}
}

// A file that by its name may hold a login, a key or a cookie. Such a file is never opened, whatever its content.
inline bool secretName(const fs::path& file) {
    const auto name = file.filename().native();
    for (const std::string_view word : {"credential", "auth", "token", "secret", "cookie", "password", "passwd", "key", ".env"})
        if (detail::nameHolds(name, word)) return true;
    return false;
}
inline bool logName(const fs::path& file) { return detail::nameEnds(file.filename().native(), ".jsonl") && !secretName(file); }
inline bool quotaName(const fs::path& file) { return detail::nameEnds(file.filename().native(), ".json") && !secretName(file); }

// Calls visit(entry) for each ordinary file below root, without following a link or a junction. False when the
// pass was cut short by the limits or by cancel.
template <class Visit>
bool eachFile(const fs::path& root, const ScanLimits& limits, const std::atomic<bool>& cancel, Visit&& visit) {
    std::vector<std::pair<fs::path, int>> pending;
    pending.emplace_back(root, 0);
    std::size_t looked = 0;
    while (!pending.empty()) {
        const auto [folder, depth] = std::move(pending.back());
        pending.pop_back();
        std::error_code error;
        fs::directory_iterator entry(folder, fs::directory_options::skip_permission_denied, error);
        for (; !error && entry != fs::directory_iterator(); entry.increment(error)) {
            if (cancel.load()) return false;
            if (++looked > limits.entries) return false;
            std::error_code failed;
            const auto status = entry->symlink_status(failed);
            if (failed) continue;
            if (fs::is_directory(status)) {
                if (depth < limits.depth) pending.emplace_back(entry->path(), depth + 1);
            } else if (fs::is_regular_file(status)) {
                visit(*entry);
            }
        }
    }
    return true;
}

// How long ago a file was written. The clock of the files need not be that of the events, so only the difference
// is taken.
inline Seconds ageOf(fs::file_time_type written) {
    return std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - written).count();
}

struct Found {
    std::vector<Event> events;        // Of the last 7 days, each message once.
    std::optional<RateLimits> limits; // The newest that a line told.
    ScanStats stats;
};

// The logs below one folder. A file is read once and after that only where it has grown, so a pass over logs that
// did not change opens nothing.
class Logs {
public:
    explicit Logs(Dialect dialect, ScanLimits limits = {}) : dialect_(dialect), limits_(limits) {}

    Found collect(const fs::path& root, Seconds now, const std::atomic<bool>& cancel) {
        struct Candidate {
            fs::path path;
            std::uintmax_t size{};
            fs::file_time_type written{};
        };
        Found found;
        std::vector<Candidate> candidates;
        found.stats.partial = !eachFile(root, limits_, cancel, [&](const fs::directory_entry& entry) {
            if (!logName(entry.path())) return;
            std::error_code error;
            const auto written = entry.last_write_time(error);
            if (error || ageOf(written) > sevenDays + hour) return;
            const auto size = entry.file_size(error);
            if (!error) candidates.push_back({entry.path(), size, written});
        });
        std::sort(candidates.begin(), candidates.end(),
            [](const Candidate& a, const Candidate& b) { return a.written > b.written; });
        if (candidates.size() > limits_.files) {
            candidates.resize(limits_.files);
            found.stats.partial = true;
        }
        for (auto& entry : files_) entry.second.present = false;
        std::uintmax_t budget = limits_.bytes;
        for (const auto& candidate : candidates) {
            if (cancel.load()) break;
            auto& file = files_[mark(std::string_view(reinterpret_cast<const char*>(candidate.path.native().data()),
                candidate.path.native().size() * sizeof(fs::path::value_type)))];
            if (candidate.size < file.offset) file = File{}; // Written anew.
            file.present = true;
            if (candidate.size != file.size || candidate.written != file.written || file.unfinished) {
                file.unfinished = !read(candidate.path, file, budget, cancel);
                if (file.unfinished) found.stats.partial = true;
                file.size = candidate.size;
                file.written = candidate.written;
            }
        }
        // Not while cancelled: the files that were not reached are still there.
        if (!cancel.load()) std::erase_if(files_, [](const auto& entry) { return !entry.second.present; });
        std::optional<RateLimits> newest;
        for (auto& entry : files_) {
            auto& file = entry.second;
            std::erase_if(file.events, [&](const Event& event) { return event.at <= now - sevenDays; });
            found.events.insert(found.events.end(), file.events.begin(), file.events.end());
            if (file.limits && (!newest || file.limits->seen > newest->seen)) newest = file.limits;
        }
        found.events = distinct(std::move(found.events));
        if (found.events.size() > limits_.events) {
            std::sort(found.events.begin(), found.events.end(), [](const Event& a, const Event& b) { return a.at > b.at; });
            found.events.resize(limits_.events);
            found.stats.partial = true;
        }
        found.limits = newest;
        found.stats.files = files_.size();
        return found;
    }
    std::size_t opened() const { return opened_; } // Files opened so far, over all passes.

private:
    struct File {
        std::uintmax_t size{}, offset{}; // offset: behind the last whole line that was read.
        fs::file_time_type written{};
        std::vector<Event> events;
        std::optional<RateLimits> limits;
        bool present{}, unfinished{};
    };
    void take(std::string_view line, File& file) const {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const auto sample = readLine(line, dialect_);
        if (!sample) return;
        if (sample->tokens.any()) file.events.push_back({sample->at, sample->tokens, sample->id});
        if (sample->limits && (!file.limits || sample->limits->seen >= file.limits->seen)) file.limits = sample->limits;
    }
    // True when the file was read to its end, as far as it has whole lines.
    bool read(const fs::path& path, File& file, std::uintmax_t& budget, const std::atomic<bool>& cancel) {
        std::ifstream input(path, std::ios::binary);
        if (!input) return true; // Gone or not readable: nothing to come back for.
        ++opened_;
        input.seekg(static_cast<std::streamoff>(file.offset));
        std::string carry; // The part of a line that an earlier block ended in.
        bool passing = false; // Inside a line that is too long.
        std::uintmax_t start = file.offset; // Of the block in the file.
        std::vector<char> block(64 * 1024);
        while (input) {
            if (!budget || cancel.load()) return false;
            input.read(block.data(), static_cast<std::streamsize>(block.size()));
            const auto got = static_cast<std::size_t>(input.gcount());
            if (!got) break;
            budget -= std::min<std::uintmax_t>(budget, got);
            const std::string_view bytes(block.data(), got);
            std::size_t from = 0;
            for (;;) {
                const auto end = bytes.find('\n', from);
                if (end == std::string_view::npos) break;
                if (passing) {
                    passing = false;
                } else if (carry.empty()) {
                    if (end - from <= limits_.line) take(bytes.substr(from, end - from), file);
                } else {
                    carry.append(bytes.substr(from, end - from));
                    if (carry.size() <= limits_.line) take(carry, file);
                }
                carry.clear();
                from = end + 1;
                file.offset = start + from;
            }
            if (!passing) {
                carry.append(bytes.substr(from));
                if (carry.size() > limits_.line) {
                    carry.clear();
                    passing = true;
                }
            }
            start += got;
        }
        return true;
    }

    Dialect dialect_;
    ScanLimits limits_;
    std::unordered_map<std::uint64_t, File> files_; // By a number made from the path; the path is not kept.
    std::size_t opened_{};
};

// How many files below a folder were written lately. None is opened.
inline Activity countActivity(const fs::path& root, const std::atomic<bool>& cancel, ScanLimits limits = {}) {
    Activity activity;
    activity.partial = !eachFile(root, limits, cancel, [&](const fs::directory_entry& entry) {
        std::error_code error;
        const auto written = entry.last_write_time(error);
        if (error) return;
        const Seconds age = ageOf(written);
        if (age < 0 || age > sevenDays) return;
        ++activity.week;
        if (age <= fiveHours) ++activity.recent;
    });
    return activity;
}

// A quota file as it is, where it is an ordinary .json file of at most 64 KiB whose name tells of no credential.
struct QuotaFile {
    Quota quota;
    Seconds age{}; // Since it was written.
};
inline constexpr std::uintmax_t quotaBytes = 64 * 1024;
namespace detail {
inline std::optional<std::pair<std::string, Seconds>> readQuotaText(const fs::path& file) {
    if (file.empty() || !file.is_absolute() || !quotaName(file)) return std::nullopt;
    std::error_code error;
    if (!fs::is_regular_file(fs::status(file, error)) || error) return std::nullopt;
    const auto size = fs::file_size(file, error);
    if (error || size > quotaBytes) return std::nullopt;
    const auto written = fs::last_write_time(file, error);
    if (error) return std::nullopt;
    std::ifstream input(file, std::ios::binary);
    if (!input) return std::nullopt;
    std::string text(static_cast<std::size_t>(quotaBytes) + 1, '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(input.gcount()));
    if (text.size() > quotaBytes) return std::nullopt; // It grew meanwhile.
    return std::pair<std::string, Seconds>{std::move(text), std::max<Seconds>(0, ageOf(written))};
}
}
inline std::optional<QuotaFile> loadQuota(const fs::path& file) {
    const auto raw = detail::readQuotaText(file);
    if (!raw) return std::nullopt;
    auto quota = parseQuota(raw->first);
    if (!quota) return std::nullopt;
    return QuotaFile{std::move(*quota), raw->second};
}
// The file the settings name, or quota.json in the folder the application gives the plugin.
inline std::optional<QuotaFile> findQuota(const fs::path& named, const fs::path& dataFolder) {
    if (!named.empty()) return loadQuota(named);
    if (dataFolder.empty()) return std::nullopt;
    return loadQuota(dataFolder / "quota.json");
}

struct QuotaBundleFile {
    QuotaBundle quotas;
    Seconds age{}; // Since it was written.
};
inline std::optional<QuotaBundleFile> loadQuotaBundle(const fs::path& file) {
    const auto raw = detail::readQuotaText(file);
    if (!raw) return std::nullopt;
    auto quotas = parseQuotaBundle(raw->first);
    if (!quotas) return std::nullopt;
    return QuotaBundleFile{std::move(*quotas), raw->second};
}
inline std::optional<QuotaBundleFile> findQuotaBundle(const fs::path& named, const fs::path& dataFolder) {
    if (!named.empty()) return loadQuotaBundle(named);
    if (dataFolder.empty()) return std::nullopt;
    return loadQuotaBundle(dataFolder / "quota.json");
}
}
