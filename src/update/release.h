#pragma once
#include "update/manifest.h"

namespace dx::update {
inline constexpr wchar_t manifestAsset[] = L"luardex-update-win-x64.json";
inline constexpr wchar_t signatureAsset[] = L"luardex-update-win-x64.json.sig";
inline constexpr size_t releaseListLimit = 2 * 1024 * 1024;

// One release as the GitHub API lists it. Nothing here is signed: it decides what to look at and
// what to show, never what to install.
struct Release {
    Version version;
    bool prerelease{};
    std::wstring notes, pageUrl, manifestUrl, signatureUrl;
};
// Drafts and tags that are not SemVer are left out. nullopt if the answer is not a release list.
std::optional<std::vector<Release>> parseReleases(std::string_view json);
// The newest release the channel may see.
std::optional<Release> newestRelease(const std::vector<Release>& releases, Channel channel);
}
