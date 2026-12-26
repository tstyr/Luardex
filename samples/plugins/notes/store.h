#pragma once
// Where a sample keeps a small JSON file, and how it is replaced: written beside it first and then renamed over it,
// so that a stop on the way leaves either the old content or the new. A file that cannot be taken as it is gets
// another name and stays; nothing here deletes one. todo and github use this too.
#include "luardex_wire.h"
#include <cstdio>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>

namespace kept {
using winrt::Windows::Data::Json::JsonObject;

inline constexpr size_t fileLimit = 64 * 1024;

// Keeps WinRT, which save() uses, for as long as this lives. run() leaves its own apartment on return, so a program
// that saves after it declares one of these first, before whatever saves.
struct Apartment {
    Apartment() { winrt::init_apartment(); }
    ~Apartment() { winrt::uninit_apartment(); }
    Apartment(const Apartment&) = delete;
    Apartment& operator=(const Apartment&) = delete;
};

inline std::filesystem::path programPath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (!length) return {};
        if (length < path.size()) return path.substr(0, length);
        path.resize(path.size() * 2);
    }
}

// From a host that gives no folder (without "data-folder"), the place follows from where the program is. The
// application runs <profile>\plugins\<folder>\<program>; the files then go to <profile>\plugin-data\<id>, the folder
// such a host would give. Anywhere else, as through a link, it is "data" beside the program.
inline std::filesystem::path dataFolder(const std::filesystem::path& program, std::wstring_view id) {
    const auto folder = program.parent_path(), root = folder.parent_path();
    if (_wcsicmp(root.filename().c_str(), L"plugins") == 0) return root.parent_path() / L"plugin-data" / id;
    return folder / L"data";
}

// A copy that is on the disk when this returns true. A read-only source does not make the copy read-only.
inline bool copied(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (!CopyFileW(from.c_str(), to.c_str(), TRUE) || !SetFileAttributesW(to.c_str(), FILE_ATTRIBUTE_NORMAL)) return false;
    const HANDLE file = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const bool flushed = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    return flushed;
}

// Where this run keeps its files: the folder the host gave, or else the one above.
//
// What an earlier version kept in "data" beside the program, as it did when installed through a link, is copied into
// the given folder the first time: only while that folder does not exist, and all of it at once, by copying beside it
// and renaming. The files beside the program stay. If anything is in the way, this run goes on with them, and the next
// start tries again. Nothing is copied from a program directly under "plugins": what a package brought along is not
// the user's.
inline std::filesystem::path place(const std::filesystem::path& given, const std::filesystem::path& program,
    std::wstring_view id, std::initializer_list<std::wstring_view> names) {
    namespace fs = std::filesystem;
    const auto before = dataFolder(program, id);
    if (given.empty()) return before;
    if (before != program.parent_path() / L"data") return given;
    std::error_code error;
    if (fs::exists(given, error)) return given;
    if (error) return before;
    const auto moving = fs::path(given) += L"~moving"; // No id has a "~".
    // Also for what an earlier start left, stopped on the way. Only files written here are in it.
    const auto clear = [&] {
        std::error_code ignored;
        for (const auto name : names) fs::remove(moving / name, ignored);
        fs::remove(moving, ignored);
    };
    clear();
    bool any = false;
    for (const auto name : names) {
        const bool there = fs::exists(before / name, error);
        if (error) return before;
        if (!there) continue;
        any = true;
        fs::create_directories(moving, error);
        if (error || !copied(before / name, moving / name)) {
            clear();
            return before;
        }
    }
    if (!any || MoveFileExW(moving.c_str(), given.c_str(), MOVEFILE_WRITE_THROUGH)) return given;
    clear();
    return before;
}

enum class Load {
    empty,      // There is no file yet.
    loaded,     // It was read and taken.
    setAside,   // It could not be taken and has another name now; asideName() says which.
    unavailable // It is there and could not be read or moved away, so it must not be written over.
};

class File {
public:
    File(std::filesystem::path folder, std::wstring name, size_t limit = fileLimit)
        : folder_(std::move(folder)), name_(std::move(name)), limit_(limit) {}

    std::filesystem::path path() const { return folder_ / (name_ + L".json"); }
    std::filesystem::path temporary() const { return folder_ / (name_ + L".json.tmp"); }
    const std::wstring& asideName() const { return aside_; }
    // Where it is, once that is known. Only before it is first read or written.
    void keepIn(std::filesystem::path folder) { folder_ = std::move(folder); }

    // take: reads the content into its owner. False, or a throw, when it is not what was written here; it must
    // then have changed nothing.
    Load load(const std::function<bool(const JsonObject&)>& take) {
        std::string bytes;
        switch (read(bytes)) {
        case Read::missing: return Load::empty;
        case Read::unreadable: return Load::unavailable;
        case Read::tooLarge: return setAside();
        case Read::done: break;
        }
        if (bytes.starts_with("\xEF\xBB\xBF")) bytes.erase(0, 3); // As an editor may save it.
        try {
            const auto text = luardex::wire::tooDeep(bytes) ? std::nullopt : luardex::wire::wide(bytes);
            JsonObject content{nullptr};
            if (text && JsonObject::TryParse(winrt::hstring(*text), content) && take(content)) return Load::loaded;
        } catch (...) { // A value of another kind than was asked for.
        }
        return setAside();
    }

    bool save(const JsonObject& content) const {
        const std::string bytes = winrt::to_string(content.Stringify());
        if (bytes.size() > limit_) return false;
        std::error_code error;
        std::filesystem::create_directories(folder_, error);
        const auto beside = temporary();
        const HANDLE file = CreateFileW(beside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const bool complete = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
            written == bytes.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if (!complete) return false;
        const auto target = path();
        // Another program, a virus scanner above all, may have the old file open for a moment.
        for (int attempt = 0; attempt < 4; ++attempt) {
            if (MoveFileExW(beside.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
            Sleep(20);
        }
        return false;
    }

private:
    enum class Read { missing, done, unreadable, tooLarge };
    Read read(std::string& bytes) const {
        const HANDLE file = CreateFileW(path().c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Read::missing : Read::unreadable;
        }
        LARGE_INTEGER size{};
        Read result = Read::unreadable;
        if (GetFileSizeEx(file, &size)) {
            if (size.QuadPart > static_cast<long long>(limit_)) result = Read::tooLarge;
            else {
                bytes.resize(static_cast<size_t>(size.QuadPart));
                DWORD done = 0;
                if (ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr) && done == bytes.size())
                    result = Read::done;
            }
        }
        CloseHandle(file);
        return result;
    }
    Load setAside() {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        wchar_t stamp[32]{};
        swprintf_s(stamp, L"%04u%02u%02u-%02u%02u%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
            now.wSecond);
        for (int number = 1; number <= 100; ++number) {
            const auto name = name_ + L".broken-" + stamp + (number > 1 ? L"-" + std::to_wstring(number) : L"") + L".json";
            // Without the flag to replace: an earlier one is never written over.
            if (MoveFileExW(path().c_str(), (folder_ / name).c_str(), 0)) {
                aside_ = name;
                return Load::setAside;
            }
            if (GetLastError() != ERROR_ALREADY_EXISTS) break;
        }
        return Load::unavailable;
    }

    std::filesystem::path folder_;
    std::wstring name_, aside_;
    size_t limit_;
};

// One line as a part of a view takes it: no control characters, at most limit long, no half of a pair at the end.
inline std::wstring line(std::wstring_view text, size_t limit = luardex::wire::fieldUnits) {
    std::wstring result(text.substr(0, limit));
    if (!result.empty() && result.back() >= 0xD800 && result.back() <= 0xDBFF) result.pop_back();
    for (auto& c : result)
        if (c < 32 || c == 127) c = L' ';
    return result;
}

// The height of a text that wraps in this width, with every letter taken as wide.
inline int textHeight(std::wstring_view text, int width) {
    const int across = width / 13 > 1 ? width / 13 : 1;
    return 18 * ((static_cast<int>(text.size()) + across - 1) / across);
}
}
