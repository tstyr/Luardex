#include "update/manifest.h"
#include "update/package_path.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace dx::update {
using namespace winrt::Windows::Data::Json;
namespace {
struct Refused { std::wstring reason; };
[[noreturn]] void refuse(const std::wstring& reason) { throw Refused{reason}; }

std::wstring text(const JsonObject& json, const wchar_t* key, size_t most) {
    if (!json.HasKey(key) || json.GetNamedValue(key).ValueType() != JsonValueType::String)
        refuse(std::wstring(key) + L" is missing or not a string");
    std::wstring value{json.GetNamedString(key)};
    if (value.empty() || value.size() > most) refuse(std::wstring(key) + L" is empty or too long");
    return value;
}
unsigned long long integer(const JsonObject& json, const wchar_t* key, unsigned long long low, unsigned long long high) {
    if (!json.HasKey(key) || json.GetNamedValue(key).ValueType() != JsonValueType::Number)
        refuse(std::wstring(key) + L" is missing or not a number");
    const double value = json.GetNamedNumber(key);
    if (!(value >= static_cast<double>(low) && value <= static_cast<double>(high)) || std::floor(value) != value)
        refuse(std::wstring(key) + L" is out of range");
    return static_cast<unsigned long long>(value);
}
std::wstring digest(const JsonObject& json) {
    auto value = text(json, L"sha256", 64);
    if (!lowerHexDigest(value)) refuse(L"sha256 is not 64 lower case hexadecimal digits");
    return value;
}
std::array<unsigned, 3> windowsVersion(const std::wstring& value) {
    std::array<unsigned, 3> result{};
    const auto parsed = parseVersion(value);
    if (!parsed || parsed->isPrerelease() || parsed->major > 1000 || parsed->minor > 1000 || parsed->patch > 1000000)
        refuse(L"minimumWindowsVersion is not major.minor.build");
    result = {static_cast<unsigned>(parsed->major), static_cast<unsigned>(parsed->minor),
        static_cast<unsigned>(parsed->patch)};
    return result;
}
std::wstring folded(std::wstring value) {
    for (auto& c : value) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return value;
}
std::vector<PackageFile> files(const JsonObject& json) {
    if (!json.HasKey(L"files") || json.GetNamedValue(L"files").ValueType() != JsonValueType::Array)
        refuse(L"files is missing");
    const auto array = json.GetNamedArray(L"files");
    if (!array.Size() || array.Size() > packageFilesLimit) refuse(L"files has no entry or too many");
    std::vector<PackageFile> result;
    std::vector<std::wstring> names;
    unsigned long long total = 0;
    for (const auto& value : array) {
        if (value.ValueType() != JsonValueType::Object) refuse(L"files holds something that is not an object");
        const auto entry = value.GetObject();
        PackageFile file;
        file.path = text(entry, L"path", 160);
        if (!safePackagePath(file.path)) refuse(L"files names an unsafe path");
        file.size = integer(entry, L"size", 0, unpackedBytesLimit);
        file.sha256 = digest(entry);
        total += file.size;
        names.push_back(folded(file.path));
        result.push_back(std::move(file));
    }
    if (total > unpackedBytesLimit) refuse(L"files are too large together");
    std::sort(names.begin(), names.end());
    for (size_t i = 1; i < names.size(); ++i) {
        // NTFS compares names without case, and a file cannot also be a directory.
        if (names[i] == names[i - 1]) refuse(L"files names one path twice");
    }
    for (const auto& name : names)
        for (auto slash = name.find(L'/'); slash != std::wstring::npos; slash = name.find(L'/', slash + 1))
            if (std::binary_search(names.begin(), names.end(), name.substr(0, slash)))
                refuse(L"files names a path both as a file and as a directory");
    return result;
}
Manifest interpret(const JsonObject& json) {
    if (integer(json, L"schemaVersion", 0, 1000) != 1) refuse(L"schemaVersion is not 1");
    if (text(json, L"product", 32) != L"luardex") refuse(L"product is not luardex");
    Manifest result;
    const auto version = parseVersion(text(json, L"version", 128));
    if (!version) refuse(L"version is not SemVer");
    result.version = *version;
    const auto channel = parseChannel(text(json, L"channel", 16));
    if (!channel) refuse(L"channel is unknown");
    result.channel = *channel;
    if (result.channel == Channel::stable && result.version.isPrerelease())
        refuse(L"a prerelease cannot be on the stable channel");
    result.architecture = text(json, L"architecture", 16);
    result.packageUrl = text(json, L"packageUrl", 512);
    result.packageSize = integer(json, L"packageSize", 1, packageBytesLimit);
    result.sha256 = digest(json);
    result.files = files(json);
    result.minimumUpdaterVersion = static_cast<int>(integer(json, L"minimumUpdaterVersion", 1, 1000000));
    result.minimumWindowsVersion = windowsVersion(text(json, L"minimumWindowsVersion", 32));
    const auto published = parseUtcTime(text(json, L"publishedAt", 20));
    const auto expires = parseUtcTime(text(json, L"expiresAt", 20));
    if (!published || !expires || *expires <= *published) refuse(L"publishedAt or expiresAt is not usable");
    result.publishedAt = *published;
    result.expiresAt = *expires;
    result.signingKeyId = text(json, L"signingKeyId", 64);
    result.sequence = integer(json, L"sequence", 1, 1ull << 53);
    if (json.HasKey(L"notesUrl")) result.notesUrl = text(json, L"notesUrl", 512);
    if (json.HasKey(L"revokedKeyIds")) {
        const auto array = json.GetNamedArray(L"revokedKeyIds");
        if (array.Size() > 16) refuse(L"revokedKeyIds is too long");
        for (const auto& value : array) {
            if (value.ValueType() != JsonValueType::String) refuse(L"revokedKeyIds holds something else");
            result.revokedKeyIds.emplace_back(value.GetString());
        }
    }
    return result;
}
}
const wchar_t* channelName(Channel channel) {
    return channel == Channel::stable ? L"stable" : channel == Channel::preview ? L"preview" : L"nightly";
}
std::optional<Channel> parseChannel(std::wstring_view name) {
    for (const auto channel : {Channel::stable, Channel::preview, Channel::nightly})
        if (name == channelName(channel)) return channel;
    return std::nullopt;
}
bool lowerHexDigest(std::wstring_view value) {
    return value.size() == 64 && std::all_of(value.begin(), value.end(), [](wchar_t c) {
        return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f');
    });
}
std::optional<long long> parseUtcTime(std::wstring_view value) {
    constexpr std::wstring_view form = L"0000-00-00T00:00:00Z";
    if (value.size() != form.size()) return std::nullopt;
    for (size_t i = 0; i < form.size(); ++i)
        if (form[i] == L'0' ? (value[i] < L'0' || value[i] > L'9') : value[i] != form[i]) return std::nullopt;
    const auto part = [&](size_t at, size_t count) {
        int result = 0;
        for (size_t i = at; i < at + count; ++i) result = result * 10 + (value[i] - L'0');
        return result;
    };
    std::tm time{};
    time.tm_year = part(0, 4) - 1900; time.tm_mon = part(5, 2) - 1; time.tm_mday = part(8, 2);
    time.tm_hour = part(11, 2); time.tm_min = part(14, 2); time.tm_sec = part(17, 2);
    const long long result = _mkgmtime64(&time);
    // _mkgmtime64 carries an out of range field over, so the text has to survive the round trip.
    if (result < 0 || formatUtcTime(result) != value) return std::nullopt;
    return result;
}
std::wstring formatUtcTime(long long seconds) {
    std::tm time{};
    const __time64_t value = seconds;
    if (_gmtime64_s(&time, &value)) return {};
    wchar_t buffer[32]{};
    swprintf_s(buffer, L"%04d-%02d-%02dT%02d:%02d:%02dZ", time.tm_year + 1900, time.tm_mon + 1, time.tm_mday,
        time.tm_hour, time.tm_min, time.tm_sec);
    return buffer;
}
ManifestResult parseManifest(std::string_view bytes) {
    if (bytes.empty() || bytes.size() > manifestBytesLimit) return {std::nullopt, L"the manifest is empty or too large"};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(),
        static_cast<int>(bytes.size()), nullptr, 0);
    if (!length) return {std::nullopt, L"the manifest is not UTF-8"};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), wide.data(), length);
    // The parser nests without a limit of its own.
    int depth = 0;
    bool quoted = false;
    for (size_t i = 0; i < wide.size(); ++i) {
        const wchar_t c = wide[i];
        if (quoted) { if (c == L'\\') ++i; else if (c == L'"') quoted = false; }
        else if (c == L'"') quoted = true;
        else if (c == L'{' || c == L'[') { if (++depth > 8) return {std::nullopt, L"the manifest is nested too deeply"}; }
        else if (c == L'}' || c == L']') --depth;
    }
    try {
        JsonObject json;
        if (!JsonObject::TryParse(wide, json)) return {std::nullopt, L"the manifest is not a JSON object"};
        return {interpret(json), {}};
    } catch (const Refused& refused) {
        return {std::nullopt, refused.reason};
    } catch (const winrt::hresult_error&) {
        return {std::nullopt, L"the manifest could not be read"};
    }
}
}
