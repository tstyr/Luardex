#pragma once
// What es.exe, the command line program of voidtools' Everything, is given and what it prints. No Windows headers
// here: tests/portable builds this file.
//
// es reads its own command line (src/es.c of github.com/voidtools/ES): a word that starts with "-" or "/" is one
// of its switches, some of which write files or change Everything. Words are quoted, which keeps them from being
// read as switches by default, but es can be set up to drop the quotes first ("-argv"), so such words are refused.
#include "../workspace-bridge/json.h"

namespace everything {
inline constexpr std::size_t resultLimit = 8, titleUnits = 80, noteUnits = 160;
inline constexpr std::size_t queryLeast = 2, queryMost = 256, pathMost = 32767;

// The command line after the program's name for the words of a query, printing at most limit paths as UTF-8.
// Nothing for what is not searched: too short or long, a control character, a quote, or a word that es would
// read as a switch. Everything in this file that is typed stays one quoted word.
inline std::optional<std::u16string> searchArguments(std::u16string_view query, std::size_t limit) {
    if (query.size() < queryLeast || query.size() > queryMost || limit < 1 || limit > resultLimit) return std::nullopt;
    for (const char16_t c : query)
        if (c < 32 || c == 127 || c == u'"') return std::nullopt;
    std::u16string result = u"-cp 65001 -n " + bridge::digits(limit);
    bool any = false;
    for (std::size_t from = 0; from < query.size();) {
        if (query[from] == u' ' || query[from] == u'\u3000') {
            ++from;
            continue;
        }
        std::size_t end = from;
        while (end < query.size() && query[end] != u' ' && query[end] != u'\u3000') ++end;
        std::u16string_view word = query.substr(from, end - from);
        from = end;
        if (word.front() == u'-' || word.front() == u'/') return std::nullopt;
        // A backslash before the closing quote would escape it in one of the ways es reads a command line.
        while (!word.empty() && word.back() == u'\\') word.remove_suffix(1);
        if (word.empty()) continue;
        result += u" \"";
        result += word;
        result += u'"';
        any = true;
    }
    if (!any) return std::nullopt;
    return result;
}

struct Candidate {
    std::u16string id;          // "r0" to "r7".
    std::u16string title;       // The name of the file or folder, at most titleUnits.
    std::u16string description; // The folder it is in, at most noteUnits; its end is kept.
    std::u16string path;        // The whole path as printed, to open it.
};

// The end of a text in at most limit units, after "…" when something was left out.
inline std::u16string clippedEnd(std::u16string_view text, std::size_t limit) {
    if (text.size() <= limit) return std::u16string(text);
    std::size_t from = text.size() - (limit - 1);
    if (text[from] >= 0xDC00 && text[from] <= 0xDFFF) ++from;
    return u"\u2026" + std::u16string(text.substr(from));
}

// One path a line. A line that is not a whole path, such as a message or a column that es was set up to print,
// is left out, and so is one that is not UTF-8: its path would not be the right one.
inline std::vector<Candidate> parseResults(std::string_view output, std::size_t limit) {
    std::vector<Candidate> results;
    if (output.substr(0, 3) == "\xEF\xBB\xBF") output.remove_prefix(3);
    while (!output.empty() && results.size() < limit && results.size() < resultLimit) {
        const std::size_t end = output.find('\n');
        std::string_view line = output.substr(0, end);
        output.remove_prefix(end == std::string_view::npos ? output.size() : end + 1);
        while (!line.empty() && line.back() == '\r') line.remove_suffix(1); // "\r\n" written as text gives two.
        if (line.size() < 4 || line.size() > pathMost * 3) continue;

        std::u16string path, seen;
        bool readable = true;
        for (std::size_t at = 0; at < line.size();) {
            const auto c = bridge::nextUtf8(line, at);
            if (!c || *c < 32) {
                readable = false;
                break;
            }
            bridge::appendUtf16(path, *c);
            if (!bridge::unseen(*c)) bridge::appendUtf16(seen, *c);
        }
        const bool drive = path.size() > 3 && ((path[0] >= u'A' && path[0] <= u'Z') ||
            (path[0] >= u'a' && path[0] <= u'z')) && path[1] == u':' && path[2] == u'\\';
        const bool share = path.size() > 3 && path[0] == u'\\' && path[1] == u'\\' && path[2] != u'\\';
        if (!readable || path.size() > pathMost || (!drive && !share)) continue;

        while (seen.size() > 3 && seen.back() == u'\\') seen.pop_back();
        const std::size_t slash = seen.find_last_of(u'\\');
        std::u16string_view name = std::u16string_view(seen).substr(slash + 1), folder;
        if (slash != std::u16string::npos) folder = std::u16string_view(seen).substr(0, slash);
        if (name.empty()) continue;
        Candidate found;
        found.id = u"r" + bridge::digits(results.size());
        found.title = bridge::clipped(name, titleUnits);
        found.description = clippedEnd(folder, noteUnits);
        found.path = std::move(path);
        results.push_back(std::move(found));
    }
    return results;
}
}
