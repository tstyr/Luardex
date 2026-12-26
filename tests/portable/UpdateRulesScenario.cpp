// Limits shared by the updater and plugin packages. Exercise the real parsers without any file I/O.
#include "update/package_path.h"
#include "update/semver.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dx::update;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "update rules: %s\n", what);
    std::exit(1);
}

Version parsed(std::wstring_view text) {
    const auto version = parseVersion(text);
    if (!version) {
        std::fprintf(stderr, "update rules: rejected %ls\n", std::wstring(text).c_str());
        std::exit(1);
    }
    return *version;
}

void versions() {
    const std::wstring digits(18, L'9');
    require(parseVersion(digits + L".0.0") && !parseVersion(digits + L"0.0.0"), "18 digits in the core");
    require(parseVersion(L"1.0.0-" + digits) && !parseVersion(L"1.0.0-" + digits + L"0"),
        "18 digits in a numeric prerelease identifier");
    require(!parseVersion(L"1.0.0-rc.01") && parseVersion(L"1.0.0-rc.01a+001"),
        "leading zeroes in words and metadata only");

    const auto body = L"1.0.0-" + std::wstring(122, L'a');
    const auto tagged = parseVersion(L"v" + body);
    require(tagged && tagged->text() == body && !parseVersion(L"v" + body + L"a"),
        "the 128 character limit excludes the tag prefix");
    const auto build = parsed(L"v1.0.0-rc.9+build.001");
    require(build.text() == L"1.0.0-rc.9", "normalization keeps the prerelease");

    // Every pair, including equal versions. Lexical order alone puts 10 before 9.
    std::vector<Version> ordered;
    for (const auto* text : {L"1.0.0-rc", L"1.0.0-rc.9", L"1.0.0-rc.10", L"1.0.0-rc.999999999999999999",
             L"1.0.0-rc.A", L"1.0.0-rc.a", L"1.0.0", L"1.0.1-0"}) {
        ordered.push_back(parsed(text));
        require(ordered.back().text() == text, "canonical version round trip");
    }
    for (size_t i = 0; i < ordered.size(); ++i) {
        for (size_t j = 0; j < ordered.size(); ++j) {
            const int order = compareVersions(ordered[i], ordered[j]);
            require((order < 0) == (i < j) && (order > 0) == (i > j), "prerelease precedence");
        }
    }
    require(compareVersions(build, ordered[1]) == 0, "metadata and v do not change precedence");
}

void paths() {
    const std::wstring segment(64, L'x');
    const auto path = segment + L"/" + segment + L"/" + std::wstring(30, L'y');
    require(safePackagePath(segment) && !safePackagePath(segment + L"x"), "64 characters per segment");
    require(safePackagePath(path) && !safePackagePath(path + L"y"), "160 characters including separators");
    require(safePackagePath(L"a/b/c/d") && !safePackagePath(L"a/b/c/d/e"), "at most four segments");
    for (const auto* name : {L"Console", L"com10", L"lpt", L"auxiliary", L"my file", L"~name"})
        require(safePackagePath(L"data/" + std::wstring(name) + L".txt"), "allowed similar names");
    for (const auto* name : {L"nUl .txt", L"CoNIn$", L"conout$.txt", L"LpT0", L"cOm9.log", L"app~1",
             L"", L"..", L"data.", L" data", L"data ", L"a:b", L"a\\b", L"\x7f"})
        require(!safePackagePath(L"data/" + std::wstring(name) + L"/x"), "invalid intermediate segment");
    require(!safePackagePath(std::wstring_view(L"a\0b", 3)), "embedded NUL");
}
}

int main() {
    versions();
    paths();
}
