#include "update/semver.h"
#include <algorithm>

namespace dx::update {
namespace {
bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool identifierCharacter(wchar_t c) {
    return digit(c) || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'-';
}
bool numeric(std::wstring_view text) { return !text.empty() && std::all_of(text.begin(), text.end(), digit); }
// Digits without a leading zero. Eighteen of them always fit.
std::optional<unsigned long long> number(std::wstring_view text) {
    if (!numeric(text) || text.size() > 18 || (text.size() > 1 && text[0] == L'0')) return std::nullopt;
    unsigned long long value{};
    for (const wchar_t c : text) value = value * 10 + static_cast<unsigned>(c - L'0');
    return value;
}
std::vector<std::wstring_view> split(std::wstring_view text, wchar_t separator) {
    std::vector<std::wstring_view> parts;
    for (size_t start = 0;;) {
        const auto end = text.find(separator, start);
        parts.push_back(text.substr(start, end == std::wstring_view::npos ? end : end - start));
        if (end == std::wstring_view::npos) return parts;
        start = end + 1;
    }
}
bool identifiers(std::wstring_view text, bool prerelease) {
    for (const auto part : split(text, L'.')) {
        if (part.empty() || !std::all_of(part.begin(), part.end(), identifierCharacter)) return false;
        // A numeric prerelease identifier is compared as a number, so it has one spelling.
        if (prerelease && numeric(part) && !number(part)) return false;
    }
    return true;
}
}
std::wstring Version::text() const {
    std::wstring result = std::to_wstring(major) + L'.' + std::to_wstring(minor) + L'.' + std::to_wstring(patch);
    for (size_t i = 0; i < prerelease.size(); ++i) result += (i ? L"." : L"-") + prerelease[i];
    return result;
}
std::optional<Version> parseVersion(std::wstring_view text) {
    if (!text.empty() && text[0] == L'v') text.remove_prefix(1);
    if (text.empty() || text.size() > 128) return std::nullopt;
    if (const auto plus = text.find(L'+'); plus != std::wstring_view::npos) {
        if (!identifiers(text.substr(plus + 1), false)) return std::nullopt;
        text = text.substr(0, plus);
    }
    Version result;
    if (const auto dash = text.find(L'-'); dash != std::wstring_view::npos) {
        const auto rest = text.substr(dash + 1);
        if (!identifiers(rest, true)) return std::nullopt;
        for (const auto part : split(rest, L'.')) result.prerelease.emplace_back(part);
        text = text.substr(0, dash);
    }
    const auto core = split(text, L'.');
    if (core.size() != 3) return std::nullopt;
    const auto major = number(core[0]), minor = number(core[1]), patch = number(core[2]);
    if (!major || !minor || !patch) return std::nullopt;
    result.major = *major; result.minor = *minor; result.patch = *patch;
    return result;
}
int compareVersions(const Version& left, const Version& right) {
    const auto order = [](auto a, auto b) { return a < b ? -1 : a > b ? 1 : 0; };
    if (const int c = order(left.major, right.major)) return c;
    if (const int c = order(left.minor, right.minor)) return c;
    if (const int c = order(left.patch, right.patch)) return c;
    // A release is newer than its prereleases.
    if (left.isPrerelease() != right.isPrerelease()) return left.isPrerelease() ? -1 : 1;
    for (size_t i = 0; i < std::min(left.prerelease.size(), right.prerelease.size()); ++i) {
        const auto &a = left.prerelease[i], &b = right.prerelease[i];
        const bool an = numeric(a), bn = numeric(b);
        if (an && bn) {
            // Parsed versions have no leading zeroes. Ignore any in a directly constructed Version.
            const auto significant = [](std::wstring_view value) {
                const auto first = value.find_first_not_of(L'0');
                return first == std::wstring_view::npos ? std::wstring_view{} : value.substr(first);
            };
            const auto lhs = significant(a), rhs = significant(b);
            if (const int c = order(lhs.size(), rhs.size())) return c;
            if (const int c = order(lhs, rhs)) return c;
        } else if (an != bn) return an ? -1 : 1; // Numbers sort before words.
        else if (const int c = a.compare(b)) return c < 0 ? -1 : 1;
    }
    return order(left.prerelease.size(), right.prerelease.size());
}
}
