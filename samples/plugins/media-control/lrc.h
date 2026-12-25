#pragma once
// An .lrc file as lines with their times: the bytes into text, and the text into lines. What is broken is left
// out line by line, and every size has a limit, for the file is whatever lies in the folder.
#include <windows.h>
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

inline constexpr size_t lrcBytes = 1024 * 1024; // A larger file is not read.
inline constexpr size_t lrcLines = 2000;        // Lines that are kept, after each time tag became one.
inline constexpr size_t lrcLineUnits = 1024;    // A longer line of the file is cut here.
inline constexpr size_t lrcTags = 32;           // Time tags of one line.
inline constexpr long long lrcOffsetMost = 10 * 60 * 1000;

struct LyricLine {
    long long at = 0;  // Milliseconds from the start of the track.
    std::wstring text; // Empty where nothing is sung.
    bool operator==(const LyricLine&) const = default;
};
struct Lyrics {
    bool synced = false;
    std::vector<LyricLine> lines; // By time when synced, otherwise as in the file.
};

// UTF-8 with or without a byte order mark, or UTF-16 with one. Nothing for anything else.
inline std::optional<std::wstring> decodeLyrics(std::string_view bytes) {
    std::wstring text;
    const bool little = bytes.starts_with("\xFF\xFE"), big = bytes.starts_with("\xFE\xFF");
    if (little || big) {
        bytes.remove_prefix(2);
        if (bytes.size() % 2) return std::nullopt;
        text.resize(bytes.size() / 2);
        for (size_t index = 0; index < text.size(); ++index) {
            const auto first = static_cast<unsigned char>(bytes[2 * index]),
                second = static_cast<unsigned char>(bytes[2 * index + 1]);
            text[index] = static_cast<wchar_t>(little ? first | second << 8 : first << 8 | second);
        }
    } else {
        if (bytes.starts_with("\xEF\xBB\xBF")) bytes.remove_prefix(3);
        if (bytes.empty()) return text;
        if (bytes.size() > lrcBytes) return std::nullopt;
        const int count = static_cast<int>(bytes.size());
        const int units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), count, nullptr, 0);
        if (!units) return std::nullopt;
        text.resize(static_cast<size_t>(units));
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), count, text.data(), units);
    }
    // UTF-16 without its mark reads as UTF-8 full of zeros.
    if (text.find(L'\0') != std::wstring::npos) return std::nullopt;
    return text;
}

namespace lrc {
inline bool digit(wchar_t character) { return character >= L'0' && character <= L'9'; }
inline std::wstring_view trimmed(std::wstring_view text) {
    while (!text.empty() && (text.front() == L' ' || text.front() == L'\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\t')) text.remove_suffix(1);
    return text;
}
// Takes up to `most` digits from the front; nothing when there is none or there are more.
inline std::optional<long long> digits(std::wstring_view& text, size_t most, size_t* count = nullptr) {
    long long value = 0;
    size_t taken = 0;
    while (taken < text.size() && digit(text[taken])) {
        if (taken >= most) return std::nullopt;
        value = value * 10 + (text[taken++] - L'0');
    }
    if (!taken) return std::nullopt;
    text.remove_prefix(taken);
    if (count) *count = taken;
    return value;
}
// "mm:ss", "mm:ss.xx" or "mm:ss.xxx", as milliseconds. A colon before the fraction is accepted too.
inline std::optional<long long> time(std::wstring_view text) {
    text = trimmed(text);
    const auto minutes = digits(text, 4);
    if (!minutes || text.empty() || text.front() != L':') return std::nullopt;
    text.remove_prefix(1);
    const auto seconds = digits(text, 2);
    if (!seconds || *seconds >= 60) return std::nullopt;
    long long fraction = 0;
    if (!text.empty()) {
        if (text.front() != L'.' && text.front() != L':') return std::nullopt;
        text.remove_prefix(1);
        size_t count = 0;
        const auto part = digits(text, 3, &count);
        if (!part || !text.empty()) return std::nullopt;
        fraction = *part * (count == 1 ? 100 : count == 2 ? 10 : 1);
    }
    return (*minutes * 60 + *seconds) * 1000 + fraction;
}
// The names of the tags that describe the file, such as "[ar:...]".
inline bool describes(std::wstring_view key) {
    for (const std::wstring_view known : {L"ti", L"ar", L"al", L"au", L"la", L"lr", L"by", L"offset", L"re", L"tool",
             L"ve", L"length"})
        if (CompareStringOrdinal(key.data(), static_cast<int>(key.size()), known.data(), static_cast<int>(known.size()),
                TRUE) == CSTR_EQUAL)
            return true;
    return false;
}
// The times of single words, "<mm:ss.xx>", are not shown.
inline std::wstring withoutWordTimes(std::wstring_view text) {
    std::wstring result;
    for (size_t index = 0; index < text.size(); ++index) {
        if (text[index] == L'<') {
            const size_t close = text.find(L'>', index + 1);
            if (close != std::wstring_view::npos && close - index <= 12 && time(text.substr(index + 1, close - index - 1))) {
                index = close;
                continue;
            }
        }
        result += text[index];
    }
    return std::wstring(trimmed(result));
}
}

// A line that begins with a time which cannot be read is left out. "[offset:+n]" moves every line n milliseconds
// earlier, "-n" later, as Wikipedia's article "LRC (file format)" describes it. Lines without a time are kept only
// when no line has one.
inline Lyrics parseLrc(std::wstring_view text) {
    Lyrics timed, plain;
    long long offset = 0;
    while (!text.empty()) {
        const size_t end = text.find_first_of(L"\r\n");
        std::wstring_view line = text.substr(0, end);
        size_t taken = end == std::wstring_view::npos ? text.size() : end + 1;
        if (end != std::wstring_view::npos && text[end] == L'\r' && taken < text.size() && text[taken] == L'\n') ++taken;
        text.remove_prefix(taken);
        if (line.size() > lrcLineUnits) {
            size_t cut = lrcLineUnits;
            if (line[cut - 1] >= 0xD800 && line[cut - 1] <= 0xDBFF) --cut;
            line = line.substr(0, cut);
        }
        line = lrc::trimmed(line);

        std::vector<long long> times;
        bool broken = false, about = false;
        while (!line.empty() && line.front() == L'[') {
            const size_t close = line.find(L']');
            if (close == std::wstring_view::npos) {
                broken = times.empty() && line.size() > 1 && lrc::digit(line[1]);
                break;
            }
            const auto inside = lrc::trimmed(line.substr(1, close - 1));
            if (!inside.empty() && lrc::digit(inside.front())) {
                const auto at = lrc::time(inside);
                if (at) {
                    if (times.size() < lrcTags) times.push_back(*at);
                    line.remove_prefix(close + 1);
                    continue;
                }
                // What starts a line is meant as a time; after one, "[2x]" can be part of the words.
                broken = times.empty() || inside.find(L':') != std::wstring_view::npos;
                break;
            }
            const size_t colon = inside.find(L':');
            if (times.empty() && colon != std::wstring_view::npos && line.back() == L']' &&
                lrc::describes(inside.substr(0, colon))) {
                about = true;
                if (colon == 6 && CompareStringOrdinal(inside.data(), 6, L"offset", 6, TRUE) == CSTR_EQUAL) {
                    auto value = lrc::trimmed(inside.substr(colon + 1));
                    const bool negative = !value.empty() && value.front() == L'-';
                    if (negative || (!value.empty() && value.front() == L'+')) value.remove_prefix(1);
                    const auto amount = lrc::digits(value, 9);
                    if (amount && value.empty() && *amount <= lrcOffsetMost) offset = negative ? -*amount : *amount;
                }
            }
            break;
        }
        if (broken || about) continue;
        const auto words = lrc::withoutWordTimes(line);
        if (!times.empty()) {
            for (const auto at : times)
                if (timed.lines.size() < lrcLines) timed.lines.push_back({at, words});
        } else if (plain.lines.size() < lrcLines &&
            (!words.empty() || (!plain.lines.empty() && !plain.lines.back().text.empty()))) {
            plain.lines.push_back({0, words}); // One empty line between verses is kept.
        }
    }
    if (timed.lines.empty()) {
        while (!plain.lines.empty() && plain.lines.back().text.empty()) plain.lines.pop_back();
        return plain;
    }
    for (auto& line : timed.lines) line.at = std::max(0LL, line.at - offset);
    std::stable_sort(timed.lines.begin(), timed.lines.end(),
        [](const LyricLine& left, const LyricLine& right) { return left.at < right.at; });
    timed.synced = true;
    return timed;
}

// The line that is being sung at this position: none before the first one.
inline std::optional<size_t> lineAt(const Lyrics& lyrics, long long position) {
    const auto after = std::upper_bound(lyrics.lines.begin(), lyrics.lines.end(), position,
        [](long long at, const LyricLine& line) { return at < line.at; });
    if (after == lyrics.lines.begin()) return std::nullopt;
    return static_cast<size_t>(after - lyrics.lines.begin()) - 1;
}
