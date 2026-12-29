// Built only by probe.py. No windows, registry, network or user data.
#include "core/data_profile.h"
#include "update/package_path.h"
#include "update/semver.h"
#include <algorithm>
#include <cassert>
#include <charconv>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>

namespace fs = std::filesystem;

namespace recovery {
using HWND = void*;
using DWORD = std::uint32_t;
using UINT_PTR = std::uintptr_t;
using ULONGLONG = std::uint64_t;
#include "journal.inc"

void run() {
    const std::string header = "DesktopExtension taskbar 1\n";
    const auto good = parseJournal(header + "12 34 56\n");
    assert(good.status == JournalStatus::complete && good.trays.size() == 1);
    for (const auto* tail : {"", "12 34 5", "12 34 0\n", "12 4294967296 56\n", "12 34 56 x\n"})
        assert(parseJournal(header + tail).status == JournalStatus::corrupt);
    const auto bad = parseJournal(header + "12 34 56\n7 8");
    assert(bad.status == JournalStatus::corrupt && bad.trays.size() == 1);
    using Windows = std::vector<HWND>;
    const auto first = reinterpret_cast<HWND>(12);
    int second{};
    Windows hidden, requested;
    TrayWindows shell{[](const Tray&) { return true; }, [&] { return Windows{first, &second}; },
        [&](const Windows& targets) { requested = targets; return hidden; }};
    assert(restoreJournal(good, false, shell).action == JournalAction::remove);
    assert(requested == Windows{first});
    hidden = {&second};
    const auto pending = restoreJournal(bad, false, shell);
    assert(!pending.restored && pending.action == JournalAction::keep && requested.size() == 2);
    hidden.clear();
    assert(restoreJournal(bad, false, shell).action == JournalAction::quarantine);
    const auto locked = restoreJournal({JournalStatus::unreadable, {}}, true, shell);
    assert(!locked.restored && locked.revealed && locked.action == JournalAction::keep);
    std::cout << "OK: tray journal parsing, partial restore, quarantine, unreadable record\n";
}
}

namespace settings {
// Model only the outcomes consumed by loadFrom/saveTo, including a successful ReplaceFileW.
// "bad" means syntactically invalid, "partial" means a typed field was ignored.
enum class Loaded { yes, held, unusable };
const fs::path mainFile = "profile/settings.json", backup = "profile/settings.json.bak";
std::map<fs::path, std::string> files;
constexpr int INVALID_FILE_ATTRIBUTES = -1;
int GetFileAttributesW(const char* path) { return files.contains(path) ? 0 : INVALID_FILE_ATTRIBUTES; }

struct Config {
    struct Unread { bool settings{}, backup{}; };
    bool hideTaskbar{true}, reserveTop{true};
    std::string value{"defaults"};
    std::vector<std::wstring> ignored;
    static Config loadFrom(const fs::path&, std::wstring_view*, Unread*);
    bool saveTo(const fs::path&, Unread&) const;
    bool exportTo(const fs::path& path, bool keep = true) const {
        if (keep && files.contains(path)) files[backup] = files.at(path);
        files[path] = value;
        return true;
    }
};

Loaded readPatiently(const fs::path& path, Config& c) {
    if (!files.contains(path) || files.at(path) == "bad") return Loaded::unusable;
    if (files.at(path) == "locked") return Loaded::held;
    c.value = files.at(path);
    if (c.value == "partial") {
        c.ignored.push_back(L"light");
        c.value = "usable fields";
    }
    return Loaded::yes;
}

bool moveAside(fs::path path, bool stay = false) {
    if (!files.contains(path) || files.at(path) == "locked") return false;
    files[path.string() + ".invalid-1"] = files.at(path);
    if (!stay) files.erase(path);
    return true;
}
#include "config.inc"

void run() {
    Config::Unread pending{};
    const auto load = [&] {
        pending = {};
        return Config::loadFrom("profile", nullptr, &pending);
    };
    files = {{backup, "old"}};
    assert(load().value == "old");
    files[mainFile] = "bad";
    assert(load().value == "old" && files.at(mainFile) == "old");
    assert(files.at("profile/settings.json.invalid-1") == "bad");
    files = {{mainFile, "partial"}, {backup, "old"}};
    assert(load().value == "usable fields" && files.at(backup) == "old");
    assert(files.at("profile/settings.json.invalid-1") == "partial");
    files = {{mainFile, "locked"}, {backup, "old"}};
    auto c = load();
    assert(c.value == "old" && pending.settings && !c.saveTo("profile", pending));
    files[mainFile] = "new";
    assert(c.saveTo("profile", pending) && files.at("profile/settings.json.invalid-1") == "new");
    std::cout << "OK: missing, damaged, partial and locked primary settings (simulated I/O)\n";
    files = {{mainFile, "bad"}, {backup, "bad"}};
    c = load();
    assert(!c.hideTaskbar && !c.reserveTop && files.at(backup) == "bad");
    const bool wrote = c.saveTo("profile", pending);
    const bool kept = files[backup] == "bad" || files.contains("profile/settings.json.bak.invalid-1");
    std::cout << "OBSERVE: both damaged, next save=" << wrote << ", bad .bak retained=" << kept << '\n';
}
}

int main() {
    using namespace dx;
    using namespace dx::update;
    std::vector<std::wstring> args{L"--dev-profile", L"--keep-taskbar", L"--settings"};
    assert(takeDataProfile(args) == DataProfile::development && args.size() == 2);
    args = {L"--exit", L"--dev-profile"};
    assert(!takeDataProfile(args));
    args = {L"--dev-profile", L"--dev-profile"};
    assert(!takeDataProfile(args));
    assert(profileDirectory("local", DataProfile::development) == "local/DesktopExtension.Dev");
    assert(profileDirectory("local", DataProfile::product) == "local/DesktopExtension");
    const auto v8 = parseVersion(L"v0.1.0-alpha.8");
    const auto v9 = parseVersion(L"0.1.0-alpha.9");
    assert(v8 && v9 && compareVersions(*v8, *v9) < 0);
    assert(compareVersions(*v9, parseVersion(L"0.1.0-alpha.10").value()) < 0);
    assert(compareVersions(*v9, parseVersion(L"0.1.0").value()) < 0);
    assert(!parseVersion(L"0.1.0-alpha.09"));
    assert(safePackagePath(L"Luardex.exe") && safePackagePath(L"LuardexUpdater.exe"));
    for (auto name : {L"../x", L"dir/NUL.txt", L"file.", L"dir//file", L"x:y", L"a/b/c/d/e"})
        assert(!safePackagePath(name));
    std::cout << "OK: profile arguments, directories, version order and package paths\n";
    recovery::run();
    settings::run();
}
