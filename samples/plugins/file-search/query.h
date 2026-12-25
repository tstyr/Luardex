#pragma once
// What was typed, turned into what each search takes. Every word has to be part of the name, as it is written:
// no symbol in it is an operator or a wildcard.
#include <string>
#include <string_view>
#include <vector>

struct Query {
    std::vector<std::wstring> words;
    // A word holds a character that no file name can have, so nothing can match and nothing is asked.
    bool impossible = false;
    friend bool operator==(const Query&, const Query&) = default;
};
inline constexpr size_t queryUnits = 128; // What the field of the host holds.

inline Query readQuery(std::wstring_view typed) {
    Query query;
    std::wstring word;
    const auto finish = [&] {
        if (!word.empty()) query.words.push_back(std::move(word));
        word.clear();
    };
    for (const wchar_t c : typed.substr(0, queryUnits)) {
        if (c <= 32 || c == 127 || c == 0x00A0 || c == 0x3000) {
            finish();
            continue;
        }
        if (std::wstring_view(L"\\/:*?\"<>|").find(c) != std::wstring_view::npos) query.impossible = true;
        word += c;
    }
    finish();
    if (query.impossible) query.words.clear();
    return query;
}

// Everything's search syntax: a space means "and", and quoting makes the signs in a word, such as "!", stand for
// themselves. The words hold no quote, wildcard, "|", "<" or ":" (readQuery), which quoting would not cover.
// https://www.voidtools.com/support/everything/searching/
inline std::wstring everythingSearch(const std::vector<std::wstring>& words) {
    std::wstring search;
    for (const auto& word : words) {
        if (!search.empty()) search += L' ';
        search += L'"' + word + L'"';
    }
    return search;
}

// For a LIKE of the Windows Search SQL inside a quoted literal: "%", "_" and "[" stand for themselves in
// brackets, and a quote is written twice.
// https://learn.microsoft.com/windows/win32/search/-search-sql-like
inline std::wstring likeLiteral(std::wstring_view word) {
    std::wstring result;
    for (const wchar_t c : word) {
        if (c == L'%' || c == L'_' || c == L'[') result += std::wstring(L"[") + c + L"]";
        else if (c == L'\'') result += L"''";
        else result += c;
    }
    return result;
}

// The columns are read in this order (windows_search.h). Only files and folders, not mail or other items.
inline std::wstring windowsSearchSql(const std::vector<std::wstring>& words) {
    std::wstring sql = L"SELECT TOP 50 System.ItemUrl, System.Size, System.DateModified, System.FileAttributes "
        L"FROM SystemIndex WHERE SCOPE='file:'";
    for (const auto& word : words) sql += L" AND System.FileName LIKE '%" + likeLiteral(word) + L"%'";
    return sql + L" ORDER BY System.DateModified DESC";
}
