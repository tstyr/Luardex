// Checking, downloading, applying, rolling back and recovering, with real files and processes in a
// scratch directory. Arguments: scratch folder, the stand-in application and the launcher.
#include "test_support.h"
#include "update/apply.h"
#include "update/files.h"
#include "update/health_deadline.h"
#include "update/process_platform.h"
#include "core/data_profile.h"
#include <winrt/base.h>
#include <fstream>
#include <map>

using namespace dx::update;
using test::fs::path;
namespace fs = std::filesystem;

namespace {
// Named after this process, and handed to the stand-in applications, which it starts: two runs at once,
// as from two worktrees, must not find and close each other's windows.
const std::wstring runId = std::to_wstring(GetCurrentProcessId());
const std::wstring windowClassName = L"Luardex.UpdateTest.Window." + runId;
const std::wstring mutexName = L"Local\\Luardex.UpdateTest.Instance." + runId;
const std::wstring releasesUrl = L"https://api.github.com/repos/tstyr/Luardex/releases?per_page=20";
const std::wstring downloads = L"https://github.com/tstyr/Luardex/releases/download/";

path testApp, launcher, scratch;

void write(const path& file, const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes;
}
std::string read(const path& file) { return readSmallFile(file, 1 << 24).value_or("<missing>"); }

struct FakeServer : Transport {
    std::map<std::wstring, std::string> bodies;
    std::wstring etag{L"\"v1\""};
    HttpFailure failure{HttpFailure::none}; // For every request.
    size_t cutAt{};                         // Ends the package early.
    int requests{};
    HttpResult get(const HttpRequest& request, const HttpSink& sink, HANDLE cancel) override {
        ++requests;
        if (failure != HttpFailure::none)
            return {failure, 0, {}, failure == HttpFailure::rateLimited ? currentHost().now + 600 : 0};
        const auto found = bodies.find(request.url);
        if (found == bodies.end()) return {HttpFailure::status, 404};
        if (!request.etag.empty() && request.etag == etag) return {HttpFailure::none, 304, etag};
        const std::string& body = found->second;
        if (body.size() > request.limit) return {HttpFailure::tooLarge, 200};
        const size_t end = cutAt && request.url.ends_with(L".zip") ? cutAt : body.size();
        for (size_t at = 0; at < end; at += 1000) {
            if (cancel && WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) return {HttpFailure::cancelled, 200};
            if (!sink(body.data() + at, std::min<size_t>(1000, end - at), body.size()))
                return {HttpFailure::sink, 200};
        }
        return {end == body.size() ? HttpFailure::none : HttpFailure::truncated, 200, etag};
    }
};

// The files of one version of the stand-in application.
std::vector<PackSource> sources(const path& folder, const std::string& mode, const std::wstring& version) {
    write(folder / L"mode.txt", mode);
    write(folder / L"about.txt", test::narrow(version));
    return {{L"Luardex.exe", testApp}, {L"mode.txt", folder / L"mode.txt"}, {L"about.txt", folder / L"about.txt"}};
}
std::vector<PackageFile> describe(const std::vector<PackSource>& parts) {
    std::vector<PackageFile> files;
    for (const auto& part : parts) files.push_back(*describeFile(part.name, part.file));
    return files;
}

struct World {
    path root, data;
    test::SigningKey key{L"current", 2};
    std::string signer{"current"}, revoked; // What the next manifest says about its keys.
    long long validFor{86400};              // And how long it counts from now.
    std::vector<PublicKey> keys{key.publicKey()};
    FakeServer server;
    std::vector<std::string> statuses;
    bool shellRestores{true};
    bool development{};

    World(const char* name) {
        const auto base = test::freshDirectory(scratch, name);
        root = base / L"install dir";
        data = base / L"data";
        fs::create_directories(data);
        write(data / L"settings.json", "{\"schemaVersion\":1,\"mark\":\"original\"}");
        write(data / L"plugin-settings" / L"sample.plugin.json", "{\"value\":1}");
        write(data / L"plugins" / L"sample" / L"plugin.exe", "plugin program");
        write(data / L"notification-history.dat", "history");
        install(L"0.1.0", "healthy");
        writeInstallation(Layout{root}, {L"0.1.0", {}});
    }
    void install(const std::wstring& version, const std::string& mode) {
        const Layout layout{root};
        const auto parts = sources(root.parent_path() / L"source" / version, mode, version);
        fs::create_directories(layout.version(version));
        for (const auto& part : parts) fs::copy_file(part.file, layout.version(version) / part.name);
        CHECK(writeFileList(layout.version(version), describe(parts)));
    }
    // Publishes one release with a signed manifest.
    void publishRelease(const std::wstring& version, const std::string& mode, unsigned long long sequence = 100) {
        const auto folder = root.parent_path() / L"release" / version;
        const auto parts = sources(folder, mode, version);
        std::wstring error;
        CHECK(writePackage(folder / L"package.zip", parts, error));
        const auto package = read(folder / L"package.zip");
        const auto tag = L"v" + version;
        const auto packageUrl = downloads + tag + L"/Luardex.zip";
        test::ManifestText text;
        text.version = "\"" + test::narrow(version) + "\"";
        text.packageUrl = "\"" + test::narrow(packageUrl) + "\"";
        text.packageSize = std::to_string(package.size());
        text.sha256 = "\"" + test::narrow(sha256Hex(package)) + "\"";
        text.sequence = std::to_string(sequence);
        text.signingKeyId = "\"" + signer + "\"";
        if (!revoked.empty()) text.extra = ",\"revokedKeyIds\":[\"" + revoked + "\"]";
        text.publishedAt = "\"" + test::narrow(formatUtcTime(currentHost().now - 60)) + "\"";
        text.expiresAt = "\"" + test::narrow(formatUtcTime(currentHost().now + validFor)) + "\"";
        std::string files = "[";
        for (const auto& file : describe(parts)) {
            if (files.size() > 1) files += ',';
            files += "{\"path\":\"" + test::narrow(file.path) + "\",\"size\":" + std::to_string(file.size) +
                ",\"sha256\":\"" + test::narrow(file.sha256) + "\"}";
        }
        text.files = files + "]";
        const auto manifest = text.json();
        const auto asset = [&](const wchar_t* name) {
            return "{\"name\":\"" + test::narrow(name) + "\",\"browser_download_url\":\"" +
                test::narrow(downloads + tag + L"/" + name) + "\"}";
        };
        server.bodies[releasesUrl] = "[{\"tag_name\":\"" + test::narrow(tag) + "\",\"draft\":false,\"prerelease\":false,"
            "\"body\":\"notes\",\"html_url\":\"https://github.com/tstyr/Luardex/releases/tag/" + test::narrow(tag) +
            "\",\"assets\":[" + asset(L"luardex-update-win-x64.json") + "," +
            asset(L"luardex-update-win-x64.json.sig") + "]}]";
        server.bodies[downloads + tag + L"/luardex-update-win-x64.json"] = manifest;
        server.bodies[downloads + tag + L"/luardex-update-win-x64.json.sig"] = test::signatureFile(manifest, {&key});
        server.bodies[packageUrl] = package;
        server.etag = L"\"" + version + L"\"";
    }
    Environment environment(Fault fault = {}) {
        Environment result;
        result.layout.root = root;
        result.data = data;
        result.development = development;
        const auto installation = readInstallation(result.layout);
        result.installed = *parseVersion(installation ? installation->current : L"0.1.0");
        result.keys = keys;
        result.transport = &server;
        // A supported Windows 11 whatever the tests run on: the CI runner is older than the releases require.
        result.host = currentHost();
        result.host.windows = {10, 0, 26100};
        result.fault = std::move(fault);
        result.report = [this](const Status& status) { statuses.push_back(stateName(status.state)); };
        return result;
    }
    PlatformOptions options() {
        PlatformOptions options;
        options.layout.root = root;
        options.windowClass = windowClassName;
        options.mutex = mutexName;
        options.healthTimeout = 4000;
        options.exitTimeout = 5000;
        options.restoreShell = [this] { return shellRestores; };
        return options;
    }
    Status check(Fault fault = {}) { auto e = environment(std::move(fault)); return checkForUpdate(e); }
    Status download(Fault fault = {}) { auto e = environment(std::move(fault)); return downloadUpdate(e); }
    Status apply(Fault fault = {}) {
        auto e = environment(std::move(fault));
        ProcessPlatform platform(options());
        return applyUpdate(e, platform);
    }
    Status rollback(Fault fault = {}) {
        auto e = environment(std::move(fault));
        ProcessPlatform platform(options());
        return rollbackUpdate(e, platform);
    }
    Status recover() {
        auto e = environment();
        ProcessPlatform platform(options());
        return recoverUpdate(e, platform, false);
    }
    std::wstring current() { return readInstallation(Layout{root})->current; }
    std::wstring previous() { return readInstallation(Layout{root})->previous; }
    std::string settings() { return read(data / L"settings.json"); }
    // The data an update must never touch.
    bool userDataKept() {
        return read(data / L"plugins" / L"sample" / L"plugin.exe") == "plugin program" &&
            read(data / L"plugin-settings" / L"sample.plugin.json") == "{\"value\":1}" &&
            read(data / L"notification-history.dat") == "history";
    }
    ~World() {
        std::wstring error;
        ProcessPlatform platform(options());
        shellRestores = true;
        CHECK(platform.stop(error));
    }
};
// Which version the running stand-in was started from; empty when none runs.
std::wstring runningVersion() {
    // A moment for a just launched copy to make its window.
    for (int i = 0; i < 100; ++i) {
        if (const HWND window = FindWindowW(windowClassName.c_str(), nullptr)) {
            DWORD id{};
            GetWindowThreadProcessId(window, &id);
            const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
            wchar_t name[1024]{};
            DWORD size = 1024;
            const bool ok = process && QueryFullProcessImageNameW(process, 0, name, &size);
            if (process) CloseHandle(process);
            if (ok) return path(name).parent_path().filename().wstring();
        }
        Sleep(50);
    }
    return {};
}

void checking() {
    World world("check");
    world.publishRelease(L"0.2.0", "healthy");
    auto status = world.check();
    CHECK(status.state == State::available && status.installable && status.latest == L"0.2.0");
    CHECK(status.notes == L"notes" && status.checkedAt > 0 && status.current == L"0.1.0");
    CHECK(loadStatus(world.data).latest == L"0.2.0");
    // The same list again costs one conditional request.
    const int before = world.server.requests;
    status = world.check();
    CHECK(status.state == State::available && status.installable && world.server.requests == before + 3);

    // Notes that are cut inside a character which takes two units: the character goes, what is known stays.
    auto& releases = world.server.bodies[releasesUrl];
    const std::string shortNotes = "\"body\":\"notes\"";
    const auto notes = releases.find(shortNotes);
    CHECK(notes != std::string::npos);
    releases.replace(notes, shortNotes.size(), "\"body\":\"" + std::string(3999, 'a') + "\xF0\x9F\x8E\x89 more\"");
    world.server.etag = L"\"long-notes\"";
    CHECK(world.check().state == State::available);
    CHECK(loadStatus(world.data).state == State::available && loadStatus(world.data).latest == L"0.2.0");
    CHECK(loadStatus(world.data).notes == std::wstring(3999, L'a'));
    // A status that cannot be written as UTF-8 is a failure, and does not replace the one before it.
    auto broken = loadStatus(world.data);
    broken.message = L"\xD83C";
    CHECK(!saveStatus(world.data, broken));
    CHECK(loadStatus(world.data).latest == L"0.2.0");

    // Offline: a failure, and what was known stays.
    world.server.failure = HttpFailure::offline;
    status = world.check();
    CHECK(status.state == State::failed && status.latest == L"0.2.0" && !status.message.empty());
    world.server.failure = HttpFailure::rateLimited;
    CHECK(world.check().state == State::failed);
    const int limited = world.server.requests;
    world.server.failure = HttpFailure::none;
    CHECK(world.check().state == State::failed && world.server.requests == limited); // Waits it out.
    fs::remove(world.data / L"update-releases.state");

    // Without a trusted key, or as a portable copy, a new version is reported and not installable.
    world.keys.clear();
    status = world.check();
    CHECK(status.state == State::available && !status.installable && !status.message.empty());
    CHECK(world.download().state == State::failed);
    world.keys = {world.key.publicKey()};
    auto portable = world.environment();
    portable.layout.root.clear();
    status = checkForUpdate(portable);
    CHECK(status.state == State::available && !status.installable);

    // A release whose manifest names another version, and one signed by a stranger.
    const auto signature = downloads + L"v0.2.0/luardex-update-win-x64.json.sig";
    const auto manifest = downloads + L"v0.2.0/luardex-update-win-x64.json";
    const test::SigningKey stranger{L"current", 2};
    const auto good = world.server.bodies[signature];
    world.server.bodies[signature] = test::signatureFile(world.server.bodies[manifest], {&stranger});
    status = world.check();
    CHECK(status.state == State::available && !status.installable);
    world.server.bodies[signature] = good;

    // Never older than what is installed.
    auto newer = world.environment();
    newer.installed = *parseVersion(L"0.3.0");
    status = checkForUpdate(newer);
    CHECK(status.state == State::idle && !status.installable);
    CHECK(storedOffer(newer).refusal == Refusal::notNewer);

    // A damaged record of what was seen stops installing.
    write(world.data / L"update-trust.state", "junk");
    status = world.check();
    CHECK(status.state == State::available && !status.installable);

    CHECK(savePreferences(world.data, {Channel::nightly, false, true, false}));
    const auto preferences = loadPreferences(world.data);
    CHECK(preferences.channel == Channel::nightly && !preferences.checkAtStartup && preferences.autoDownload &&
        !preferences.notify);
    write(world.data / L"update-settings.json", "junk");
    CHECK(loadPreferences(world.data).channel == Channel::preview && !loadPreferences(world.data).autoDownload);
}

// The record of a leaked key does not keep its own revocation out.
void revokedAfterLeak() {
    World world("revoke");
    const test::SigningKey previous{L"previous", 1};
    world.keys = {previous.publicKey(), world.key.publicKey()};
    const auto signature = downloads + L"v0.2.0/luardex-update-win-x64.json.sig";
    const auto manifest = downloads + L"v0.2.0/luardex-update-win-x64.json";
    world.signer = "previous";
    world.publishRelease(L"0.2.0", "healthy", 9007199254740991);
    const auto leakedManifest = world.server.bodies[manifest];
    const auto leakedSignature = test::signatureFile(leakedManifest, {&previous});
    world.server.bodies[signature] = leakedSignature;
    CHECK(world.check().installable);

    world.signer = "current";
    world.publishRelease(L"0.2.0", "healthy", 200);
    world.server.etag = L"\"plain\"";
    CHECK(!world.check().installable); // No revocation: the higher number stands.
    world.revoked = "previous";
    world.publishRelease(L"0.2.0", "healthy", 200);
    world.server.etag = L"\"revoking\"";
    CHECK(world.check().installable);
    const auto trust = loadTrustState(world.data / L"update-trust.state");
    CHECK(trust && trust->revokedKeys == std::vector<std::wstring>{L"previous"} &&
        trust->highest[static_cast<size_t>(Channel::preview)].sequence == 200);

    world.server.bodies[manifest] = leakedManifest;
    world.server.bodies[signature] = leakedSignature;
    world.server.etag = L"\"leaked again\"";
    CHECK(!world.check().installable);
}

// An offer that is refused leaves its revocation behind, and does not make room for a genuine older one.
void revokedByRefusedOffer() {
    World world("revoke refused");
    const test::SigningKey previous{L"previous", 1};
    world.keys = {previous.publicKey(), world.key.publicKey()};
    world.publishRelease(L"0.2.0", "healthy", 3000);
    CHECK(world.check().installable);
    const auto trust = [&] { return loadTrustState(world.data / L"update-trust.state"); };
    const auto preview = static_cast<size_t>(Channel::preview);
    CHECK(trust() && trust()->revokedKeys.empty() && trust()->highest[preview].sequence == 3000);

    world.revoked = "previous";
    world.validFor = -30;
    world.publishRelease(L"0.2.0", "healthy", 2000);
    world.server.etag = L"\"expired\"";
    CHECK(!world.check().installable);
    CHECK(trust() && trust()->revokedKeys == std::vector<std::wstring>{L"previous"} &&
        trust()->highest[preview].sequence == 2000);

    world.revoked.clear();
    world.validFor = 86400;
    world.publishRelease(L"0.2.0", "healthy", 1000);
    world.server.etag = L"\"older\"";
    CHECK(!world.check().installable);
    CHECK(trust() && trust()->highest[preview].sequence == 2000);
}

void updatingAndBack() {
    World world("apply");
    world.publishRelease(L"0.2.0", "healthy");
    CHECK(settledVersion(Layout{world.root}) == L"0.1.0"); // Never updated.
    CHECK(world.check().installable);
    auto status = world.download();
    CHECK(status.state == State::ready);
    CHECK(fs::exists(Layout{world.root}.staging() / L"0.2.0" / L"Luardex.exe"));
    status = world.apply();
    CHECK(status.state == State::completed && status.current == L"0.2.0" && status.previous == L"0.1.0");
    CHECK(world.current() == L"0.2.0" && world.previous() == L"0.1.0");
    CHECK(settledVersion(Layout{world.root}) == L"0.2.0");
    CHECK(runningVersion() == L"0.2.0");
    // Not in the version's folder: every program opened from there would keep it from being removed.
    const auto startedIn = world.root.parent_path() / L"started-in.txt";
    const auto outside = [&] {
        const auto folder = read(startedIn);
        return folder.find("install dir") == std::string::npos && fs::is_directory(wide(folder));
    };
    CHECK(outside());
    fs::remove(startedIn);
    CHECK(world.userDataKept());
    CHECK(!interrupted(Layout{world.root}));
    const std::vector<std::string> expected{"applying", "health-checking", "completed"};
    CHECK(world.statuses.size() >= 3 && std::equal(expected.rbegin(), expected.rend(), world.statuses.rbegin()));
    CHECK(world.apply().state == State::failed); // Nothing is staged any more.

    // Settings the user changed since stay through a rollback.
    write(world.data / L"settings.json", "{\"schemaVersion\":1,\"mark\":\"later\"}");
    status = world.rollback();
    CHECK(status.state == State::completed && world.current() == L"0.1.0" && world.previous() == L"0.2.0");
    CHECK(settledVersion(Layout{world.root}) == L"0.1.0");
    CHECK(runningVersion() == L"0.1.0");
    CHECK(outside());
    CHECK(world.settings().find("later") != std::string::npos);

    // Updating again, with a version that rewrote the settings in a form the old one cannot read.
    CHECK(world.check().installable);
    CHECK(world.download().state == State::ready);
    CHECK(world.apply().state == State::completed);
    write(world.data / L"settings.json", "{\"schemaVersion\":2,\"mark\":\"migrated\"}");
    CHECK(world.rollback().state == State::completed);
    CHECK(world.settings().find("later") != std::string::npos);
    // The newer ones are kept aside.
    CHECK(read(Layout{world.root}.snapshots() / L"before-rollback" / L"settings.json").find("migrated") !=
        std::string::npos);

    // A previous version that was changed on disk is not returned to.
    write(Layout{world.root}.version(L"0.2.0") / L"about.txt", "altered");
    CHECK(world.rollback().state == State::failed && world.current() == L"0.1.0");
}

void healthDeadline() {
    constexpr auto start = 12345678900ull;
    constexpr HealthDeadline deadline{start + 30000};
    CHECK(deadline.replyTimeout(start) == 5000);
    const auto signal = start + 29000;
    CHECK(deadline.replyTimeout(signal) == 1000);
    CHECK(deadline.onTime(signal + 999));
    CHECK(deadline.onTime(signal + 1000));
    CHECK(!deadline.onTime(signal + 2000));
    CHECK(deadline.replyTimeout(start + 30000) == 0);
    CHECK(deadline.replyTimeout(start + 30001) == 0);
}

void unhealthyVersions() {
    for (const char* mode : {"crash", "hang", "deaf", "late"}) {
        World world(("bad-" + std::string(mode)).c_str());
        world.publishRelease(L"0.2.0", mode);
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        // The new version migrates the settings as it starts.
        const auto status = world.apply([&](const char* point) {
            if (std::string_view(point) == "switched")
                write(world.data / L"settings.json", "{\"schemaVersion\":2,\"mark\":\"migrated\"}");
        });
        CHECK(status.state == State::failed && !status.message.empty());
        CHECK(world.current() == L"0.1.0" && world.previous().empty());
        CHECK(!fs::exists(Layout{world.root}.version(L"0.2.0")));
        CHECK(runningVersion() == L"0.1.0");
        CHECK(world.settings().find("original") != std::string::npos);
        CHECK(world.userDataKept() && !interrupted(Layout{world.root}));
    }
}

// A file that another program holds, so that it can neither be read nor replaced.
struct Held {
    HANDLE file{INVALID_HANDLE_VALUE};
    void take(const path& target) {
        file = CreateFileW(target.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        CHECK(file != INVALID_HANDLE_VALUE);
    }
    void release() {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }
    ~Held() { release(); }
};
struct Crash {};
// As if the process were killed at a point: nothing after it runs.
Fault crashAt(const char* where) {
    return [where](const char* point) { if (std::string_view(point) == where) throw Crash{}; };
}
// The application must not be relaunched while another recovery could overwrite a new edit.
void blockedRollbackRecord() {
    for (const bool lastOnly : {false, true}) {
        World world(lastOnly ? "rollback-final" : "rollback-ran");
        world.install(L"0.2.0", "healthy");
        const Layout layout{world.root};
        CHECK(writeInstallation(layout, {L"0.2.0", L"0.1.0"}));
        struct Refused : Platform {
            World& world;
            int launches{};
            explicit Refused(World& w) : world(w) {}
            bool stop(std::wstring&) override { return true; }
            bool probe(const path&, std::wstring&) override {
                write(world.data / L"settings.json", R"({"schemaVersion":1,"mark":"probe"})");
                return false;
            }
            bool launch(const path&) override { ++launches; return true; }
        } platform(world);
        Held held;
        auto environment = world.environment([&](const char* point) {
            if (std::string_view(point) == (lastOnly ? "rollback-final" : "rollback"))
                held.take(layout.transactionState());
        });
        CHECK(rollbackUpdate(environment, platform).state == State::failed);
        held.release();
        CHECK(platform.launches == 0);
        CHECK(settingsRestorePending(layout) == !lastOnly);
        CHECK(settingsRestorePending(layout, true) == !lastOnly);
        CHECK(interrupted(layout));
        CHECK(world.settings().find("original") != std::string::npos);
        if (lastOnly) write(world.data / L"settings.json", R"({"mark":"later-edit"})");
        world.recover();
        CHECK(!interrupted(layout) && world.current() == L"0.2.0");
        CHECK(world.settings().find(lastOnly ? "later-edit" : "original") != std::string::npos);
        write(world.data / L"settings.json", R"({"mark":"later-edit"})");
        world.recover();
        CHECK(world.settings().find("later-edit") != std::string::npos);
    }
}
// A record that is held or damaged may be that of an update which was cut off. It is neither taken for none nor
// written over: what an update has to put back is only told there.
void unreadableRecord() {
    for (const std::string damage : {"held", "cut", "nofrom"}) {
        World world(("record-" + damage).c_str());
        world.publishRelease(L"0.2.0", "healthy");
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        CHECK(world.apply().state == State::completed);
        world.publishRelease(L"0.3.0", "healthy", 200);
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        const Layout layout{world.root};
        if (damage == "nofrom") CHECK(writeRecord(layout.transactionState(), {{"to", L"0.2.0"}, {"step", L"health-checking"}}));
        else if (damage == "cut") write(layout.transactionState(), "luardex-record 1\nfrom 0.1.0\nto 0.");
        const auto before = read(layout.transactionState());
        Held held;
        if (damage == "held") held.take(layout.transactionState());
        for (const bool back : {false, true}) {
            const auto status = back ? world.rollback() : world.apply();
            CHECK(status.state == State::failed && status.message.find(L"更新の記録") != std::wstring::npos);
        }
        CHECK(!settledVersion(layout));
        held.release();
        CHECK(read(layout.transactionState()) == before);
        CHECK(world.current() == L"0.2.0" && world.previous() == L"0.1.0");
        CHECK(!fs::exists(layout.version(L"0.3.0")));
        if (damage == "held") CHECK(world.apply().state == State::completed && world.current() == L"0.3.0");
    }
}
void interruptions() {
    for (const char* point : {"applying", "snapshot", "placed", "switched", "healthy", "rollback"}) {
        World world(("cut-" + std::string(point)).c_str());
        world.publishRelease(L"0.2.0", std::string_view(point) == "rollback" ? "crash" : "healthy");
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        bool crashed = false;
        try { world.apply(crashAt(point)); } catch (const Crash&) { crashed = true; }
        CHECK(crashed && interrupted(Layout{world.root}));
        CHECK(!settledVersion(Layout{world.root})); // Not known yet which version stays.
        // From the switch on, the new version may have been started and may have rewritten the settings.
        const std::string_view at = point;
        if (at == "switched" || at == "healthy" || at == "rollback")
            write(world.data / L"settings.json", "{\"schemaVersion\":2,\"mark\":\"migrated\"}");
        if (std::string_view(point) != "healthy") CHECK(world.apply().state == State::failed); // Recovery first.
        world.recover();
        CHECK(world.current() == L"0.1.0" && !interrupted(Layout{world.root}));
        CHECK(settledVersion(Layout{world.root}) == L"0.1.0");
        CHECK(!fs::exists(Layout{world.root}.version(L"0.2.0")));
        CHECK(world.settings().find("original") != std::string::npos && world.userDataKept());
        std::wstring error;
        CHECK(verifyFiles(Layout{world.root}.version(L"0.1.0"), *readFileList(Layout{world.root}.version(L"0.1.0")),
            error));
        // And the next attempt goes through.
        world.publishRelease(L"0.2.1", "healthy", 101);
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        CHECK(world.apply().state == State::completed && world.current() == L"0.2.1");
    }
    // A rollback cut short after it put the older settings back: the newer ones return.
    {
        World world("cut-restore");
        world.publishRelease(L"0.2.0", "healthy");
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        CHECK(world.apply().state == State::completed);
        write(world.data / L"settings.json", "{\"schemaVersion\":2,\"mark\":\"migrated\"}");
        bool crashed = false;
        try { world.rollback(crashAt("restored")); } catch (const Crash&) { crashed = true; }
        CHECK(crashed && world.settings().find("original") != std::string::npos);
        world.recover();
        CHECK(world.current() == L"0.2.0" && world.previous() == L"0.1.0" && !interrupted(Layout{world.root}));
        CHECK(world.settings().find("migrated") != std::string::npos);
    }
    // The record of success cannot be written: the update is undone at once, not at some later start.
    {
        World world("unrecorded");
        world.publishRelease(L"0.2.0", "healthy");
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        Held held;
        const auto status = world.apply([&](const char* point) {
            if (std::string_view(point) == "healthy") held.take(Layout{world.root}.transactionState());
            if (std::string_view(point) == "unrecorded") held.release();
        });
        CHECK(status.state == State::failed && world.current() == L"0.1.0" && !interrupted(Layout{world.root}));
        CHECK(world.settings().find("original") != std::string::npos && runningVersion() == L"0.1.0");
    }
    // Settings that cannot be put back keep the transaction open until they can.
    {
        World world("unrestored");
        world.publishRelease(L"0.2.0", "crash");
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        Held held;
        const auto status = world.apply([&](const char* point) {
            if (std::string_view(point) == "switched")
                write(world.data / L"settings.json", "{\"schemaVersion\":2,\"mark\":\"migrated\"}");
            if (std::string_view(point) == "rollback") held.take(world.data / L"settings.json");
        });
        CHECK(status.state == State::failed && interrupted(Layout{world.root}));
        held.release();
        world.recover();
        CHECK(world.current() == L"0.1.0" && !interrupted(Layout{world.root}));
        CHECK(world.settings().find("original") != std::string::npos);
    }
    // The settings copies of one profile are never put over the other's.
    {
        World world("profile");
        world.publishRelease(L"0.2.0", "healthy");
        CHECK(world.check().installable);
        CHECK(world.download().state == State::ready);
        bool crashed = false;
        try { world.apply(crashAt("switched")); } catch (const Crash&) { crashed = true; }
        CHECK(crashed && !readTransaction(Layout{world.root})->development);
        write(world.data / L"settings.json", "{\"schemaVersion\":1,\"mark\":\"other\"}");
        world.development = true;
        CHECK(world.recover().state == State::failed && interrupted(Layout{world.root}));
        CHECK(world.settings().find("other") != std::string::npos);
        world.development = false;
        world.recover();
        CHECK(world.current() == L"0.1.0" && world.settings().find("original") != std::string::npos);
    }
    // Recovering twice, or with nothing to recover, changes nothing.
    World world("cut-nothing");
    CHECK(world.recover().state == State::idle && world.current() == L"0.1.0");
}

void incompleteSnapshots() {
    const path plugin = path(L"plugin-settings") / L"sample.plugin.json";
    for (const std::string kind : {"folder", "settings", "plugin", "held", "index", "changed", "empty", "legacy"}) {
        World world(("snapshot-" + kind).c_str());
        const Layout layout{world.root};
        world.install(L"0.2.0", "healthy");
        CHECK(writeInstallation(layout, {L"0.2.0", L"0.1.0"}));
        if (kind == "empty") {
            fs::remove(world.data / L"settings.json");
            fs::remove(world.data / plugin);
        }
        try { world.rollback(crashAt("switched")); CHECK(false); } catch (const Crash&) {}
        const auto folder = layout.snapshots() / L"before-rollback";
        CHECK(fs::exists(folder / L"snapshot.index"));
        write(world.data / L"settings.json", "live");
        write(world.data / plugin, "live-plugin");
        if (kind == "legacy") {
            auto record = readRecord(layout.transactionState());
            record.values.erase("indexed");
            CHECK(writeRecord(layout.transactionState(), record.values));
            fs::remove(folder / L"snapshot.index");
        } else if (kind != "empty") {
            const auto missing = kind == "folder" ? folder : kind == "index" ? folder / L"snapshot.index" :
                kind == "settings" ? folder / L"settings.json" : folder / plugin;
            const auto saved = world.root / L"saved";
            Held held;
            if (kind == "held") held.take(missing);
            else fs::rename(missing, saved);
            if (kind == "changed") write(missing, "different");
            CHECK(world.recover().state == State::failed && interrupted(layout));
            CHECK(world.settings() == "live" && read(world.data / plugin) == "live-plugin");
            if (kind == "changed") fs::remove(missing);
            if (kind == "held") held.release();
            else fs::rename(saved, missing);
        }
        world.recover();
        CHECK(!interrupted(layout) && world.current() == L"0.2.0");
        if (kind == "empty") {
            // There were none before the rollback, so those of the version that is undone are set aside.
            CHECK(!fs::exists(world.data / L"settings.json") && !fs::exists(world.data / plugin));
            CHECK(read(world.data / L"settings.json.undone-0.1.0") == "live");
            CHECK(read(world.data / L"plugin-settings" / L"sample.plugin.json.undone-0.1.0") == "live-plugin");
        } else CHECK(world.settings().find("original") != std::string::npos && read(world.data / plugin) == "{\"value\":1}");
    }
}

// Settings that only the version being undone has written must not be read by the one that returns.
void settingsAddedByTrial() {
    World world("trial-settings");
    const auto plugins = world.data / L"plugin-settings", approvals = world.data / L"plugin-approvals";
    write(plugins / L"notes.txt", "mine");
    write(plugins / L"sample.plugin.json.bak", "older");
    const auto trial = [&] {
        write(world.data / L"settings.json", "{\"schemaVersion\":2,\"mark\":\"migrated\"}");
        write(world.data / L"settings.json.bak", "trial spare");
        write(plugins / L"new.plugin.json", "trial plugin");
        write(plugins / L"new.plugin.json.bak", "trial plugin spare");
        write(approvals / L"new.plugin.json", "trial approval");
    };
    const auto undone = [&](const wchar_t* suffix) {
        const auto aside = [&](const path& file) { return read(path(file.wstring() + L".undone-" + suffix)); };
        CHECK(world.settings().find("original") != std::string::npos && world.userDataKept());
        CHECK(!fs::exists(world.data / L"settings.json.bak") && !fs::exists(plugins / L"new.plugin.json") &&
            !fs::exists(plugins / L"new.plugin.json.bak") && !fs::exists(approvals / L"new.plugin.json"));
        CHECK(aside(world.data / L"settings.json.bak") == "trial spare" &&
            aside(plugins / L"new.plugin.json") == "trial plugin" &&
            aside(plugins / L"new.plugin.json.bak") == "trial plugin spare" &&
            aside(approvals / L"new.plugin.json") == "trial approval");
        CHECK(read(plugins / L"notes.txt") == "mine" && read(plugins / L"sample.plugin.json.bak") == "older");
    };
    world.publishRelease(L"0.2.0", "crash");
    CHECK(world.check().installable);
    CHECK(world.download().state == State::ready);
    CHECK(world.apply([&](const char* point) { if (std::string_view(point) == "switched") trial(); }).state == State::failed);
    CHECK(!interrupted(Layout{world.root}) && world.current() == L"0.1.0");
    undone(L"0.2.0");

    // The same version again, and one of its files is held: the update stays open until it can be set aside.
    CHECK(world.check().installable);
    CHECK(world.download().state == State::ready);
    Held held;
    CHECK(world.apply([&](const char* point) {
        if (std::string_view(point) == "switched") trial();
        if (std::string_view(point) == "rollback") held.take(plugins / L"new.plugin.json");
    }).state == State::failed);
    CHECK(interrupted(Layout{world.root}) && settingsRestorePending(Layout{world.root}));
    held.release();
    world.recover();
    CHECK(!interrupted(Layout{world.root}) && world.current() == L"0.1.0");
    undone(L"0.2.0-2");
    undone(L"0.2.0"); // Those of the first attempt are still there.
}

// The application checks at every start, also when an update is waiting to be applied.
void checkingAgainWhenReady() {
    World world("ready-again");
    world.publishRelease(L"0.2.0", "healthy");
    CHECK(world.check().installable);
    CHECK(world.download().state == State::ready);
    CHECK(world.check().state == State::available);
    world.server.requests = 0;
    world.server.failure = HttpFailure::offline;
    CHECK(world.download().state == State::ready && world.server.requests == 0);
    // Staged files that changed, or whose list is not there, are fetched again.
    const auto staged = Layout{world.root}.staging() / L"0.2.0";
    write(staged / L"about.txt", "altered");
    world.server.failure = HttpFailure::none;
    CHECK(world.download().state == State::ready && world.server.requests == 1);
    CHECK(read(staged / L"about.txt") == "0.2.0");
    fs::remove(staged / L"files.list");
    CHECK(world.download().state == State::ready && world.server.requests == 2);
    // A newer release replaces what was staged.
    world.publishRelease(L"0.3.0", "healthy", 101);
    CHECK(world.check().installable);
    CHECK(world.download().state == State::ready && !fs::exists(staged));
    CHECK(world.apply().state == State::completed && world.current() == L"0.3.0");
}

void failedDownloads() {
    World world("download");
    world.publishRelease(L"0.2.0", "healthy");
    CHECK(world.check().installable);
    const auto packageUrl = downloads + L"v0.2.0/Luardex.zip";
    const auto package = world.server.bodies[packageUrl];
    const auto staged = Layout{world.root}.staging() / L"0.2.0";
    const auto partial = Layout{world.root}.download() / L"package.partial";
    const auto clean = [&] { return !fs::exists(staged) && !fs::exists(partial); };

    world.server.cutAt = package.size() / 2;
    CHECK(world.download().state == State::failed && clean());
    world.server.cutAt = 0;
    world.server.bodies[packageUrl] = package.substr(0, package.size() - 1) + 'x';
    CHECK(world.download().state == State::failed && clean());
    world.server.bodies[packageUrl] = package + "more";
    CHECK(world.download().state == State::failed && clean());
    world.server.bodies[packageUrl] = package;

    const HANDLE cancel = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    auto environment = world.environment();
    environment.cancel = cancel;
    CHECK(downloadUpdate(environment).state == State::available && clean());
    CloseHandle(cancel);

    // Killed during the download or the unpacking: the next run starts over.
    for (const char* point : {"download", "extract", "verify"}) {
        bool crashed = false;
        fs::remove_all(staged); // What an earlier download left would be used as it is.
        try { world.download(crashAt(point)); } catch (const Crash&) { crashed = true; }
        CHECK(crashed);
        CHECK(world.apply().state == State::failed && world.current() == L"0.1.0");
        CHECK(world.download().state == State::ready);
    }
    // A write that fails while unpacking.
    fs::remove_all(staged);
    CHECK(world.download([&](const char* point) {
        if (std::string_view(point) == "extract") write(staged / L"Luardex.exe", "in the way");
    }).state == State::failed && clean());

    // A staged file altered before it is applied.
    CHECK(world.download().state == State::ready);
    write(staged / L"about.txt", "altered");
    CHECK(world.apply().state == State::failed && world.current() == L"0.1.0");
}

void refusedApplies() {
    World world("refused");
    world.publishRelease(L"0.2.0", "healthy");
    CHECK(world.check().installable);
    CHECK(world.download().state == State::ready);

    world.shellRestores = false; // The taskbar cannot be confirmed.
    CHECK(world.apply().state == State::failed && world.current() == L"0.1.0" && !interrupted(Layout{world.root}));
    CHECK(runningVersion() == L"0.1.0"); // Not left without the application.
    world.shellRestores = true;

    // A file held by another program.
    const HANDLE held = CreateFileW((world.data / L"settings.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    CHECK(world.apply().state == State::failed && world.current() == L"0.1.0" && !interrupted(Layout{world.root}));
    CHECK(runningVersion() == L"0.1.0"); // Started again.
    CloseHandle(held);

    // A copy running from somewhere else is left alone.
    std::wstring error;
    ProcessPlatform platform(world.options());
    CHECK(platform.stop(error));
    const auto elsewhere = world.root.parent_path() / L"portable";
    fs::create_directories(elsewhere);
    fs::copy_file(testApp, elsewhere / L"Luardex.exe");
    CHECK(platform.launch(elsewhere / L"Luardex.exe"));
    CHECK(runningVersion() == L"portable");
    CHECK(world.apply().state == State::failed && runningVersion() == L"portable");
    const HWND window = FindWindowW(windowClassName.c_str(), nullptr);
    DWORD id{};
    GetWindowThreadProcessId(window, &id);
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, id);
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(process && WaitForSingleObject(process, 5000) == WAIT_OBJECT_0);
    if (process) CloseHandle(process);
    CHECK(world.apply().state == State::completed);
}

void hostileFiles() {
    World world("hostile");
    const auto base = world.root.parent_path();
    const auto parts = sources(base / L"pack", "healthy", L"0.2.0");
    auto files = describe(parts);
    std::wstring error;
    CHECK(writePackage(base / L"good.zip", parts, error));
    const auto good = read(base / L"good.zip");
    int attempt = 0;
    const auto extracts = [&](const std::string& bytes, const std::vector<PackageFile>& expected) {
        const auto archive = base / L"bad.zip";
        write(archive, bytes);
        std::wstring why;
        const auto target = base / (L"out" + std::to_wstring(attempt++));
        const bool ok = extractPackage(archive, expected, target, why);
        CHECK(ok || !why.empty());
        return ok;
    };
    CHECK(extracts(good, files));
    const auto central = good.find("PK\x01\x02");
    const auto patched = [&](size_t at, char value) { auto copy = good; copy[at] = value; return copy; };
    CHECK(!extracts(patched(central + 10, 8), files));      // Compressed: how a bomb would be made.
    CHECK(!extracts(patched(central + 8, 1), files));       // Encrypted.
    CHECK(!extracts(patched(central + 27, 0x7f), files));   // A size far beyond the listed one.
    CHECK(!extracts(patched(central + 46, 'l'), files));    // A name the manifest does not list.
    CHECK(!extracts(good.substr(0, good.size() - 1), files));
    CHECK(!extracts(good + "x", files));
    CHECK(!extracts("", files));
    auto fewer = files;
    fewer.pop_back();
    CHECK(!extracts(good, fewer));
    // A traversal name of the same length, in the archive and in the list.
    auto traversal = good;
    for (size_t at = 0; (at = traversal.find("about.txt", at)) != std::string::npos; ++at)
        traversal.replace(at, 9, "../up.txt");
    CHECK(!extracts(traversal, files));
    auto listed = files;
    listed.back().path = L"../up.txt";
    CHECK(!extracts(traversal, listed) && !fs::exists(base / L"up.txt"));
    CHECK(!writePackage(base / L"x.zip", {{L"../up.txt", testApp}}, error));
    // An existing directory is not written into.
    write(base / L"there" / L"keep.txt", "keep");
    std::wstring why;
    CHECK(!extractPackage(base / L"good.zip", files, base / L"there", why));

    // Junctions are neither written through nor followed when removing.
    const auto outside = base / L"outside";
    write(outside / L"precious.txt", "precious");
    world.publishRelease(L"0.2.0", "healthy");
    CHECK(world.check().installable);
    const Layout layout{world.root};
    fs::create_directories(layout.updates());
    const auto junction = L"cmd /d /c mklink /J \"" + layout.staging().wstring() + L"\" \"" + outside.wstring() + L"\" >nul";
    CHECK(_wsystem(junction.c_str()) == 0 && isReparsePoint(layout.staging()));
    CHECK(world.download().state == State::failed);
    CHECK(read(outside / L"precious.txt") == "precious" && !fs::exists(outside / L"0.2.0"));
    CHECK(removeTree(layout.staging()) && read(outside / L"precious.txt") == "precious");
}

void startingFromTheRoot() {
    World world("launcher");
    const auto program = world.root / L"Luardex.exe";
    fs::copy_file(launcher, program);
    const auto run = [&](const std::wstring& arguments) -> DWORD {
        std::wstring command = L"\"" + program.wstring() + L"\" " + arguments;
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION child{};
        if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                &child)) return 100;
        DWORD code = 100;
        if (WaitForSingleObject(child.hProcess, 15000) == WAIT_OBJECT_0) GetExitCodeProcess(child.hProcess, &code);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        return code;
    };
    const Layout layout{world.root};
    const auto arguments = layout.version(L"0.1.0") / L"arguments.txt";
    // The exit code of the started version comes back, and the arguments arrive as typed.
    CHECK(run(L"--dev-profile --exit \"two words\"") == 7);
    CHECK(read(arguments) == "--dev-profile\n--exit\ntwo words\n");
    CHECK(run(L"") == 0);
    CHECK(runningVersion() == L"0.1.0");
    // The previous version stands in for a current one that is gone.
    CHECK(writeInstallation(layout, {L"0.2.0", L"0.1.0"}));
    fs::remove(arguments);
    CHECK(run(L"--exit") == 7 && fs::exists(arguments));
    std::wstring error;
    ProcessPlatform platform(world.options());
    CHECK(platform.stop(error));
    // A cut-off update is recovered by the old version's updater before a start, not before a command.
    CHECK(writeInstallation(layout, {L"0.1.0", {}}));
    const auto recovered = layout.version(L"0.1.0") / L"recover.txt";
    fs::copy_file(testApp, layout.version(L"0.1.0") / L"LuardexUpdater.exe");
    fs::create_directories(layout.updates());
    const auto transaction = [&](const wchar_t* step) {
        return writeRecord(layout.transactionState(), {{"from", L"0.1.0"}, {"to", L"0.2.0"}, {"step", step}});
    };
    CHECK(transaction(L"applying"));
    CHECK(run(L"--exit") == 7 && !fs::exists(recovered));
    CHECK(run(L"") == 0 && fs::exists(recovered));
    CHECK(runningVersion() == L"0.1.0");
    CHECK(platform.stop(error));
    // While an updater is at work, a start waits for it instead of starting a version in the middle.
    fs::remove(recovered);
    const HANDLE busy = CreateMutexW(nullptr, TRUE, L"Local\\Luardex.Updater");
    CHECK(busy && GetLastError() != ERROR_ALREADY_EXISTS);
    CHECK(platform.launch(program));
    Sleep(1500);
    CHECK(!FindWindowW(windowClassName.c_str(), nullptr));
    CHECK(transaction(L"completed"));
    ReleaseMutex(busy);
    CloseHandle(busy);
    CHECK(runningVersion() == L"0.1.0" && !fs::exists(recovered));
    CHECK(platform.stop(error));
    // A recovery that could not finish: only the version it returns to is started.
    world.install(L"0.2.0", "healthy");
    CHECK(writeInstallation(layout, {L"0.2.0", L"0.1.0"}));
    CHECK(writeRecord(layout.transactionState(), {{"step", L"health-checking"}, {"ran", L"1"}}));
    CHECK(settingsRestorePending(layout) && !settingsRestorePending(layout, true));
    CHECK(writeRecord(layout.transactionState(), {{"step", L"completed"}, {"ran", L"1"}}));
    CHECK(!settingsRestorePending(layout));
    CHECK(transaction(L"health-checking")); // The stand-in updater leaves it as it is.
    CHECK(run(L"") == 0 && fs::exists(recovered));
    CHECK(runningVersion() == L"0.1.0");
    CHECK(platform.stop(error));
    CHECK(writeInstallation(layout, {L"0.1.0", {}}));
    CHECK(installRootOf(layout.version(L"0.1.0") / L"Luardex.exe") == world.root);
    CHECK(!installRootOf(program) && !installRootOf(testApp));
    write(layout.installState(), "luardex-record 1\ncurrent ..\\..\nend\n");
    CHECK(!readInstallation(layout));
}
}

// The package comes in many small pieces; what the application is told stays at a few reports a second.
void progressReports() {
    World world("progress");
    world.publishRelease(L"0.2.0", "healthy");
    CHECK(world.check().installable);
    world.statuses.clear();
    const auto begun = GetTickCount64();
    CHECK(world.download().state == State::ready);
    const auto elapsed = GetTickCount64() - begun;
    const auto told = std::count(world.statuses.begin(), world.statuses.end(), "downloading");
    const auto pieces = world.server.bodies[downloads + L"v0.2.0/Luardex.zip"].size() / 1000;
    CHECK(pieces > 100);
    CHECK(told >= 1 && static_cast<unsigned long long>(told) <= 2 + elapsed / 200);
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) return 2;
    SetEnvironmentVariableW(L"LUARDEX_UPDATE_TEST", runId.c_str());
    winrt::init_apartment();
    dx::setDataProfile(dx::DataProfile::development); // The diagnostic log, away from the user's own.
    scratch = argv[1];
    testApp = fs::path(argv[2]).make_preferred();
    launcher = fs::path(argv[3]).make_preferred();
    scratch.make_preferred();
    checking();
    revokedAfterLeak();
    revokedByRefusedOffer();
    updatingAndBack();
    healthDeadline();
    unhealthyVersions();
    interruptions();
    blockedRollbackRecord();
    unreadableRecord();
    checkingAgainWhenReady();
    failedDownloads();
    progressReports();
    refusedApplies();
    hostileFiles();
    incompleteSnapshots();
    settingsAddedByTrial();
    startingFromTheRoot();
    std::printf("%d failure(s)\n", test::failures);
    return test::failures ? 1 : 0;
}
