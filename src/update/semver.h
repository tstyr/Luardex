#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dx::update {
struct Version {
    unsigned long long major{}, minor{}, patch{};
    std::vector<std::wstring> prerelease; // The identifiers after '-'; empty for a release.
    bool isPrerelease() const { return !prerelease.empty(); }
    std::wstring text() const;
};
// SemVer 2.0.0, with the leading 'v' of a tag accepted. Build metadata is checked and dropped.
std::optional<Version> parseVersion(std::wstring_view text);
// Negative, zero or positive, by SemVer precedence.
int compareVersions(const Version& left, const Version& right);
}
