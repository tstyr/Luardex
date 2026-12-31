#pragma once
#include "core/common.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
namespace dock_pins_detail {
struct PathPart {
    size_t start{};
    size_t end{};
};

inline bool isSeparator(wchar_t ch) {
    return ch == L'\\' || ch == L'/';
}

inline bool isAsciiDigit(wchar_t ch) {
    return ch >= L'0' && ch <= L'9';
}

inline bool isAsciiAlphaNum(wchar_t ch) {
    return isAsciiDigit(ch) || (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z');
}

inline std::vector<PathPart> splitPathParts(std::wstring_view path) {
    std::vector<PathPart> parts;
    size_t pos = 0;
    while (pos < path.size()) {
        while (pos < path.size() && isSeparator(path[pos])) ++pos;
        if (pos >= path.size()) break;
        const size_t start = pos;
        while (pos < path.size() && !isSeparator(path[pos])) ++pos;
        parts.push_back({start, pos});
    }
    return parts;
}

inline bool allDigitsOrDot(std::wstring_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](wchar_t ch) {
        return isAsciiDigit(ch) || ch == L'.';
    });
}

inline bool isValidMsixName(std::wstring_view name) {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](wchar_t ch) {
        return isAsciiAlphaNum(ch) || ch == L'.' || ch == L'-';
    });
}

inline bool isValidMsixVersion(std::wstring_view version) {
    if (version.empty() || !isAsciiDigit(version.front()) || !isAsciiDigit(version.back())) return false;
    size_t components = 0;
    size_t pos = 0;
    while (pos < version.size()) {
        const size_t start = pos;
        while (pos < version.size() && isAsciiDigit(version[pos])) ++pos;
        if (pos == start) return false;
        ++components;
        if (pos == version.size()) break;
        if (version[pos] != L'.') return false;
        ++pos;
    }
    return components >= 2;
}

inline bool isValidMsixArch(std::wstring_view arch) {
    return equal(arch, L"x86") || equal(arch, L"x64") || equal(arch, L"arm") ||
        equal(arch, L"arm64") || equal(arch, L"neutral");
}

inline bool isValidMsixPublisherId(std::wstring_view publisherId) {
    return publisherId.size() == 13 && std::all_of(publisherId.begin(), publisherId.end(), isAsciiAlphaNum);
}

inline std::optional<std::uint64_t> readVersionComponent(std::wstring_view text, size_t& pos) {
    if (pos >= text.size() || !isAsciiDigit(text[pos])) return std::nullopt;
    std::uint64_t value = 0;
    constexpr auto limit = (std::numeric_limits<std::uint64_t>::max)();
    while (pos < text.size() && isAsciiDigit(text[pos])) {
        const auto digit = static_cast<std::uint64_t>(text[pos] - L'0');
        if (value > (limit - digit) / 10) value = limit;
        else value = value * 10 + digit;
        ++pos;
    }
    return value;
}
} // namespace dock_pins_detail

struct MsixPackagePath {
    std::wstring parent, name, version, arch, resourceId, publisherId, subpath;
    std::wstring familyName() const { return name + L"_" + publisherId; }
};

inline std::optional<MsixPackagePath> parseMsixPath(std::wstring_view path) {
    const auto parts = dock_pins_detail::splitPathParts(path);
    if (parts.size() < 3) return std::nullopt;
    for (size_t i = parts.size() - 1; i-- > 1;) {
        const auto segment = path.substr(parts[i].start, parts[i].end - parts[i].start);
        std::array<std::wstring_view, 5> fields{};
        size_t fieldCount = 0;
        size_t pos = 0;
        bool tooMany = false;
        for (;;) {
            const size_t sep = segment.find(L'_', pos);
            if (fieldCount == fields.size()) {
                tooMany = true;
                break;
            }
            fields[fieldCount++] = sep == std::wstring_view::npos ? segment.substr(pos) : segment.substr(pos, sep - pos);
            if (sep == std::wstring_view::npos) break;
            pos = sep + 1;
        }
        if (tooMany || fieldCount != 5) continue;
        if (!dock_pins_detail::isValidMsixName(fields[0]) ||
            !dock_pins_detail::isValidMsixVersion(fields[1]) ||
            !dock_pins_detail::isValidMsixArch(fields[2]) ||
            !dock_pins_detail::isValidMsixPublisherId(fields[4]))
            continue;
        return MsixPackagePath{
            std::wstring(path.substr(0, parts[i - 1].end)),
            std::wstring(fields[0]),
            std::wstring(fields[1]),
            std::wstring(fields[2]),
            std::wstring(fields[3]),
            std::wstring(fields[4]),
            std::wstring(path.substr(parts[i + 1].start))
        };
    }
    return std::nullopt;
}

struct VersionedPath {
    std::wstring parent, prefix, version, subpath;
    bool numeric{};
};

inline std::optional<VersionedPath> parseVersionedPath(std::wstring_view path) {
    const auto parts = dock_pins_detail::splitPathParts(path);
    if (parts.size() < 3) return std::nullopt;
    for (size_t i = parts.size() - 1; i-- > 1;) {
        const auto segment = path.substr(parts[i].start, parts[i].end - parts[i].start);
        std::wstring_view prefix, version;
        bool numeric = false;
        bool matched = false;
        if (segment.size() > 4 && equal(segment.substr(0, 4), L"app-") && dock_pins_detail::isAsciiDigit(segment[4])) {
            prefix = L"app-";
            version = segment.substr(4);
            numeric = true;
            matched = true;
        } else if (segment.size() > 8 && equal(segment.substr(0, 8), L"version-")) {
            prefix = L"version-";
            version = segment.substr(8);
            numeric = dock_pins_detail::isAsciiDigit(version.front());
            matched = true;
        } else if (segment.size() > 3 && (segment[0] == L'v' || segment[0] == L'V') &&
                   dock_pins_detail::isAsciiDigit(segment[1])) {
            const auto rest = segment.substr(1);
            if (rest.find(L'.') != std::wstring_view::npos && dock_pins_detail::allDigitsOrDot(rest) &&
                !rest.ends_with(L'.') && rest.find(L"..") == std::wstring_view::npos) {
                prefix = L"v";
                version = rest;
                numeric = true;
                matched = true;
            }
        } else if (segment.size() >= 3 && dock_pins_detail::isAsciiDigit(segment.front()) &&
                   dock_pins_detail::isAsciiDigit(segment.back()) &&
                   segment.find(L'.') != std::wstring_view::npos &&
                   dock_pins_detail::allDigitsOrDot(segment) &&
                   segment.find(L"..") == std::wstring_view::npos) {
            prefix = L"";
            version = segment;
            numeric = true;
            matched = true;
        }
        if (!matched) continue;
        return VersionedPath{
            std::wstring(path.substr(0, parts[i - 1].end)),
            std::wstring(prefix),
            std::wstring(version),
            std::wstring(path.substr(parts[i + 1].start)),
            numeric
        };
    }
    return std::nullopt;
}

inline int compareDotVersion(std::wstring_view a, std::wstring_view b) {
    size_t posA = 0, posB = 0;
    for (;;) {
        const auto partA = dock_pins_detail::readVersionComponent(a, posA);
        const auto partB = dock_pins_detail::readVersionComponent(b, posB);
        if (!partA && !partB) return 0;
        const auto valA = partA.value_or(0);
        const auto valB = partB.value_or(0);
        if (valA != valB) return valA < valB ? -1 : 1;
        if (posA < a.size() && a[posA] == L'.') ++posA;
        else posA = a.size();
        if (posB < b.size() && b[posB] == L'.') ++posB;
        else posB = b.size();
    }
}

enum class PinMatch { none, sameFamily, newerVersion };

inline PinMatch matchUpdatedPin(std::wstring_view pinned, std::wstring_view candidate) {
    if (equal(pinned, candidate)) return PinMatch::none;
    if (const auto pinMsix = parseMsixPath(pinned), candMsix = parseMsixPath(candidate); pinMsix && candMsix) {
        if (equal(pinMsix->parent, candMsix->parent) &&
            equal(pinMsix->name, candMsix->name) &&
            equal(pinMsix->publisherId, candMsix->publisherId) &&
            equal(pinMsix->subpath, candMsix->subpath)) {
            return compareDotVersion(candMsix->version, pinMsix->version) > 0
                ? PinMatch::newerVersion : PinMatch::sameFamily;
        }
    }
    if (const auto pinVer = parseVersionedPath(pinned), candVer = parseVersionedPath(candidate); pinVer && candVer) {
        if (equal(pinVer->parent, candVer->parent) &&
            equal(pinVer->prefix, candVer->prefix) &&
            equal(pinVer->subpath, candVer->subpath)) {
            return pinVer->numeric && candVer->numeric && compareDotVersion(candVer->version, pinVer->version) > 0
                ? PinMatch::newerVersion : PinMatch::sameFamily;
        }
    }
    return PinMatch::none;
}

struct PinMigration {
    size_t index{};
    std::wstring from, to;
};

namespace dock_pins_detail {
struct ParsedVersion {
    std::wstring version;
    bool numeric{};
};

inline ParsedVersion extractVersion(std::wstring_view path) {
    if (const auto msix = parseMsixPath(path)) return {msix->version, true};
    if (const auto ver = parseVersionedPath(path)) return {ver->version, ver->numeric};
    return {};
}
} // namespace dock_pins_detail

template<class Exists>
std::vector<PinMigration> reconcileVersionedPins(std::vector<std::wstring>& pins,
    const std::vector<std::wstring>& running, Exists&& exists) {
    std::vector<PinMigration> migrations;
    const auto containsPath = [](const std::vector<std::wstring>& list, std::wstring_view target) {
        return std::any_of(list.begin(), list.end(), [&](const std::wstring& entry) { return equal(entry, target); });
    };
    for (size_t i = 0; i < pins.size(); ++i) {
        if (pins[i].empty() || containsPath(running, pins[i])) continue;
        const bool oldExists = exists(pins[i]);
        std::wstring best;
        PinMatch bestMatch = PinMatch::none;
        dock_pins_detail::ParsedVersion bestVersion{};
        for (const auto& candidate : running) {
            if (candidate.empty() || containsPath(pins, candidate)) continue;
            const auto match = matchUpdatedPin(pins[i], candidate);
            if (match == PinMatch::none) continue;
            if (match != PinMatch::newerVersion && oldExists) continue;
            const auto candVersion = dock_pins_detail::extractVersion(candidate);
            const bool better = best.empty() ||
                (match == PinMatch::newerVersion && bestMatch != PinMatch::newerVersion) ||
                (match == bestMatch && candVersion.numeric && bestVersion.numeric &&
                    compareDotVersion(candVersion.version, bestVersion.version) > 0);
            if (better) {
                best = candidate;
                bestMatch = match;
                bestVersion = candVersion;
            }
        }
        if (!best.empty()) {
            migrations.push_back({i, pins[i], best});
            pins[i] = std::move(best);
        }
    }
    return migrations;
}
} // namespace dx
