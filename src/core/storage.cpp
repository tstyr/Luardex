#include "core/storage.h"
#include "core/common.h"
#include <knownfolders.h>

namespace dx {
namespace {
// These paths are never destroyed: an answer of Windows that comes while the program ends is still logged.
const fs::path& localAppData() {
    static const auto& root = *new fs::path([] {
        PWSTR folder{};
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder))) return fs::path{};
        fs::path path(folder);
        CoTaskMemFree(folder);
        return path;
    }());
    return root;
}
fs::path ensureProfileDirectory(DataProfile profile) {
    const auto folder = profileDirectory(localAppData(), profile);
    if (folder.empty()) return {};
    std::error_code error;
    fs::create_directories(folder, error);
    return error ? fs::path{} : folder;
}
// One file and its predecessor, each about 512 KiB at most.
void appendLine(const wchar_t* name, const wchar_t* previous, std::wstring_view message) {
    if (dataPath().empty()) return;
    // One at a time: a second one that found the log full would move the new one over the old one. Never destroyed,
    // as threads may still log while the program ends.
    static SRWLOCK turn = SRWLOCK_INIT;
    struct Turn { Turn() { AcquireSRWLockExclusive(&turn); } ~Turn() { ReleaseSRWLockExclusive(&turn); } } const held;
    auto file = dataPath() / name;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &info) &&
        (info.nFileSizeHigh || info.nFileSizeLow > 512 * 1024)) {
        MoveFileExW(file.c_str(), (dataPath() / previous).c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    SYSTEMTIME time{}; GetLocalTime(&time);
    wchar_t prefix[96]{};
    swprintf_s(prefix, L"%04d-%02d-%02d %02d:%02d:%02d.%03d [%lu] ", time.wYear,
        time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond, time.wMilliseconds, GetCurrentProcessId());
    std::wstring line = prefix; line += message; line += L"\r\n";
    int size = WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), utf8.data(), size, nullptr, nullptr);
    HANDLE stream = CreateFileW(file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (stream != INVALID_HANDLE_VALUE) {
        DWORD written{};
        WriteFile(stream, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
        CloseHandle(stream);
    }
}
}
const fs::path& profileDataPath(DataProfile profile) {
    if (profile == DataProfile::product) {
        static const auto& product = *new fs::path(ensureProfileDirectory(DataProfile::product));
        return product;
    }
    static const auto& development = *new fs::path(ensureProfileDirectory(DataProfile::development));
    return development;
}
fs::path dataPath() {
    return profileDataPath(dataProfile());
}
bool atomicWrite(const fs::path& path, const std::string& bytes, bool backup) {
    if (path.empty() || path.parent_path().empty()) return false;
    // A previous save may still be between CloseHandle and ReplaceFile, or the file
    // may have been kept for manual recovery. Never truncate either one.
    fs::path base = path;
    base += L".tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(ticks());
    fs::path temp = base;
    HANDLE file{};
    for (unsigned attempt = 0;; ++attempt) {
        file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_FILE_EXISTS || attempt == 31) return false;
        temp = base;
        temp += L"-" + std::to_wstring(attempt + 1);
    }
    DWORD written{};
    bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
        && written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    fs::path old = path; old += L".bak";
    bool exists = false;
    if (ok && backup) {
        exists = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (!exists && GetLastError() != ERROR_FILE_NOT_FOUND) ok = false;
    }
    if (ok && exists) {
        const auto replace = [&](DWORD flags) {
            return ReplaceFileW(path.c_str(), temp.c_str(), old.c_str(), flags, nullptr, nullptr) != FALSE;
        };
        ok = replace(0);
        // ReFS refuses to carry over the attributes and access rights of the old file, and Windows reports that as
        // access denied (#533). A file that may really not be written is refused the second time as well.
        if (!ok && GetLastError() == ERROR_ACCESS_DENIED) ok = replace(REPLACEFILE_IGNORE_MERGE_ERRORS);
        // A partial failure can leave the original under the backup name and nothing at path.
        if (!ok && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) {
            ok = MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
            if (!ok) {
                CopyFileW(old.c_str(), path.c_str(), TRUE);
                return false; // Kept for manual recovery (docs/recovery.md): nothing reads or deletes it.
            }
        }
    } else if (ok) {
        // A concurrent first save may have created the destination since the check.
        // Never overwrite it without the backup the caller requested.
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (backup ? 0 : MOVEFILE_REPLACE_EXISTING);
        ok = MoveFileExW(temp.c_str(), path.c_str(), flags) != FALSE;
    }
    if (!ok) DeleteFileW(temp.c_str());
    return ok;
}
void log(std::wstring_view message) { appendLine(L"diagnostics.log", L"diagnostics.previous.log", message); }
void pluginLog(std::wstring_view message) { appendLine(L"plugins.log", L"plugins.previous.log", message); }
}
