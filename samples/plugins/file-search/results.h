#pragma once
// What a search found, which of it may be opened, and the text a row shows. No window and no communication.
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct Found {
    std::wstring folder, name; // The folder has no backslash at its end: "C:", "C:\a", "\\server\share".
    bool directory = false;
    std::optional<unsigned long long> size, modified; // Bytes, and a FILETIME in UTC.
    friend bool operator==(const Found&, const Found&) = default;
};
inline constexpr size_t foundLimit = 50, pathUnits = 32767;

// One part of a path as Windows takes it. A trailing dot or space is refused: Windows drops it from a plain path,
// so opening such a name would open another file than the one that is listed.
inline bool usableName(std::wstring_view name) {
    if (name.empty() || name.size() > 255) return false;
    if (name.back() == L'.' || name.back() == L' ') return false; // "." and ".." too.
    return std::none_of(name.begin(), name.end(), [](wchar_t c) {
        return c < 32 || std::wstring_view(L"\\/:*?\"<>|").find(c) != std::wstring_view::npos;
    });
}

// A full path of a drive or of a share. Nothing relative, no address, no "shell:" name and no device path:
// only a path of one of these two forms is ever handed to the shell.
inline bool usableFolder(std::wstring_view folder) {
    if (folder.size() < 2 || folder.size() > pathUnits) return false;
    size_t start = 0, parts = 1;
    if (folder.starts_with(L"\\\\")) {
        start = 2;
        parts = 2; // The server and the share.
    } else {
        const wchar_t drive = folder[0];
        if (!((drive >= L'A' && drive <= L'Z') || (drive >= L'a' && drive <= L'z')) || folder[1] != L':') return false;
        if (folder.size() == 2) return true;
        if (folder[2] != L'\\') return false;
        start = 3;
        if (folder.size() == 3) return false;
    }
    size_t count = 0;
    for (size_t from = start;; ++count) {
        const size_t to = folder.find(L'\\', from);
        const auto part = folder.substr(from, to == std::wstring_view::npos ? to : to - from);
        if (!usableName(part)) return false; // "?" and "." are refused with it, so no "\\?\" and no "\\.\".
        if (to == std::wstring_view::npos) break;
        from = to + 1;
    }
    return count + 1 >= parts;
}

inline bool usable(const Found& found) { return usableFolder(found.folder) && usableName(found.name); }
inline std::wstring fullPath(const Found& found) { return found.folder + L"\\" + found.name; }

// Newest first; what has no date comes last. The same order whichever way the results were found.
inline void arrange(std::vector<Found>& items) {
    std::stable_sort(items.begin(), items.end(), [](const Found& left, const Found& right) {
        const auto a = left.modified.value_or(0), b = right.modified.value_or(0);
        if (a != b) return a > b;
        const int names = CompareStringOrdinal(left.name.c_str(), -1, right.name.c_str(), -1, TRUE);
        if (names != CSTR_EQUAL) return names == CSTR_LESS_THAN;
        return CompareStringOrdinal(left.folder.c_str(), -1, right.folder.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    if (items.size() > foundLimit) items.resize(foundLimit);
}

inline bool highSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
inline bool lowSurrogate(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

// Text the host takes: at most that many units, no control characters, no half of a surrogate pair. A name on
// disk may hold any of these, and a view with one in it would be refused and stop the plugin.
inline std::wstring plain(std::wstring_view text) {
    std::wstring result(text);
    for (size_t i = 0; i < result.size(); ++i) {
        wchar_t& c = result[i];
        if (c < 32 || c == 127) c = L' ';
        else if (highSurrogate(c) && i + 1 < result.size() && lowSurrogate(result[i + 1])) ++i;
        else if (highSurrogate(c) || lowSurrogate(c)) c = L'\uFFFD';
    }
    return result;
}
inline std::wstring cut(std::wstring_view text, size_t units) {
    auto result = plain(text);
    if (result.size() <= units) return result;
    size_t keep = units ? units - 1 : 0;
    if (keep && highSurrogate(result[keep - 1])) --keep;
    result.resize(keep);
    return result + L'\u2026';
}
// The same, keeping both ends: the drive of a folder and the folders nearest the file say the most.
inline std::wstring cutMiddle(std::wstring_view text, size_t units) {
    const auto whole = plain(text);
    if (whole.size() <= units) return whole;
    if (units < 8) return cut(whole, units);
    size_t head = 3, tail = whole.size() - (units - head - 1);
    if (highSurrogate(whole[head - 1])) --head;
    if (lowSurrogate(whole[tail])) ++tail;
    return whole.substr(0, head) + L'\u2026' + whole.substr(tail);
}

inline std::wstring sizeText(unsigned long long bytes) {
    if (bytes < 1024) return std::to_wstring(bytes) + L" B";
    const wchar_t* units[]{L"KB", L"MB", L"GB", L"TB"};
    double value = static_cast<double>(bytes) / 1024;
    size_t unit = 0;
    while (value >= 999.5 && unit + 1 < std::size(units)) {
        value /= 1024;
        ++unit;
    }
    wchar_t text[32]{};
    swprintf_s(text, value < 9.95 ? L"%.1f %s" : L"%.0f %s", value, units[unit]);
    return text;
}

inline std::wstring dateText(const SYSTEMTIME& local) {
    wchar_t text[32]{};
    swprintf_s(text, L"%04u/%02u/%02u %02u:%02u", local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute);
    return text;
}
// Empty when the time is not one Windows knows.
inline std::wstring localDateText(unsigned long long modified) {
    const FILETIME time{static_cast<DWORD>(modified), static_cast<DWORD>(modified >> 32)};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&time, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return {};
    return dateText(local);
}

inline std::wstring titleText(const Found& found) { return cut(found.name, 96); }
// The folder, the date and the size. The folder gives way first.
inline std::wstring detailText(const Found& found) {
    std::wstring rest;
    if (found.modified) {
        const auto date = localDateText(*found.modified);
        if (!date.empty()) rest += L" \u30FB " + date;
    }
    if (found.size && !found.directory) rest += L" \u30FB " + sizeText(*found.size);
    constexpr size_t units = 100;
    return cutMiddle(found.folder.size() == 2 ? found.folder + L"\\" : found.folder, units - rest.size()) + rest;
}

// The id of a row names the answer it came from, so that a row of an older list never opens what is at the same
// place in a newer one.
inline std::wstring rowId(unsigned generation, size_t index) {
    return L"g" + std::to_wstring(generation) + L"-" + std::to_wstring(index);
}
inline std::optional<size_t> rowIndex(std::wstring_view id, unsigned generation, size_t count) {
    for (size_t index = 0; index < count; ++index)
        if (id == rowId(generation, index)) return index;
    return std::nullopt;
}
