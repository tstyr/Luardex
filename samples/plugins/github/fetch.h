#pragma once
// What the GitHub sample asks for and how it reads the answers: the check of the repository name, the paths, the
// JSON of the public API, and what a status says. Nothing here communicates.
#include "../notes/store.h"
#include <algorithm>
#include <array>
#include <optional>
#include <string>

namespace gh {
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

// Nothing is asked of any other host, and a redirect to one is not followed.
inline constexpr const wchar_t* host = L"api.github.com";
inline constexpr size_t replyLimit = 1024 * 1024; // Of one answer.

struct Repo {
    std::wstring owner, name;
    std::wstring full() const { return owner + L"/" + name; }
};
inline bool letterOrDigit(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9');
}
// "owner/name" and nothing else, as GitHub allows the two parts. No address, and no character that could make
// the path of a request into another one.
inline std::optional<Repo> parseRepo(std::wstring_view text) {
    while (!text.empty() && text.front() == L' ') text.remove_prefix(1);
    while (!text.empty() && text.back() == L' ') text.remove_suffix(1);
    const size_t slash = text.find(L'/');
    if (slash == std::wstring_view::npos) return std::nullopt;
    const auto owner = text.substr(0, slash), name = text.substr(slash + 1);
    if (owner.empty() || owner.size() > 39 || owner.front() == L'-' || owner.back() == L'-') return std::nullopt;
    for (size_t at = 0; at < owner.size(); ++at)
        if (!letterOrDigit(owner[at]) && !(owner[at] == L'-' && owner[at - 1] != L'-')) return std::nullopt;
    if (name.empty() || name.size() > 100 || name == L"." || name == L"..") return std::nullopt;
    for (const wchar_t c : name)
        if (!letterOrDigit(c) && c != L'-' && c != L'_' && c != L'.') return std::nullopt;
    return Repo{std::wstring(owner), std::wstring(name)};
}

enum class Part { info, pulls, release, checks };
inline constexpr std::array<Part, 4> parts{Part::info, Part::pulls, Part::release, Part::checks};
inline std::wstring pathOf(const Repo& repo, Part part) {
    const auto base = L"/repos/" + repo.full();
    switch (part) {
    case Part::info: return base;
    case Part::pulls: return base + L"/pulls?state=open&per_page=1";
    // Not releases/latest, which leaves out pre-releases: a repository with only those would seem to have none.
    case Part::release: return base + L"/releases?per_page=1";
    case Part::checks: return base + L"/commits/main/check-runs?per_page=100";
    }
    return {};
}
// The last check before a request goes out: a path of a repository, without a step up or a second host.
inline bool allowedPath(std::wstring_view path) {
    if (!path.starts_with(L"/repos/")) return false;
    for (const wchar_t c : path)
        if (!letterOrDigit(c) && std::wstring_view(L"/-_.?=&").find(c) == std::wstring_view::npos) return false;
    const auto steps = path.substr(0, path.find(L'?'));
    for (size_t at = 0; at != std::wstring_view::npos; at = steps.find(L'/', at + 1)) {
        const auto rest = steps.substr(at + 1);
        const auto step = rest.substr(0, rest.find(L'/'));
        if (step.empty() || step == L"." || step == L"..") return false;
    }
    return true;
}

// What came back. reached is false without an answer that could be taken: offline, too late or too large.
struct Reply {
    bool reached = false;
    int status = 0;
    std::string body;
    std::wstring etag, link, remaining, reset, retryAfter;
};

enum class Outcome { fresh, unchanged, missing, moved, limited, failed };
inline Outcome outcomeOf(const Reply& reply) {
    if (!reply.reached) return Outcome::failed;
    if (reply.status == 200) return Outcome::fresh;
    if (reply.status == 304) return Outcome::unchanged;
    if (reply.status == 301 || reply.status == 302 || reply.status == 307 || reply.status == 308) return Outcome::moved;
    if (reply.status == 429 || (reply.status == 403 && (reply.remaining == L"0" || !reply.retryAfter.empty())))
        return Outcome::limited;
    // 422 is what the checks of a branch that is not there get.
    if (reply.status == 404 || reply.status == 422) return Outcome::missing;
    return Outcome::failed;
}

inline std::optional<long long> wholeNumber(std::wstring_view text) {
    if (text.empty() || text.size() > 12) return std::nullopt;
    long long value = 0;
    for (const wchar_t c : text) {
        if (c < L'0' || c > L'9') return std::nullopt;
        value = value * 10 + (c - L'0');
    }
    return value;
}
// The longest a limit is waited for: the windows of GitHub are an hour.
inline constexpr long long longestLimit = 3660;
// Until when nothing may be asked, in seconds since 1970, after this reply. 0 when it sets no such time.
inline long long limitedUntil(const Reply& reply, long long now) {
    const bool spent = reply.remaining == L"0";
    if (!spent && outcomeOf(reply) != Outcome::limited) return 0;
    long long until = now + 60;
    if (const auto after = wholeNumber(reply.retryAfter)) until = now + *after;
    else if (const auto reset = wholeNumber(reply.reset); spent && reset) until = *reset;
    return std::clamp(until, now + 1, now + longestLimit);
}

enum class Ci { unknown, none, noBranch, success, failure, running, tooMany };
struct Info {
    long long stars = 0, openIssues = 0; // The second counts the pull requests as well.
};
struct Release {
    std::wstring tag, date; // An empty tag: there is no release. date: yyyy-mm-dd, or empty.
    bool early = false;     // A pre-release.
};

namespace detail {
inline std::optional<std::wstring> textOf(const std::string& body) {
    if (luardex::wire::tooDeep(body)) return std::nullopt;
    return luardex::wire::wide(body);
}
inline bool is(const JsonObject& object, const wchar_t* key, JsonValueType type) {
    return object.HasKey(key) && object.GetNamedValue(key).ValueType() == type;
}
inline std::optional<long long> count(const JsonObject& object, const wchar_t* key) {
    if (!is(object, key, JsonValueType::Number)) return std::nullopt;
    const double value = object.GetNamedNumber(key);
    if (!luardex::wire::integral(value, 0, 1000000000)) return std::nullopt;
    return static_cast<long long>(value);
}
inline std::wstring text(const JsonObject& object, const wchar_t* key) {
    return is(object, key, JsonValueType::String) ? std::wstring(object.GetNamedString(key)) : std::wstring{};
}
inline std::optional<JsonObject> object(const std::string& body) {
    const auto wide = textOf(body);
    JsonObject result{nullptr};
    if (!wide || !JsonObject::TryParse(winrt::hstring(*wide), result)) return std::nullopt;
    return result;
}
}

inline std::optional<Info> readInfo(const std::string& body) {
    const auto found = detail::object(body);
    if (!found) return std::nullopt;
    const auto stars = detail::count(*found, L"stargazers_count"), open = detail::count(*found, L"open_issues_count");
    if (!stars || !open) return std::nullopt;
    return Info{*stars, *open};
}

// The number of open pull requests, asked for one to a page: the number of the last page. Without a link to it,
// all of them are in the body.
inline std::optional<long long> readPulls(const std::string& body, const std::wstring& link) {
    for (size_t begin = 0; begin < link.size();) {
        const size_t end = std::min(link.find(L',', begin), link.size());
        const auto entry = std::wstring_view(link).substr(begin, end - begin);
        begin = end + 1;
        if (entry.find(L"rel=\"last\"") == std::wstring_view::npos) continue;
        const auto address = entry.substr(0, entry.find(L'>'));
        // "?page=" or "&page=", not the end of "per_page=".
        for (size_t at = address.find(L"page="); at != std::wstring_view::npos; at = address.find(L"page=", at + 1)) {
            if (!at || (address[at - 1] != L'?' && address[at - 1] != L'&')) continue;
            const auto digits = address.substr(at + 5);
            return wholeNumber(digits.substr(0, digits.find(L'&')));
        }
        return std::nullopt;
    }
    if (link.find(L"rel=\"next\"") != std::wstring::npos) return std::nullopt; // There are more, and how many is not said.
    const auto wide = detail::textOf(body);
    winrt::Windows::Data::Json::JsonArray list{nullptr};
    if (!wide || !winrt::Windows::Data::Json::JsonArray::TryParse(winrt::hstring(*wide), list)) return std::nullopt;
    return static_cast<long long>(list.Size());
}

// The newest release, from the list of releases asked for one to a page.
inline std::optional<Release> readRelease(const std::string& body) {
    const auto wide = detail::textOf(body);
    winrt::Windows::Data::Json::JsonArray list{nullptr};
    if (!wide || !winrt::Windows::Data::Json::JsonArray::TryParse(winrt::hstring(*wide), list)) return std::nullopt;
    if (!list.Size()) return Release{};
    if (list.GetAt(0).ValueType() != JsonValueType::Object) return std::nullopt;
    const auto found = list.GetObjectAt(0);
    Release release{kept::line(detail::text(found, L"tag_name"), 64), {},
        detail::is(found, L"prerelease", JsonValueType::Boolean) && found.GetNamedBoolean(L"prerelease")};
    if (release.tag.empty()) return std::nullopt;
    const auto date = detail::text(found, L"published_at");
    if (date.size() >= 10 && date[4] == L'-' && date[7] == L'-' &&
        std::all_of(date.begin(), date.begin() + 10, [](wchar_t c) { return c == L'-' || (c >= L'0' && c <= L'9'); }))
        release.date = date.substr(0, 10);
    return release;
}

// One word for all of the checks of the newest commit on main: a failed one first, then one still running.
inline std::optional<Ci> readChecks(const std::string& body) {
    const auto found = detail::object(body);
    if (!found) return std::nullopt;
    const auto total = detail::count(*found, L"total_count");
    if (!total || !detail::is(*found, L"check_runs", JsonValueType::Array)) return std::nullopt;
    const auto runs = found->GetNamedArray(L"check_runs");
    bool running = false;
    for (const auto& value : runs) {
        if (value.ValueType() != JsonValueType::Object) return std::nullopt;
        const auto run = value.GetObject();
        if (detail::text(run, L"status") != L"completed") {
            running = true;
            continue;
        }
        const auto end = detail::text(run, L"conclusion");
        if (end != L"success" && end != L"neutral" && end != L"skipped") return Ci::failure;
    }
    if (running) return Ci::running;
    if (*total > static_cast<long long>(runs.Size())) return Ci::tooMany; // The rest were not sent.
    return *total ? Ci::success : Ci::none;
}
}
