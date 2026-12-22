#pragma once
#include "update/semver.h"
#include <array>

namespace dx::update {
// Ordered from the most to the least careful: a client takes its own channel and those before it.
enum class Channel { stable, preview, nightly };
const wchar_t* channelName(Channel channel);
std::optional<Channel> parseChannel(std::wstring_view name);

inline constexpr size_t manifestBytesLimit = 64 * 1024;
inline constexpr unsigned long long packageBytesLimit = 64ull * 1024 * 1024;
inline constexpr unsigned long long unpackedBytesLimit = 128ull * 1024 * 1024;
inline constexpr size_t packageFilesLimit = 64;

struct PackageFile {
    std::wstring path;  // Below the version directory, '/' separated.
    unsigned long long size{};
    std::wstring sha256; // Lower case hexadecimal.
};
struct Manifest {
    Version version;
    Channel channel{Channel::preview};
    std::wstring architecture, packageUrl, signingKeyId, notesUrl;
    unsigned long long packageSize{}, sequence{};
    std::wstring sha256;
    std::vector<PackageFile> files;
    int minimumUpdaterVersion{};
    std::array<unsigned, 3> minimumWindowsVersion{};
    long long publishedAt{}, expiresAt{}; // Seconds since 1970, UTC.
    std::vector<std::wstring> revokedKeyIds;
};
struct ManifestResult {
    std::optional<Manifest> manifest;
    std::wstring error;
};
// Checks the form and the limits only. It says nothing about who wrote the bytes: see signature.h.
ManifestResult parseManifest(std::string_view bytes);
// "YYYY-MM-DDTHH:MM:SSZ" and nothing else.
std::optional<long long> parseUtcTime(std::wstring_view text);
std::wstring formatUtcTime(long long seconds);
bool lowerHexDigest(std::wstring_view text);
}
