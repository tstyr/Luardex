#include "update/package.h"
#include "core/storage.h"
#include "update/files.h"
#include "update/package_path.h"
#include "update/signature.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <sstream>

namespace dx::update {
namespace fs = std::filesystem;
namespace {
constexpr std::uint32_t localSignature = 0x04034b50, centralSignature = 0x02014b50, endSignature = 0x06054b50;

struct File {
    HANDLE handle{INVALID_HANDLE_VALUE};
    File() = default;
    explicit File(HANDLE h) : handle(h) {}
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() { close(); }
    void close() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); handle = INVALID_HANDLE_VALUE; }
    explicit operator bool() const { return handle != INVALID_HANDLE_VALUE; }
};
bool seek(const File& file, unsigned long long at) {
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(at);
    return SetFilePointerEx(file.handle, position, nullptr, FILE_BEGIN) != FALSE;
}
bool readExactly(const File& file, void* data, size_t size) {
    DWORD read{};
    return ReadFile(file.handle, data, static_cast<DWORD>(size), &read, nullptr) && read == size;
}
bool writeAll(const File& file, const void* data, size_t size) {
    DWORD written{};
    return WriteFile(file.handle, data, static_cast<DWORD>(size), &written, nullptr) && written == size;
}
std::uint16_t u16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | p[1] << 8); }
std::uint32_t u32(const std::uint8_t* p) { return u16(p) | static_cast<std::uint32_t>(u16(p + 2)) << 16; }
void put16(std::string& out, std::uint32_t value) { out += static_cast<char>(value); out += static_cast<char>(value >> 8); }
void put32(std::string& out, std::uint32_t value) { put16(out, value); put16(out, value >> 16); }
std::uint32_t crc32(std::uint32_t crc, const std::uint8_t* data, size_t size) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> result{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit) value = value & 1 ? 0xedb88320u ^ (value >> 1) : value >> 1;
            result[i] = value;
        }
        return result;
    }();
    crc = ~crc;
    for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}
std::string narrowAscii(const std::wstring& text) {
    std::string result;
    for (const wchar_t c : text) result += static_cast<char>(c);
    return result;
}
struct Entry {
    std::wstring name;
    unsigned long long size{}, header{};
};
// The central directory, with every field that could change what a byte means checked.
bool readDirectory(const File& archive, unsigned long long length, std::vector<Entry>& entries, std::wstring& error) {
    constexpr size_t endSize = 22;
    if (length < endSize) { error = L"パッケージが壊れています"; return false; }
    std::uint8_t end[endSize]{};
    // The builder writes no archive comment, so the record is the last 22 bytes.
    if (!seek(archive, length - endSize) || !readExactly(archive, end, endSize) || u32(end) != endSignature ||
        u16(end + 4) || u16(end + 6) || u16(end + 8) != u16(end + 10) || u16(end + 20)) {
        error = L"パッケージの終端が正しくありません";
        return false;
    }
    const unsigned count = u16(end + 10);
    const unsigned long long size = u32(end + 12), start = u32(end + 16);
    if (!count || count > packageFilesLimit || size > 64 * 1024 || start + size != length - endSize) {
        error = L"パッケージの目録が正しくありません";
        return false;
    }
    std::vector<std::uint8_t> directory(static_cast<size_t>(size));
    if (!seek(archive, start) || !readExactly(archive, directory.data(), directory.size())) {
        error = L"パッケージの目録を読めません";
        return false;
    }
    size_t at = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (at + 46 > directory.size()) { error = L"パッケージの目録が途中で切れています"; return false; }
        const std::uint8_t* p = directory.data() + at;
        const unsigned flags = u16(p + 8), method = u16(p + 10), nameLength = u16(p + 28);
        const size_t whole = 46ull + nameLength + u16(p + 30) + u16(p + 32);
        if (u32(p) != centralSignature || at + whole > directory.size()) {
            error = L"パッケージの目録が正しくありません";
            return false;
        }
        // No encryption, no data descriptor and no compression.
        if ((flags & 0x0009) || method != 0 || u32(p + 20) != u32(p + 24)) {
            error = L"圧縮または暗号化された項目は扱いません";
            return false;
        }
        Entry entry;
        entry.name.assign(p + 46, p + 46 + nameLength);
        entry.size = u32(p + 24);
        entry.header = u32(p + 42);
        if (entry.header + 30 + nameLength + entry.size > start) {
            error = L"パッケージの項目が範囲の外を指しています";
            return false;
        }
        entries.push_back(std::move(entry));
        at += whole;
    }
    if (at != directory.size()) { error = L"パッケージの目録に余分な内容があります"; return false; }
    return true;
}
bool extractOne(const File& archive, const Entry& entry, const PackageFile& file, const fs::path& target,
    std::wstring& error) {
    std::uint8_t header[30]{};
    if (!seek(archive, entry.header) || !readExactly(archive, header, sizeof(header)) ||
        u32(header) != localSignature || u16(header + 8) != 0 || u16(header + 26) != entry.name.size()) {
        error = L"パッケージの項目が目録と違います";
        return false;
    }
    std::string name(u16(header + 26), '\0');
    if (!readExactly(archive, name.data(), name.size()) || name != narrowAscii(entry.name) ||
        !seek(archive, entry.header + 30 + name.size() + u16(header + 28))) {
        error = L"パッケージの項目名が目録と違います";
        return false;
    }
    File output{CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (!output) { error = L"展開先にファイルを作れません"; return false; }
    Sha256 hash;
    std::vector<std::uint8_t> chunk(64 * 1024);
    for (unsigned long long left = entry.size; left;) {
        const size_t part = static_cast<size_t>(std::min<unsigned long long>(left, chunk.size()));
        if (!readExactly(archive, chunk.data(), part)) { error = L"パッケージが途中で切れています"; return false; }
        if (!writeAll(output, chunk.data(), part)) {
            error = L"展開先へ書き込めません。空き容量を確認してください";
            return false;
        }
        hash.add(chunk.data(), part);
        left -= part;
    }
    if (!FlushFileBuffers(output.handle)) { error = L"展開したファイルを保存できません"; return false; }
    if (hash.finish() != file.sha256) { error = L"展開したファイルのハッシュが一致しません"; return false; }
    return true;
}
}
bool writePackage(const fs::path& archivePath, const std::vector<PackSource>& sources, std::wstring& error) {
    if (sources.empty() || sources.size() > packageFilesLimit) { error = L"項目の数が範囲外です"; return false; }
    File archive{CreateFileW(archivePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (!archive) { error = L"パッケージを作れません"; return false; }
    std::string central;
    std::uint32_t offset = 0;
    unsigned long long total = 0;
    for (const auto& source : sources) {
        if (!safePackagePath(source.name)) { error = L"項目名が使えません: " + source.name; return false; }
        const auto content = readSmallFile(source.file, static_cast<size_t>(unpackedBytesLimit));
        if (!content) { error = L"読めないファイルがあります: " + source.name; return false; }
        total += content->size();
        if (total + central.size() > packageBytesLimit) { error = L"パッケージが大きすぎます"; return false; }
        const auto name = narrowAscii(source.name);
        const auto size = static_cast<std::uint32_t>(content->size());
        const auto crc = crc32(0, reinterpret_cast<const std::uint8_t*>(content->data()), content->size());
        // A fixed timestamp, so that the same files make the same bytes.
        constexpr std::uint32_t time = 0, date = 0x5a21;
        std::string header;
        put32(header, localSignature); put16(header, 20); put16(header, 0); put16(header, 0);
        put16(header, time); put16(header, date); put32(header, crc); put32(header, size); put32(header, size);
        put16(header, static_cast<std::uint32_t>(name.size())); put16(header, 0);
        header += name;
        if (!writeAll(archive, header.data(), header.size()) || !writeAll(archive, content->data(), content->size())) {
            error = L"パッケージへ書き込めません";
            return false;
        }
        put32(central, centralSignature); put16(central, 20); put16(central, 20); put16(central, 0); put16(central, 0);
        put16(central, time); put16(central, date); put32(central, crc); put32(central, size); put32(central, size);
        put16(central, static_cast<std::uint32_t>(name.size())); put16(central, 0); put16(central, 0);
        put16(central, 0); put16(central, 0); put32(central, 0); put32(central, offset);
        central += name;
        offset += static_cast<std::uint32_t>(header.size()) + size;
    }
    std::string end;
    put32(end, endSignature); put16(end, 0); put16(end, 0);
    put16(end, static_cast<std::uint32_t>(sources.size())); put16(end, static_cast<std::uint32_t>(sources.size()));
    put32(end, static_cast<std::uint32_t>(central.size())); put32(end, offset); put16(end, 0);
    if (!writeAll(archive, central.data(), central.size()) || !writeAll(archive, end.data(), end.size())) {
        error = L"パッケージへ書き込めません";
        return false;
    }
    return true;
}
std::optional<std::vector<PackageFile>> listPackage(const fs::path& archivePath, std::wstring& error) {
    File archive{CreateFileW(archivePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr)};
    LARGE_INTEGER length{};
    if (!archive || !GetFileSizeEx(archive.handle, &length)) { error = L"パッケージを開けません"; return std::nullopt; }
    if (static_cast<unsigned long long>(length.QuadPart) > packageBytesLimit) {
        error = L"パッケージが大きすぎます";
        return std::nullopt;
    }
    std::vector<Entry> entries;
    if (!readDirectory(archive, static_cast<unsigned long long>(length.QuadPart), entries, error)) return std::nullopt;
    std::vector<PackageFile> files;
    std::vector<std::uint8_t> chunk(64 * 1024);
    unsigned long long total = 0;
    for (const auto& entry : entries) {
        total += entry.size;
        if (!safePackagePath(entry.name)) { error = L"項目名が使えません: " + entry.name; return std::nullopt; }
        // Two names that differ only in case are one file on NTFS.
        if (std::any_of(files.begin(), files.end(), [&](const PackageFile& file) {
                return CompareStringOrdinal(file.path.c_str(), -1, entry.name.c_str(), -1, TRUE) == CSTR_EQUAL;
            })) {
            error = L"同じ名前の項目があります: " + entry.name;
            return std::nullopt;
        }
        if (total > unpackedBytesLimit) { error = L"展開後の大きさが大きすぎます"; return std::nullopt; }
        std::uint8_t header[30]{};
        if (!seek(archive, entry.header) || !readExactly(archive, header, sizeof(header)) ||
            !seek(archive, entry.header + 30 + u16(header + 26) + u16(header + 28))) {
            error = L"パッケージの項目が目録と違います";
            return std::nullopt;
        }
        Sha256 hash;
        for (unsigned long long left = entry.size; left;) {
            const size_t part = static_cast<size_t>(std::min<unsigned long long>(left, chunk.size()));
            if (!readExactly(archive, chunk.data(), part)) { error = L"パッケージが途中で切れています"; return std::nullopt; }
            hash.add(chunk.data(), part);
            left -= part;
        }
        files.push_back({entry.name, entry.size, hash.finish()});
    }
    return files;
}
bool extractPackage(const fs::path& archivePath, const std::vector<PackageFile>& files, const fs::path& destination,
    std::wstring& error, const Fault& fault) {
    File archive{CreateFileW(archivePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr)};
    LARGE_INTEGER length{};
    if (!archive || !GetFileSizeEx(archive.handle, &length)) { error = L"パッケージを開けません"; return false; }
    if (static_cast<unsigned long long>(length.QuadPart) > packageBytesLimit) {
        error = L"パッケージが大きすぎます";
        return false;
    }
    std::vector<Entry> entries;
    if (!readDirectory(archive, static_cast<unsigned long long>(length.QuadPart), entries, error)) return false;
    if (entries.size() != files.size()) { error = L"パッケージの項目数がマニフェストと違います"; return false; }
    // Every entry is matched to a listed file before anything is written.
    std::vector<const PackageFile*> matched;
    for (const auto& entry : entries) {
        const auto file = std::find_if(files.begin(), files.end(), [&](const PackageFile& f) { return f.path == entry.name; });
        if (file == files.end() || !safePackagePath(entry.name) || file->size != entry.size ||
            std::find(matched.begin(), matched.end(), &*file) != matched.end()) {
            error = L"マニフェストにない項目、または大きさの違う項目があります";
            return false;
        }
        matched.push_back(&*file);
    }
    std::error_code status;
    if (fs::exists(destination, status) || !makeDirectories(destination) || isReparsePoint(destination)) {
        error = L"展開先を用意できません";
        return false;
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        reach(fault, "extract");
        const auto target = destination / fs::path(matched[i]->path).make_preferred();
        if (!makeDirectories(target.parent_path()) || !noReparsePoints(destination, target)) {
            error = L"展開先のフォルダーを使えません";
            return false;
        }
        if (!extractOne(archive, entries[i], *matched[i], target, error)) return false;
    }
    return true;
}
bool verifyFiles(const fs::path& directory, const std::vector<PackageFile>& files, std::wstring& error) {
    for (const auto& file : files) {
        const auto path = directory / fs::path(file.path).make_preferred();
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (!safePackagePath(file.path) || !noReparsePoints(directory, path) ||
            !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) ||
            ((static_cast<unsigned long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow) != file.size ||
            sha256File(path) != file.sha256) {
            error = L"ファイルが壊れているか変わっています: " + file.path;
            return false;
        }
    }
    return !files.empty();
}
bool writeFileList(const fs::path& directory, const std::vector<PackageFile>& files) {
    std::string bytes;
    for (const auto& file : files)
        bytes += std::to_string(file.size) + ' ' + narrowAscii(file.sha256) + ' ' + narrowAscii(file.path) + '\n';
    bytes += "end\n";
    return atomicWrite(directory / L"files.list", bytes);
}
std::optional<std::vector<PackageFile>> readFileList(const fs::path& directory) {
    const auto bytes = readSmallFile(directory / L"files.list", 32 * 1024);
    if (!bytes) return std::nullopt;
    std::istringstream input(*bytes);
    std::vector<PackageFile> files;
    for (std::string line; std::getline(input, line);) {
        if (line == "end") return files.empty() ? std::nullopt : std::optional(files);
        const auto first = line.find(' ');
        const auto second = first == std::string::npos ? first : line.find(' ', first + 1);
        if (second == std::string::npos) return std::nullopt;
        PackageFile file;
        std::istringstream size(line.substr(0, first));
        if (!(size >> file.size)) return std::nullopt;
        const auto digest = line.substr(first + 1, second - first - 1), name = line.substr(second + 1);
        file.sha256.assign(digest.begin(), digest.end());
        file.path.assign(name.begin(), name.end());
        if (!lowerHexDigest(file.sha256) || !safePackagePath(file.path) || files.size() >= packageFilesLimit)
            return std::nullopt;
        files.push_back(std::move(file));
    }
    return std::nullopt;
}
std::optional<PackageFile> describeFile(const std::wstring& name, const fs::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return std::nullopt;
    PackageFile file{name, (static_cast<unsigned long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow, sha256File(path)};
    if (file.sha256.empty()) return std::nullopt;
    return file;
}
}
