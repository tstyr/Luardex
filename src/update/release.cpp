#include "update/release.h"
#include "update/files.h"
#include "update/policy.h"
#include <windows.h>
#include <algorithm>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace dx::update {
using namespace winrt::Windows::Data::Json;
namespace {
std::wstring textOf(const JsonObject& json, const wchar_t* key, size_t most) {
    if (!json.HasKey(key) || json.GetNamedValue(key).ValueType() != JsonValueType::String) return {};
    std::wstring value{json.GetNamedString(key)};
    if (value.size() > most) {
        value.resize(most);
        // Not between the two halves of a character: half of one cannot be written as UTF-8.
        if (!value.empty() && IS_HIGH_SURROGATE(value.back())) value.pop_back();
    }
    return value;
}
bool flag(const JsonObject& json, const wchar_t* key) {
    return json.HasKey(key) && json.GetNamedValue(key).ValueType() == JsonValueType::Boolean && json.GetNamedBoolean(key);
}
// The release page and its assets of this repository; anything else is not opened or fetched.
std::wstring ownUrl(std::wstring url) {
    return allowedPackageUrl(url, {L"https://github.com/tstyr/Luardex/"}) ? url : std::wstring{};
}
}
std::optional<std::vector<Release>> parseReleases(std::string_view bytes) {
    if (bytes.size() > releaseListLimit) return std::nullopt;
    const auto text = wide(std::string(bytes));
    // The API's list is shallow; the parser has no depth limit of its own.
    int depth = 0;
    bool quoted = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (quoted) { if (c == L'\\') ++i; else if (c == L'"') quoted = false; }
        else if (c == L'"') quoted = true;
        else if (c == L'{' || c == L'[') { if (++depth > 16) return std::nullopt; }
        else if (c == L'}' || c == L']') --depth;
    }
    try {
        JsonArray array;
        if (!JsonArray::TryParse(text, array)) return std::nullopt;
        std::vector<Release> releases;
        for (const auto& value : array) {
            if (value.ValueType() != JsonValueType::Object) continue;
            const auto entry = value.GetObject();
            if (flag(entry, L"draft")) continue;
            // The parser checks the whole tag, including the limit after an optional 'v'.
            if (!entry.HasKey(L"tag_name") || entry.GetNamedValue(L"tag_name").ValueType() != JsonValueType::String)
                continue;
            const auto tag = entry.GetNamedString(L"tag_name");
            const auto version = parseVersion(tag);
            if (!version) continue;
            Release release;
            release.version = *version;
            release.prerelease = flag(entry, L"prerelease") || version->isPrerelease();
            release.notes = textOf(entry, L"body", 4000);
            release.pageUrl = ownUrl(textOf(entry, L"html_url", 512));
            if (entry.HasKey(L"assets") && entry.GetNamedValue(L"assets").ValueType() == JsonValueType::Array) {
                for (const auto& item : entry.GetNamedArray(L"assets")) {
                    if (item.ValueType() != JsonValueType::Object) continue;
                    const auto asset = item.GetObject();
                    const auto name = textOf(asset, L"name", 128);
                    if (name == manifestAsset) release.manifestUrl = ownUrl(textOf(asset, L"browser_download_url", 512));
                    if (name == signatureAsset) release.signatureUrl = ownUrl(textOf(asset, L"browser_download_url", 512));
                }
            }
            releases.push_back(std::move(release));
        }
        return releases;
    } catch (const winrt::hresult_error&) {
        return std::nullopt;
    }
}
std::optional<Release> newestRelease(const std::vector<Release>& releases, Channel channel) {
    std::optional<Release> best;
    for (const auto& release : releases) {
        const bool nightly = std::find(release.version.prerelease.begin(), release.version.prerelease.end(),
            L"nightly") != release.version.prerelease.end();
        if (channel == Channel::stable && release.prerelease) continue;
        if (channel != Channel::nightly && nightly) continue;
        if (!best || compareVersions(release.version, best->version) > 0) best = release;
    }
    return best;
}
}
