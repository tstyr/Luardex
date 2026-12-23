#include "update/files.h"
#include <windows.h>

namespace dx::update {
namespace fs = std::filesystem;
FileRead readFile(const fs::path& path, size_t limit, std::string& bytes) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return FileRead::missing;
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)
            ? FileRead::unusable : FileRead::unavailable;
    }
    LARGE_INTEGER size{};
    auto result = FileRead::unavailable;
    if (GetFileSizeEx(file, &size) && size.QuadPart >= 0) {
        if (static_cast<unsigned long long>(size.QuadPart) > limit) result = FileRead::unusable;
        else {
            std::string content(static_cast<size_t>(size.QuadPart), '\0');
            DWORD read{};
            if (content.empty() || (ReadFile(file, content.data(), static_cast<DWORD>(content.size()), &read, nullptr) &&
                    read == content.size())) {
                bytes = std::move(content);
                result = FileRead::ok;
            }
        }
    }
    CloseHandle(file);
    return result;
}
std::optional<std::string> readSmallFile(const fs::path& path, size_t limit) {
    std::string bytes;
    if (readFile(path, limit, bytes) != FileRead::ok) return std::nullopt;
    return bytes;
}
bool fileExists(const fs::path& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}
bool isReparsePoint(const fs::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}
bool noReparsePoints(const fs::path& base, const fs::path& path) {
    const auto relative = path.lexically_relative(base);
    if (relative.empty() || *relative.begin() == L"..") return false;
    fs::path current = base;
    if (isReparsePoint(current)) return false;
    for (const auto& part : relative) {
        if (part == L".") continue;
        current /= part;
        if (isReparsePoint(current)) return false;
    }
    return true;
}
bool makeDirectories(const fs::path& path) {
    std::error_code error;
    fs::create_directories(path, error);
    return !error;
}
bool removeTree(const fs::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    if (attributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) return DeleteFileW(path.c_str()) != FALSE;
    if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        WIN32_FIND_DATAW found{};
        const HANDLE search = FindFirstFileW((path / L"*").c_str(), &found);
        if (search == INVALID_HANDLE_VALUE) return false;
        bool emptied = true;
        do {
            const std::wstring_view name = found.cFileName;
            if (name != L"." && name != L"..") emptied = removeTree(path / name) && emptied;
        } while (FindNextFileW(search, &found));
        FindClose(search);
        if (!emptied) return false;
    }
    return RemoveDirectoryW(path.c_str()) != FALSE;
}
std::string utf8(const std::wstring& text) {
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
        nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), size,
        nullptr, nullptr);
    return result;
}
std::wstring wide(const std::string& bytes) {
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()),
        nullptr, 0);
    std::wstring result(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), result.data(), size);
    return result;
}
}
