// Installing, repairing, updating and removing in a scratch directory. Menus, the desktop, the data
// folder and the registry keys are all the test's own. Arguments: scratch folder, the stand-in
// application and the launcher.
#include "test_support.h"
#include "setup/setup.h"
#include "update/files.h"
#include "update/process_platform.h"
#include "core/data_profile.h"
#include "services/startup_entry.h"
#include <shellapi.h>
#include <winrt/base.h>
#include <fstream>
#include <map>

using namespace dx::update;
using namespace dx::setup;
namespace fs = std::filesystem;
using fs::path;

namespace {
path scratch, testApp, launcher;

void write(const path& file, const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes;
}
std::string read(const path& file) { return readSmallFile(file, 1 << 24).value_or("<missing>"); }

struct FakePlatform : Platform {
    bool stops{true}, healthy{};
    int calls{};
    bool stop(std::wstring& error) override {
        ++calls;
        if (!stops) error = L"still running";
        return stops;
    }
    bool probe(const path&, std::wstring&) override { return healthy; }
    bool launch(const path&) override { return false; }
};
struct Crash {};

const std::wstring registry = L"Software\\LuardexSetupTest\\" + std::to_wstring(GetCurrentProcessId());
std::wstring registryText(const std::wstring& key, const wchar_t* name) {
    wchar_t text[2048]{};
    DWORD size = sizeof(text);
    return RegGetValueW(HKEY_CURRENT_USER, (registry + L"\\" + key).c_str(), name, RRF_RT_REG_SZ, nullptr, text,
        &size) == ERROR_SUCCESS ? text : L"";
}

struct World {
    path base, root;
    Places places;
    FakePlatform platform;
    World(const char* name) {
        base = test::freshDirectory(scratch, name);
        root = base / L"programs dir" / L"Luardex";
        places.product = L"Luardex Test " + test::widen(name);
        places.registry = registry;
        places.programs = base / L"menu";
        places.desktop = base / L"desktop";
        places.data = base / L"data";
        write(places.data / L"settings.json", "{\"schemaVersion\":1,\"mark\":\"original\"}");
        write(places.data / L"plugins" / L"sample" / L"plugin.exe", "plugin program");
    }
    std::map<std::wstring, Payload> packed;
    // Packed once for each version: nothing changes a package after it was written.
    Payload payload(const std::wstring& version) {
        if (const auto found = packed.find(version); found != packed.end()) return found->second;
        const auto folder = base / L"payload" / version;
        write(folder / L"about.txt", test::narrow(version));
        const std::vector<PackSource> parts{{L"Luardex.exe", testApp}, {L"LuardexUpdater.exe", testApp},
            {L"about.txt", folder / L"about.txt"}, {launcherEntry, launcher}};
        std::wstring error;
        CHECK(writePackage(folder / L"payload.zip", parts, error));
        Payload result{folder / L"payload.zip", {}, version};
        for (const auto& part : parts) result.files.push_back(*describeFile(part.name, part.file));
        packed.emplace(version, result);
        return result;
    }
    path self() {
        const auto file = base / L"download" / L"LuardexSetup.exe";
        if (!fs::exists(file)) write(file, "the installer");
        return file;
    }
    Report put(const std::wstring& version, const Choices& choices = {}, const Fault& fault = {}) {
        return install(places, root, payload(version), choices, platform, self(), fault);
    }
    Report remove(bool deleteData = false) { return uninstall(places, root, deleteData, platform, self()); }
    std::wstring current() { const auto i = readInstallation(Layout{root}); return i ? i->current : L""; }
    std::wstring previous() { const auto i = readInstallation(Layout{root}); return i ? i->previous : L""; }
    bool intact() {
        const auto folder = Layout{root}.version(current());
        const auto files = readFileList(folder);
        std::wstring error;
        return files && verifyFiles(folder, *files, error);
    }
    path startLink() { return places.programs / (places.product + L".lnk"); }
    path desktopLink() { return places.desktop / (places.product + L".lnk"); }
    std::wstring runValue() { return registryText(L"Run", places.product.c_str()); }
    std::wstring registered(const wchar_t* name) { return registryText(L"Uninstall\\" + places.product, name); }
    bool dataKept() {
        return read(places.data / L"settings.json").find("original") != std::string::npos &&
            read(places.data / L"plugins" / L"sample" / L"plugin.exe") == "plugin program";
    }
};

void installingAndRepairing() {
    World world("install");
    auto report = world.put(L"0.1.0");
    CHECK(report.outcome == Outcome::ok);
    if (report.outcome != Outcome::ok) std::printf("%s\n", test::narrow(report.message).c_str());
    CHECK(world.platform.calls == 0); // Nothing was there to stop.
    CHECK(world.current() == L"0.1.0" && world.previous().empty() && world.intact());
    CHECK(sha256Hex(read(world.root / L"Luardex.exe")) == sha256Hex(read(launcher)));
    CHECK(read(world.root / L"LuardexSetup.exe") == "the installer");
    CHECK(!fs::exists(Layout{world.root}.version(L"0.1.0") / L"launcher"));
    CHECK(fs::exists(world.startLink()) && !fs::exists(world.desktopLink()) && world.runValue().empty());
    CHECK(world.registered(L"DisplayVersion") == L"0.1.0");
    CHECK(world.registered(L"InstallLocation") == world.root.wstring());
    CHECK(world.registered(L"UninstallString") == L"\"" + (world.root / L"LuardexSetup.exe").wstring() +
        L"\" --uninstall");
    CHECK(registeredRoot(world.places) == world.root);

    // The updater keeps the version in the list of applications: of this installation alone, and it makes no entry.
    const auto listed = registry + L"\\Uninstall\\" + world.places.product;
    CHECK(listVersion(listed, world.root, L"0.1.9") && world.registered(L"DisplayVersion") == L"0.1.9");
    CHECK(listVersion(listed, world.root.parent_path(), L"0.2.0") && world.registered(L"DisplayVersion") == L"0.1.9");
    CHECK(listVersion(listed + L" elsewhere", world.root, L"0.2.0"));
    CHECK(registryText(L"Uninstall\\" + world.places.product + L" elsewhere", L"DisplayVersion").empty());
    CHECK(listedKey(false) == Places{}.registry + L"\\Uninstall\\" + Places{}.product);

    // Choices are kept by a later run that says nothing about them, and repairing restores files.
    CHECK(world.put(L"0.1.0", {false, true, true}).outcome == Outcome::ok);
    CHECK(!fs::exists(world.startLink()) && fs::exists(world.desktopLink()));
    CHECK(world.runValue() == L"\"" + (world.root / L"Luardex.exe").wstring() + L"\"");
    write(Layout{world.root}.version(L"0.1.0") / L"about.txt", "damaged");
    fs::remove(Layout{world.root}.version(L"0.1.0") / L"files.list");
    fs::remove(world.root / L"Luardex.exe");
    write(world.places.data / L"update-trust.state", "junk");
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok && world.intact());
    CHECK(fs::exists(world.root / L"Luardex.exe") && !fs::exists(world.places.data / L"update-trust.state"));
    CHECK(!fs::exists(world.startLink()) && fs::exists(world.desktopLink()) && !world.runValue().empty());
    CHECK(world.put(L"0.1.0", {true, false, false}).outcome == Outcome::ok);
    CHECK(fs::exists(world.startLink()) && !fs::exists(world.desktopLink()) && world.runValue().empty());
    CHECK(world.dataKept() && world.previous().empty());

    // The launcher at the root starts what was installed.
    std::wstring command = L"\"" + (world.root / L"Luardex.exe").wstring() + L"\" --exit";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    DWORD code = 100;
    if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child)) {
        if (WaitForSingleObject(child.hProcess, 15000) == WAIT_OBJECT_0) GetExitCodeProcess(child.hProcess, &code);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    CHECK(code == 7);
}

// The settings of the application and the installer write one and the same entry for the start after the sign-in.
void startAtSignIn() {
    World world("sign-in");
    CHECK(dx::startupPlace(L"C:\\Luardex.exe", false).name == Places{}.product);
    CHECK(dx::startupPlace(L"C:\\Luardex.exe", false).registry == Places{}.registry);
    for (const bool development : {false, true}) {
        world.places.development = development;
        auto place = dx::startupPlace(world.root / L"Luardex.exe", development);
        place.registry = registry;
        place.name = world.places.product;
        CHECK(world.put(L"0.1.0", {true, false, true}).outcome == Outcome::ok);
        CHECK(dx::readStartup(place) == dx::StartupEntry::on);
        CHECK(dx::writeStartup(place, false) && world.runValue().empty());
        CHECK(world.put(L"0.1.0").outcome == Outcome::ok && world.runValue().empty()); // A repair keeps what was chosen.
        CHECK(dx::writeStartup(place, true));
        CHECK(world.put(L"0.1.0").outcome == Outcome::ok && dx::readStartup(place) == dx::StartupEntry::on);
        CHECK(world.remove().outcome == Outcome::ok && world.runValue().empty());
    }
}

// The commands the installer registers have to be accepted by the programs they start.
void developmentProfile() {
    World world("dev");
    world.places.development = true;
    CHECK(world.put(L"0.1.0", {true, true, true}).outcome == Outcome::ok);
    CHECK(world.runValue() == L"\"" + (world.root / L"Luardex.exe").wstring() + L"\" --dev-profile");
    const auto command = world.registered(L"QuietUninstallString");
    int count{};
    const auto parts = CommandLineToArgvW(command.c_str(), &count);
    std::vector<std::wstring> arguments;
    for (int i = 1; parts && i < count; ++i) arguments.emplace_back(parts[i]);
    if (parts) LocalFree(parts);
    CHECK(dx::takeDataProfile(arguments) == dx::DataProfile::development);
    CHECK((arguments == std::vector<std::wstring>{L"--uninstall", L"--silent"}));
    CHECK(world.remove().outcome == Outcome::ok);
}

void updatingOver() {
    World world("upgrade");
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
    CHECK(world.put(L"0.2.0").outcome == Outcome::ok);
    CHECK(world.current() == L"0.2.0" && world.previous() == L"0.1.0" && world.platform.calls == 1);
    CHECK(read(Layout{world.root}.snapshots() / L"0.2.0" / L"settings.json").find("original") != std::string::npos);
    CHECK(world.put(L"0.3.0").outcome == Outcome::ok);
    CHECK(world.previous() == L"0.2.0" && !fs::exists(Layout{world.root}.version(L"0.1.0")));

    auto report = world.put(L"0.2.0");
    CHECK(report.outcome == Outcome::newer && world.current() == L"0.3.0");
    CHECK(world.put(L"0.2.0", {{}, {}, {}, true}).outcome == Outcome::ok);
    CHECK(world.current() == L"0.2.0" && world.previous() == L"0.3.0");

    world.platform.stops = false;
    report = world.put(L"0.4.0");
    CHECK(report.outcome == Outcome::running && report.message == L"still running");
    CHECK(world.current() == L"0.2.0" && !fs::exists(Layout{world.root}.version(L"0.4.0")) && world.intact());
    CHECK(world.dataKept());
}

void pendingUpdate() {
    for (const bool development : {false, true}) {
        World world(development ? "pending-dev" : "pending");
        world.places.development = development;
        CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
        CHECK(world.put(L"0.2.0").outcome == Outcome::ok);
        const Layout layout{world.root};
        CHECK(writeRecord(layout.transactionState(), {{"from", L"0.2.0"}, {"to", L"0.1.0"},
            {"step", L"applying"}, {"manual", L"1"}, {"ran", L"0"}, {"earlier", L"0.1.0"},
            {"profile", development ? L"development" : L"product"}}));
        const int calls = world.platform.calls;
        for (const DWORD share : {DWORD{FILE_SHARE_READ}, DWORD{0}}) {
            const auto held = CreateFileW(layout.transactionState().c_str(), GENERIC_READ, share, nullptr,
                OPEN_EXISTING, 0, nullptr);
            CHECK(held != INVALID_HANDLE_VALUE);
            CHECK(world.put(L"0.3.0").outcome == Outcome::failed);
            CloseHandle(held);
            CHECK(world.platform.calls == calls && interrupted(layout));
            CHECK(world.current() == L"0.2.0" && world.previous() == L"0.1.0" && world.intact());
            CHECK(world.registered(L"DisplayVersion") == world.current());
            CHECK(!fs::exists(layout.version(L"0.3.0")) && fs::exists(layout.version(world.previous())));
        }
        CHECK(world.put(L"0.3.0").outcome == Outcome::failed);
        // The original updater can itself need repair. A cut during repair must leave recovery possible.
        fs::remove(layout.version(L"0.2.0") / L"LuardexUpdater.exe");
        try {
            world.put(L"0.2.0", {}, [](const char* at) { if (std::string_view(at) == "placed") throw Crash{}; });
            CHECK(false);
        } catch (const Crash&) {}
        CHECK(interrupted(layout) && world.intact());
        CHECK(world.put(L"0.2.0").outcome == Outcome::ok && !interrupted(layout));
        CHECK(world.put(L"0.3.0").outcome == Outcome::ok);
        Environment environment{};
        environment.layout = layout;
        environment.data = world.places.data;
        environment.development = development;
        recoverUpdate(environment, world.platform, false);
        CHECK(world.current() == L"0.3.0" && world.registered(L"DisplayVersion") == world.current());
        CHECK(world.previous() == L"0.2.0" && fs::exists(layout.version(world.previous())));
        CHECK(world.intact() && world.dataKept());
    }
    // A failed update already switched the pointer. Repair still needs explicit downgrade consent.
    World world("pending-switch");
    const Layout layout{world.root};
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
    CHECK(world.put(L"0.2.0").outcome == Outcome::ok);
    CHECK(writeRecord(layout.transactionState(), {{"from", L"0.1.0"}, {"to", L"0.2.0"},
        {"step", L"health-checking"}, {"ran", L"1"}}));
    write(world.places.data / L"settings.json", "changed");
    CHECK(world.put(L"0.1.0").outcome == Outcome::newer && interrupted(layout));
    CHECK(world.put(L"0.1.0", {{}, {}, {}, true}).outcome == Outcome::ok);
    CHECK(world.current() == L"0.1.0" && world.previous().empty() && !interrupted(layout));
    CHECK(world.registered(L"DisplayVersion") == world.current() && world.dataKept());
}

const std::string originalSettings = "{\"schemaVersion\":1,\"mark\":\"original\"}";
const std::string changedSettings = "{\"schemaVersion\":1,\"mark\":\"original\",\"changed\":true}";
// The consents of going back and of giving up what was before the unfinished update.
const Choices downgrade{{}, {}, {}, true}, discardUpdate{{}, {}, {}, false, true}, both{{}, {}, {}, true, true};

// An update from 0.1.0 to 0.2.0 that was cut off in its health check, with settings changed since.
void cutOff(World& world) {
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
    CHECK(world.put(L"0.2.0").outcome == Outcome::ok);
    CHECK(writeRecord(Layout{world.root}.transactionState(), {{"from", L"0.1.0"}, {"to", L"0.2.0"},
        {"step", L"health-checking"}, {"ran", L"1"}, {"indexed", L"1"}}));
    write(world.places.data / L"settings.json", changedSettings);
}
void spoil(World& world, const std::string& damage) {
    const Layout layout{world.root};
    const auto copy = layout.snapshots() / L"0.2.0";
    if (damage == "cut") write(layout.transactionState(), "luardex-record 1\nfrom 0.1.0\nto 0.");
    else if (damage == "nofrom") CHECK(writeRecord(layout.transactionState(), {{"to", L"0.2.0"},
        {"step", L"health-checking"}, {"ran", L"1"}}));
    else if (damage == "gone") fs::remove_all(copy);
    else write(copy / L"settings.json", "altered");
}
std::vector<path> setAside(const Layout& layout) {
    std::vector<path> found;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(layout.updates(), error))
        if (entry.path().filename().wstring().starts_with(L"transaction.state.invalid-")) found.push_back(entry.path());
    return found;
}
bool namesConsent(const Report& report) {
    return report.outcome == Outcome::failed && report.message.find(L"--discard-update-record") != std::wstring::npos;
}
// The settings copies that were set aside; not below snapshots, where an update removes what it does not know.
std::vector<path> copiesAside(const Layout& layout) {
    std::vector<path> found;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(layout.updates(), error))
        if (entry.path().filename().wstring().starts_with(L"snapshot-")) found.push_back(entry.path());
    return found;
}
// Returning to the previous version, as the settings page asks the updater to.
bool returnsToPrevious(World& world) {
    Environment environment{};
    environment.layout = Layout{world.root};
    environment.data = world.places.data;
    world.platform.healthy = true;
    const auto previous = world.previous();
    const auto status = rollbackUpdate(environment, world.platform);
    world.platform.healthy = false;
    if (status.state != State::completed) std::printf("%s\n", test::narrow(status.message).c_str());
    return status.state == State::completed && world.current() == previous;
}

// A damaged record or settings copy: every installer can repair, but only with consent.
void brokenUpdate() {
    for (const std::string damage : {"cut", "nofrom", "gone", "altered"}) {
        const bool copy = damage == "gone" || damage == "altered";
        for (const std::wstring version : {L"0.1.0", L"0.2.0", L"0.3.0"}) {
            World world(("bad-" + damage + "-" + test::narrow(version)).c_str());
            cutOff(world);
            spoil(world, damage);
            const Layout layout{world.root};
            const auto record = read(layout.transactionState());
            const bool older = version == L"0.1.0";
            const auto untouched = [&] {
                return read(layout.transactionState()) == record && setAside(layout).empty() &&
                    world.current() == L"0.2.0" && world.intact() && settingsRestorePending(layout);
            };
            CHECK(namesConsent(world.put(version, older ? downgrade : Choices{})) && untouched());
            // The consent does not stand in for the one to go back to an older version.
            if (older) CHECK(world.put(version, discardUpdate).outcome == Outcome::newer && untouched());
            CHECK(world.put(version, older ? both : discardUpdate).outcome == Outcome::ok);
            CHECK(!settingsRestorePending(layout) && !fs::exists(layout.transactionState()));
            const auto aside = setAside(layout);
            CHECK(aside.size() == 1 && read(aside.front()) == record);
            CHECK(read(world.places.data / L"settings.json") == changedSettings);
            CHECK(world.current() == version && world.intact() && world.registered(L"DisplayVersion") == version);
            // A readable transaction says that 0.2.0 never reported healthy, so it is not kept to return to.
            const std::wstring previous = version == L"0.2.0" ? L"0.1.0"
                : copy ? (older ? L"" : L"0.1.0") : L"0.2.0";
            CHECK(world.previous() == previous);
            // Only a copy that cannot be used is moved, under the same suffix as the record.
            const auto copies = copiesAside(layout);
            if (damage != "altered") CHECK(copies.empty());
            else if (copies.size() != 1 || aside.size() != 1) CHECK(false);
            else {
                const auto suffix = aside.front().filename().wstring().substr(std::wstring(L"transaction.state").size());
                CHECK(copies.front().filename().wstring() == L"snapshot-0.2.0" + suffix);
                CHECK(read(copies.front() / L"settings.json") == "altered");
            }
            // The copy for a version switched to stands under its own name.
            if (version != L"0.2.0")
                CHECK(read(layout.snapshots() / version / L"settings.json") == changedSettings &&
                    !fs::exists(layout.snapshots() / (version + L"~new")));
            // Nothing that was left behind stops a later return, and what was set aside outlives it.
            if (version == L"0.2.0") CHECK(returnsToPrevious(world) && copiesAside(layout) == copies);
        }
    }
    // Where the record cannot be read at all, removing with the settings kept and installing again is the way.
    {
        World world("bad-reinstall");
        cutOff(world);
        spoil(world, "cut");
        const Layout layout{world.root};
        CHECK(world.remove().outcome == Outcome::ok && !fs::exists(layout.updates()));
        CHECK(world.put(L"0.3.0").outcome == Outcome::ok && !settingsRestorePending(layout));
        CHECK(read(world.places.data / L"settings.json") == changedSettings);
    }
    // A damaged record does not say which copy it needs: each one that cannot be used is moved.
    {
        World world("bad-both");
        cutOff(world);
        spoil(world, "altered");
        spoil(world, "cut");
        const Layout layout{world.root};
        CHECK(world.put(L"0.2.0", discardUpdate).outcome == Outcome::ok);
        CHECK(setAside(layout).size() == 1 && copiesAside(layout).size() == 1);
        CHECK(returnsToPrevious(world));
    }
    // A copy held open cannot be moved: the record stays, and the same run again finishes.
    {
        World world("bad-copy-held");
        cutOff(world);
        spoil(world, "altered");
        const Layout layout{world.root};
        const auto held = CreateFileW((layout.snapshots() / L"0.2.0" / L"settings.json").c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(held != INVALID_HANDLE_VALUE);
        CHECK(world.put(L"0.3.0", discardUpdate).outcome == Outcome::failed);
        CHECK(settingsRestorePending(layout) && setAside(layout).empty() && copiesAside(layout).empty());
        CloseHandle(held);
        CHECK(world.put(L"0.3.0", discardUpdate).outcome == Outcome::ok && !settingsRestorePending(layout));
        CHECK(setAside(layout).size() == 1 && copiesAside(layout).size() == 1);
        CHECK(read(layout.snapshots() / L"0.3.0" / L"settings.json") == changedSettings);
        CHECK(!fs::exists(layout.snapshots() / L"0.3.0~new"));
    }
    // The new copy cannot be put in its place after the record was set aside: the same version run again,
    // which needs no consent any more, finishes it.
    {
        World world("bad-copy-late");
        cutOff(world);
        spoil(world, "altered");
        const Layout layout{world.root};
        const auto target = layout.snapshots() / L"0.3.0";
        write(target / L"held.txt", "held");
        const auto held = CreateFileW((target / L"held.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
            OPEN_EXISTING, 0, nullptr);
        CHECK(held != INVALID_HANDLE_VALUE);
        CHECK(world.put(L"0.3.0", discardUpdate).outcome == Outcome::failed);
        CHECK(!settingsRestorePending(layout) && setAside(layout).size() == 1 && world.current() == L"0.3.0");
        CHECK(fs::exists(layout.snapshots() / L"0.3.0~new"));
        CloseHandle(held);
        CHECK(world.put(L"0.3.0").outcome == Outcome::ok);
        CHECK(read(target / L"settings.json") == changedSettings && !fs::exists(layout.snapshots() / L"0.3.0~new"));
        // A waiting copy that a later switch finds is older than the one it takes.
        CHECK(world.put(L"0.2.0", downgrade).outcome == Outcome::ok);
        write(layout.snapshots() / L"0.3.0~new" / L"settings.json", "stale");
        write(layout.snapshots() / L"0.3.0~new" / L"snapshot.index", "stale");
        CHECK(world.put(L"0.3.0").outcome == Outcome::ok);
        CHECK(read(target / L"settings.json") == changedSettings && !fs::exists(layout.snapshots() / L"0.3.0~new"));
    }
    // Cut off between the copy and the record.
    {
        World world("bad-copy-cut");
        cutOff(world);
        spoil(world, "altered");
        const Layout layout{world.root};
        bool crashed = false;
        try {
            world.put(L"0.3.0", discardUpdate, [](const char* at) {
                if (std::string_view(at) == "copies-aside") throw Crash{};
            });
        } catch (const Crash&) { crashed = true; }
        CHECK(crashed && settingsRestorePending(layout) && setAside(layout).empty() && copiesAside(layout).size() == 1);
        CHECK(world.put(L"0.3.0", discardUpdate).outcome == Outcome::ok && !settingsRestorePending(layout));
        CHECK(read(layout.snapshots() / L"0.3.0" / L"settings.json") == changedSettings);
    }
    // Cut off before the version was switched, then repaired with the version it was going to: the new copy
    // has the name of the damaged one, and must not stand in its place while the record is still there.
    {
        World world("bad-unswitched");
        cutOff(world);
        const Layout layout{world.root};
        CHECK(writeInstallation(layout, {L"0.1.0", L""}));
        spoil(world, "altered");
        bool crashed = false;
        try {
            world.put(L"0.2.0", discardUpdate, [](const char* at) {
                if (std::string_view(at) == "placed") throw Crash{};
            });
        } catch (const Crash&) { crashed = true; }
        CHECK(crashed && inspectUpdate(layout).kind == UpdateState::Kind::unrestorable);
        CHECK(world.put(L"0.2.0", discardUpdate).outcome == Outcome::ok && !settingsRestorePending(layout));
        const auto copies = copiesAside(layout);
        CHECK(copies.size() == 1 && read(copies.front() / L"settings.json") == "altered");
        CHECK(read(layout.snapshots() / L"0.2.0" / L"settings.json") == changedSettings);
    }
    // Held by another program is not damaged, whatever was consented to.
    {
        World world("bad-held");
        cutOff(world);
        const Layout layout{world.root};
        const auto copy = layout.snapshots() / L"0.2.0";
        const auto hold = [](const path& file, DWORD share) {
            const auto held = CreateFileW(file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
            CHECK(held != INVALID_HANDLE_VALUE);
            return held;
        };
        for (const path& file : {layout.transactionState(), copy / L"settings.json", copy / L"snapshot.index"}) {
            const auto held = hold(file, 0);
            for (const std::wstring version : {L"0.1.0", L"0.2.0", L"0.3.0"}) {
                const auto report = world.put(version, both);
                CHECK(report.outcome == Outcome::failed && !namesConsent(report));
            }
            CloseHandle(held);
            CHECK(interrupted(layout) && setAside(layout).empty() && world.current() == L"0.2.0" && world.intact());
        }
        spoil(world, "cut");
        auto held = hold(layout.transactionState(), 0);
        CHECK(!namesConsent(world.put(L"0.2.0", discardUpdate)) && setAside(layout).empty());
        CloseHandle(held);
        // Readable but not renamable: the repair does not count as done, and can be run again.
        held = hold(layout.transactionState(), FILE_SHARE_READ);
        CHECK(world.put(L"0.2.0", discardUpdate).outcome == Outcome::failed);
        CHECK(settingsRestorePending(layout) && setAside(layout).empty());
        CloseHandle(held);
        CHECK(world.put(L"0.2.0", discardUpdate).outcome == Outcome::ok && !settingsRestorePending(layout));
        CHECK(setAside(layout).size() == 1);
    }
    // A repair that was cut off leaves the record in place.
    {
        World world("bad-repair-cut");
        cutOff(world);
        spoil(world, "gone");
        const Layout layout{world.root};
        bool crashed = false;
        try {
            world.put(L"0.2.0", discardUpdate, [](const char* at) { if (std::string_view(at) == "placed") throw Crash{}; });
        } catch (const Crash&) { crashed = true; }
        CHECK(crashed && settingsRestorePending(layout) && setAside(layout).empty());
        CHECK(world.put(L"0.2.0", discardUpdate).outcome == Outcome::ok && !settingsRestorePending(layout));
    }
    // Another profile's transaction is not this installer's to give up.
    {
        World world("bad-profile");
        cutOff(world);
        const Layout layout{world.root};
        CHECK(writeRecord(layout.transactionState(), {{"from", L"0.1.0"}, {"to", L"0.2.0"},
            {"step", L"health-checking"}, {"ran", L"1"}, {"indexed", L"1"}, {"profile", L"development"}}));
        spoil(world, "gone");
        const auto report = world.put(L"0.2.0", both);
        CHECK(report.outcome == Outcome::failed && !namesConsent(report));
        CHECK(interrupted(layout) && setAside(layout).empty());
    }
    // A transaction that a recovery can finish is not given up, consent or not.
    for (const bool ran : {true, false}) {
        World world(ran ? "bad-healthy" : "bad-never-ran");
        cutOff(world);
        const Layout layout{world.root};
        if (!ran) {
            // Its settings copy is not needed, so losing it spoils nothing.
            CHECK(writeRecord(layout.transactionState(), {{"from", L"0.1.0"}, {"to", L"0.2.0"},
                {"step", L"applying"}, {"ran", L"0"}, {"indexed", L"1"}}));
            spoil(world, "gone");
        }
        for (const std::wstring version : {L"0.2.0", L"0.3.0"}) {
            const auto report = world.put(version, both);
            CHECK(report.outcome == Outcome::failed && !namesConsent(report));
        }
        CHECK(interrupted(layout) && setAside(layout).empty() && world.current() == L"0.2.0");
        // The version it returns to recovers it, as far as the record says the settings need it.
        CHECK(world.put(L"0.1.0", both).outcome == Outcome::ok && !interrupted(layout));
        CHECK(setAside(layout).empty());
        CHECK(read(world.places.data / L"settings.json") == (ran ? originalSettings : changedSettings));
    }
}

// What the window offers for an existing installation; 0.2.0 is installed and the update came from 0.1.0.
void offeredRepairs() {
    {
        World world("offer");
        cutOff(world);
        auto offer = repairOffer(world.root, L"0.1.0");
        CHECK(offer.repair && offer.returning && !offer.discardUpdate);
        offer = repairOffer(world.root, L"0.2.0");
        CHECK(offer.repair && !offer.returning && !offer.discardUpdate && offer.from == L"0.1.0");
        CHECK(!repairOffer(world.root, L"0.0.9").repair);
        spoil(world, "gone");
        offer = repairOffer(world.root, L"0.1.0");
        CHECK(offer.repair && offer.returning && offer.discardUpdate);
        CHECK(world.put(L"0.1.0", both).outcome == Outcome::ok);
        // With nothing unfinished, an older installer has nothing to repair.
        CHECK(world.put(L"0.2.0").outcome == Outcome::ok && !repairOffer(world.root, L"0.1.0").repair);
    }
    // What the window said is judged again before anything is changed.
    {
        World world("offer-again");
        cutOff(world);
        const Layout layout{world.root};
        const auto now = [&] { return repairOffer(world.root, L"0.1.0"); };
        auto shown = now();
        const Choices given{false, {}, {}, false, false};
        auto accepted = acceptRepair(shown, now(), given, true);
        CHECK(accepted && accepted->allowDowngrade && !accepted->discardUpdate && accepted->startMenu == false);
        // The update finishes while the window is open: going back would now be a plain downgrade.
        CHECK(writeRecord(layout.transactionState(), {{"from", L"0.1.0"}, {"to", L"0.2.0"}, {"step", L"completed"}}));
        CHECK(!acceptRepair(shown, now(), given, true));
        // It breaks while the window is open: nothing was said about losing settings.
        spoil(world, "cut");
        CHECK(!acceptRepair(shown, now(), given, true));
        // Said, and still so; the question after the install window does not accept going back.
        CHECK(writeRecord(layout.transactionState(), {{"from", L"0.1.0"}, {"to", L"0.2.0"},
            {"step", L"health-checking"}, {"ran", L"1"}, {"indexed", L"1"}}));
        spoil(world, "gone");
        shown = now();
        accepted = acceptRepair(shown, now(), given, true);
        CHECK(accepted && accepted->allowDowngrade && accepted->discardUpdate);
        accepted = acceptRepair(shown, now(), given, false);
        CHECK(accepted && !accepted->allowDowngrade && accepted->discardUpdate);
        // What the command line gave is kept.
        accepted = acceptRepair(shown, now(), downgrade, false);
        CHECK(accepted && accepted->allowDowngrade);
        // Another version was installed meanwhile.
        CHECK(writeInstallation(layout, {L"0.3.0", L""}) && !acceptRepair(shown, now(), given, true));
    }
    World world("offer-damaged");
    cutOff(world);
    spoil(world, "cut");
    // The record no longer says where the update came from.
    auto offer = repairOffer(world.root, L"0.1.0");
    CHECK(!offer.repair && !offer.returning && !offer.discardUpdate && offer.from.empty());
    offer = repairOffer(world.root, L"0.2.0");
    CHECK(offer.repair && !offer.returning && offer.discardUpdate);
}

void interruptions() {
    for (const char* point : {"extract", "staged", "placed", "switched"}) {
        World world(("cut-" + std::string(point)).c_str());
        CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
        bool crashed = false;
        try {
            world.put(L"0.2.0", {}, [&](const char* at) { if (std::string_view(at) == point) throw Crash{}; });
        } catch (const Crash&) { crashed = true; }
        CHECK(crashed);
        CHECK(world.current() == (std::string_view(point) == "switched" ? L"0.2.0" : L"0.1.0") && world.intact());
        CHECK(world.put(L"0.2.0").outcome == Outcome::ok);
        CHECK(world.current() == L"0.2.0" && world.previous() == L"0.1.0" && world.intact() && world.dataKept());
    }
    // A first install that was cut off can simply be run again.
    World world("cut-first");
    bool crashed = false;
    try { world.put(L"0.1.0", {}, [](const char* at) { if (std::string_view(at) == "placed") throw Crash{}; }); }
    catch (const Crash&) { crashed = true; }
    CHECK(crashed && world.current().empty());
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok && world.intact());
}

void refusedDirectories() {
    World world("directories");
    std::wstring error;
    CHECK(acceptableRoot(world.places, world.base / L"new", error));
    for (const path& bad : {path(L"C:\\"), path(L"relative\\Luardex"), path(L"\\\\server\\share\\Luardex"),
             world.places.data, world.places.data / L"program", world.base, world.base / L"a%b",
             world.base / L"sub" / L".." / L"x", world.base / std::wstring(200, L'x')})
        CHECK(!acceptableRoot(world.places, bad, error) && !error.empty());

    write(world.root / L"mine.txt", "mine");
    CHECK(world.put(L"0.1.0").outcome == Outcome::failed && !fs::exists(world.root / L"versions"));
    CHECK(world.remove(true).outcome == Outcome::failed && read(world.root / L"mine.txt") == "mine");
    CHECK(world.dataKept());
    fs::remove(world.root / L"mine.txt");
    // Folders with the right names are not an installation.
    write(world.root / L"versions" / L"thesis.txt", "mine");
    CHECK(world.remove().outcome == Outcome::failed && read(world.root / L"versions" / L"thesis.txt") == "mine");
    CHECK(world.platform.calls == 0);
    fs::remove_all(world.root);

    // A junction inside the directory leads writes nowhere.
    const auto outside = world.base / L"outside";
    write(outside / L"precious.txt", "precious");
    fs::create_directories(world.root);
    const auto junction = L"cmd /d /c mklink /J \"" + (world.root / L"updates").wstring() + L"\" \"" +
        outside.wstring() + L"\" >nul";
    CHECK(_wsystem(junction.c_str()) == 0 && isReparsePoint(world.root / L"updates"));
    CHECK(world.put(L"0.1.0").outcome == Outcome::failed);
    CHECK(read(outside / L"precious.txt") == "precious" &&
        std::distance(fs::directory_iterator(outside), fs::directory_iterator()) == 1);
}

// Folders that only look like an installation, leftovers of a cut-off run and the other profile.
void ownership() {
    World world("ownership");
    // The names an installation uses, holding the user's own files.
    write(world.root / L"versions" / L"1.0.0" / L"thesis.txt", "mine");
    write(world.root / L"updates" / L"download" / L"notes.txt", "mine");
    CHECK(world.put(L"0.1.0").outcome == Outcome::failed);
    CHECK(world.remove().outcome == Outcome::failed);
    CHECK(read(world.root / L"versions" / L"1.0.0" / L"thesis.txt") == "mine");
    CHECK(read(world.root / L"updates" / L"download" / L"notes.txt") == "mine");
    fs::remove_all(world.root);
    // A portable copy in a folder of its own is not taken over.
    write(world.root / L"Luardex.exe", "portable copy");
    CHECK(world.put(L"0.1.0").outcome == Outcome::failed && read(world.root / L"Luardex.exe") == "portable copy");
    fs::remove_all(world.root);

    // A registration alone does not make a folder removable.
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
    fs::remove(world.root / L"install.state");
    fs::remove(world.root / L"setup.marker");
    CHECK(world.remove().outcome == Outcome::failed && fs::exists(world.root / L"versions"));
    // But an entry whose folder is gone can be cleaned up.
    fs::remove_all(world.root);
    CHECK(world.remove().outcome == Outcome::ok && !registeredRoot(world.places) && !fs::exists(world.startLink()));

    // What a cut-off run leaves behind does not block the next one, and is removed with the rest.
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
    write(world.root / L"LuardexSetup.exe.new", "half");
    write(world.root / L"install.state.tmp-12-34", "half");
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok && !fs::exists(world.root / L"LuardexSetup.exe.new"));
    write(world.root / L"LuardexSetup.exe.new", "half");
    CHECK(world.remove().outcome == Outcome::ok && !fs::exists(world.root));

    // The other profile is refused both ways, with nothing touched.
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok);
    auto other = world.places;
    other.development = true;
    CHECK(uninstall(other, world.root, true, world.platform, world.self()).outcome == Outcome::failed);
    CHECK(install(other, world.root, world.payload(L"0.1.0"), {}, world.platform, world.self()).outcome ==
        Outcome::failed);
    CHECK(world.intact() && world.dataKept() && fs::exists(world.startLink()));
    CHECK(world.remove().outcome == Outcome::ok);

    // A blocked shortcut is reported, and the program can still be found and removed.
    fs::remove_all(world.places.programs);
    write(world.places.programs, "not a folder");
    CHECK(world.put(L"0.1.0").outcome == Outcome::failed);
    CHECK(registeredRoot(world.places) == world.root && world.intact());
    CHECK(world.remove().outcome == Outcome::ok && !fs::exists(world.root));
}

// An installation named by its 8.3 form is still recognised as its own: shortcuts hold long names.
void shortNames() {
    World world("short names");
    const auto parent = world.base / L"long folder name";
    fs::create_directories(parent);
    wchar_t text[MAX_PATH]{};
    const DWORD length = GetShortPathNameW(parent.c_str(), text, MAX_PATH);
    if (!length || length >= MAX_PATH || path(text) == parent) return; // The volume makes no 8.3 names.
    world.root = path(text) / L"Luardex";
    CHECK(world.put(L"0.1.0", {true, true, true}).outcome == Outcome::ok);
    CHECK(world.registered(L"InstallLocation") == (parent / L"Luardex").wstring());
    CHECK(world.put(L"0.1.0").outcome == Outcome::ok && fs::exists(world.startLink()) && fs::exists(world.desktopLink()));
    CHECK(world.remove().outcome == Outcome::ok);
    CHECK(!fs::exists(world.startLink()) && !fs::exists(world.desktopLink()) && world.runValue().empty());
}

void removing() {
    World world("remove");
    CHECK(world.put(L"0.1.0", {true, true, true}).outcome == Outcome::ok);
    CHECK(world.put(L"0.2.0").outcome == Outcome::ok);
    world.platform.stops = false;
    CHECK(world.remove().outcome == Outcome::running && world.intact() && fs::exists(world.startLink()));
    world.platform.stops = true;
    // What the user put next to the installation stays, and a junction is not followed.
    const auto outside = world.base / L"outside";
    write(outside / L"precious.txt", "precious");
    const auto junction = L"cmd /d /c mklink /J \"" + (Layout{world.root}.versions() / L"linked").wstring() +
        L"\" \"" + outside.wstring() + L"\" >nul";
    CHECK(_wsystem(junction.c_str()) == 0);
    write(world.root / L"note.txt", "mine");
    CHECK(world.remove().outcome == Outcome::ok);
    CHECK(read(outside / L"precious.txt") == "precious" && read(world.root / L"note.txt") == "mine");
    CHECK(!fs::exists(world.root / L"versions") && !fs::exists(world.root / L"updates") &&
        !fs::exists(world.root / L"Luardex.exe") && !fs::exists(world.root / L"install.state") &&
        !fs::exists(world.root / L"LuardexSetup.exe"));
    CHECK(!fs::exists(world.startLink()) && !fs::exists(world.desktopLink()) && world.runValue().empty());
    CHECK(world.registered(L"DisplayName").empty() && !registeredRoot(world.places));
    CHECK(world.dataKept());

    fs::remove(world.root / L"note.txt");
    CHECK(world.put(L"0.2.0").outcome == Outcome::ok);
    CHECK(world.remove(true).outcome == Outcome::ok);
    CHECK(!fs::exists(world.root) && !fs::exists(world.places.data));

    // Data that another program holds: the programs are gone, and the removal can still be found and run again.
    for (const bool again : {true, false}) {
        World held(again ? "remove-data" : "keep-data");
        CHECK(held.put(L"0.1.0", {true, true, true}).outcome == Outcome::ok);
        const auto file = held.places.data / L"plugins" / L"sample" / L"plugin.exe";
        const auto program = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(program != INVALID_HANDLE_VALUE);
        for (int run = 0; run < 2; ++run) {
            const auto report = held.remove(true);
            CHECK(report.outcome == Outcome::failed && !report.message.empty());
            CHECK(read(file) == "plugin program" && !fs::exists(Layout{held.root}.versions()));
            CHECK(registeredRoot(held.places) == held.root && !held.registered(L"UninstallString").empty());
            CHECK(fs::exists(held.root / L"LuardexSetup.exe") && fs::exists(held.root / L"setup.marker"));
        }
        CloseHandle(program);
        CHECK(held.remove(again).outcome == Outcome::ok);
        CHECK(!fs::exists(held.root) && !registeredRoot(held.places) && fs::exists(held.places.data) == !again);
        CHECK(!fs::exists(held.startLink()) && !fs::exists(held.desktopLink()) && held.runValue().empty());
    }

    // What cannot be removed at the end does not keep the installation, and is named.
    {
        World kept("leftovers");
        CHECK(kept.put(L"0.1.0", {true, true, true}).outcome == Outcome::ok);
        const auto link = CreateFileW(kept.startLink().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(link != INVALID_HANDLE_VALUE);
        CHECK(SetFileAttributesW(kept.desktopLink().c_str(), FILE_ATTRIBUTE_READONLY));
        // A key with another one below it is not deleted.
        const auto below = registry + L"\\Uninstall\\" + kept.places.product + L"\\below";
        HKEY key{};
        CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, below.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) ==
            ERROR_SUCCESS);
        RegCloseKey(key);
        auto report = kept.remove();
        CHECK(report.outcome == Outcome::ok && !fs::exists(kept.root) && kept.runValue().empty());
        CHECK(fs::exists(kept.startLink()) && !fs::exists(kept.desktopLink()) && registeredRoot(kept.places) == kept.root);
        CHECK(report.message.ends_with(L": スタートメニューのショートカット、アプリの一覧の項目"));
        CloseHandle(link);
        CHECK(RegDeleteKeyW(HKEY_CURRENT_USER, below.c_str()) == ERROR_SUCCESS);
        // The entry of an installation whose folder is gone can still be cleaned up.
        report = kept.remove();
        CHECK(report.outcome == Outcome::ok && report.message.find(L"削除できません") == std::wstring::npos);
        CHECK(!fs::exists(kept.startLink()) && !registeredRoot(kept.places));
    }

    // Removing one copy leaves what belongs to another: entries of the same name lead there now.
    World two("two");
    CHECK(two.put(L"0.1.0", {true, true, true}).outcome == Outcome::ok);
    const auto first = two.root;
    two.root = two.base / L"second";
    CHECK(two.put(L"0.1.0", {true, true, true}).outcome == Outcome::ok);
    const auto second = two.root;
    two.root = first;
    CHECK(two.remove().outcome == Outcome::ok && !fs::exists(first));
    CHECK(fs::exists(two.startLink()) && fs::exists(two.desktopLink()));
    CHECK(two.runValue() == L"\"" + (second / L"Luardex.exe").wstring() + L"\"");
    CHECK(registeredRoot(two.places) == second);
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) return 2;
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    scratch = path(argv[1]).make_preferred();
    testApp = path(argv[2]).make_preferred();
    launcher = path(argv[3]).make_preferred();
    installingAndRepairing();
    startAtSignIn();
    developmentProfile();
    updatingOver();
    pendingUpdate();
    brokenUpdate();
    offeredRepairs();
    interruptions();
    refusedDirectories();
    ownership();
    shortNames();
    removing();
    RegDeleteTreeW(HKEY_CURRENT_USER, registry.c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\LuardexSetupTest"); // Only when empty.
    std::printf("%d failure(s)\n", test::failures);
    return test::failures ? 1 : 0;
}
