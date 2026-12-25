#pragma once
// The .lrc file of a track in the folder the user chose. The names come from what a player says, so they are made
// into plain file names, and a file that turns out to lie outside the folder, through a link, is not read.
// Nothing is ever written.
#include "lrc.h"
#include <memory>

// What a name from a player becomes as part of a file name: no separators, streams or control characters.
inline std::wstring fileStem(std::wstring_view name) {
    std::wstring stem;
    for (const wchar_t character : lrc::trimmed(name))
        stem += character < 0x20 || character == 0x7F || std::wstring_view(L"<>:\"/\\|?*").find(character) !=
            std::wstring_view::npos ? L'_' : character;
    if (stem.find_first_not_of(L'.') == std::wstring::npos) std::fill(stem.begin(), stem.end(), L'_');
    return stem;
}

// Windows keeps these names for devices, whatever follows their first dot.
inline bool deviceName(std::wstring_view name) {
    name = name.substr(0, name.find(L'.'));
    while (!name.empty() && name.back() == L' ') name.remove_suffix(1);
    const auto is = [&](std::wstring_view other) {
        return CompareStringOrdinal(name.data(), static_cast<int>(name.size()), other.data(),
            static_cast<int>(other.size()), TRUE) == CSTR_EQUAL;
    };
    for (const std::wstring_view device : {L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"})
        if (is(device)) return true;
    if (name.size() != 4) return false;
    const auto number = name.back();
    name.remove_suffix(1);
    return (is(L"COM") || is(L"LPT")) &&
        (lrc::digit(number) || number == L'\u00B9' || number == L'\u00B2' || number == L'\u00B3');
}

// A file name of at most 255 units, which is what NTFS allows.
inline std::wstring lyricsName(std::wstring stem) {
    constexpr std::wstring_view extension = L".lrc";
    constexpr size_t most = 255 - 4;
    if (deviceName(stem)) stem.insert(std::min(stem.find(L'.'), stem.size()), 1, L'_');
    if (stem.size() > most) stem.resize(stem[most - 1] >= 0xD800 && stem[most - 1] <= 0xDBFF ? most - 1 : most);
    return stem.append(extension);
}

// "artist - title.lrc", then "title.lrc". None without a title.
inline std::vector<std::wstring> lyricsNames(std::wstring_view artist, std::wstring_view title) {
    const auto song = fileStem(title), singer = fileStem(artist);
    if (song.empty()) return {};
    std::vector<std::wstring> names;
    if (!singer.empty()) names.push_back(lyricsName(singer + L" - " + song));
    names.push_back(lyricsName(song));
    return names;
}

// The setting as a full path, with the quotes of "Copy as path" taken off. Empty when it is not one.
inline std::wstring lyricsFolder(std::wstring_view typed) {
    typed = lrc::trimmed(typed);
    if (typed.size() > 1 && typed.front() == L'"' && typed.back() == L'"')
        typed = lrc::trimmed(typed.substr(1, typed.size() - 2));
    const bool drive = typed.size() >= 3 && typed[1] == L':' && (typed[2] == L'\\' || typed[2] == L'/') &&
        ((typed[0] | 0x20) >= L'a' && (typed[0] | 0x20) <= L'z');
    const bool share = typed.size() > 2 && typed.starts_with(L"\\\\") && typed[2] != L'.' && typed[2] != L'?' &&
        typed[2] != L'\\';
    return drive || share ? std::wstring(typed) : std::wstring();
}

// Both as Windows names them once every link has been followed.
inline bool insideFolder(std::wstring_view folder, std::wstring_view file) {
    while (!folder.empty() && folder.back() == L'\\') folder.remove_suffix(1);
    return file.size() > folder.size() + 1 && file[folder.size()] == L'\\' &&
        CompareStringOrdinal(folder.data(), static_cast<int>(folder.size()), file.data(),
            static_cast<int>(folder.size()), TRUE) == CSTR_EQUAL;
}

enum class LyricsState {
    noFolder,   // None was chosen.
    badFolder,  // What was typed is not a full path, or there is no folder there.
    missing,    // Neither file is in it.
    unreadable, tooLarge, encoding, outside, empty,
    found,
    loading // Not read yet.
};
struct LyricsFile {
    LyricsState state = LyricsState::noFolder;
    Lyrics lyrics;
};

namespace lrc {
struct Handle {
    explicit Handle(HANDLE value) : value(value) {}
    ~Handle() {
        if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE value;
};
inline std::wstring finalPath(HANDLE file) {
    std::wstring path(512, L'\0');
    for (;;) {
        const DWORD units = GetFinalPathNameByHandleW(file, path.data(), static_cast<DWORD>(path.size()),
            FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!units) return {};
        const bool fitted = units < path.size();
        path.resize(units);
        if (fitted) return path;
    }
}
}

inline LyricsFile readLyrics(std::wstring_view typed, std::wstring_view artist, std::wstring_view title) {
    if (lrc::trimmed(typed).empty()) return {LyricsState::noFolder, {}};
    const auto chosen = lyricsFolder(typed);
    if (chosen.empty()) return {LyricsState::badFolder, {}};
    const lrc::Handle folder(CreateFileW(chosen.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
        nullptr));
    BY_HANDLE_FILE_INFORMATION about{};
    if (folder.value == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(folder.value, &about) ||
        !(about.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return {LyricsState::badFolder, {}};
    const auto root = lrc::finalPath(folder.value);
    if (root.empty()) return {LyricsState::badFolder, {}};

    // A file that cannot be opened from inside the folder is passed over for the next name. What was wrong with the
    // first of them is told when there is no other.
    LyricsState failed = LyricsState::missing;
    const auto passOver = [&](LyricsState why) {
        if (failed == LyricsState::missing) failed = why;
    };
    for (const auto& name : lyricsNames(artist, title)) {
        // The final path starts with \\?\, so neither its length nor the name is taken apart again.
        const auto path = root + (root.back() == L'\\' ? L"" : L"\\") + name;
        const lrc::Handle file(CreateFileW(path.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
            nullptr));
        if (file.value == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) passOver(LyricsState::unreadable);
            continue;
        }
        if (GetFileType(file.value) != FILE_TYPE_DISK) {
            passOver(LyricsState::unreadable);
            continue;
        }
        const auto real = lrc::finalPath(file.value);
        if (!insideFolder(root, real)) {
            passOver(LyricsState::outside);
            continue;
        }
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file.value, &size)) return {LyricsState::unreadable, {}};
        if (size.QuadPart > static_cast<long long>(lrcBytes)) return {LyricsState::tooLarge, {}};
        // One byte more than allowed shows that it has grown since.
        std::string bytes(lrcBytes + 1, '\0');
        size_t read = 0;
        for (DWORD part = 1; part && read < bytes.size(); read += part)
            if (!ReadFile(file.value, bytes.data() + read, static_cast<DWORD>(bytes.size() - read), &part, nullptr))
                return {LyricsState::unreadable, {}};
        if (read > lrcBytes) return {LyricsState::tooLarge, {}};
        const auto text = decodeLyrics(std::string_view(bytes).substr(0, read));
        if (!text) return {LyricsState::encoding, {}};
        LyricsFile result{LyricsState::found, parseLrc(*text)};
        if (result.lyrics.lines.empty()) result.state = LyricsState::empty;
        return result;
    }
    return {failed, {}};
}
