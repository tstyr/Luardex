// Where a plugin keeps its files: the folder the application gives it ("data-folder"), and what the official samples
// do with what an earlier version kept beside their program. Every profile here is a folder under the one given, and
// the temporary folder of the CLI is too. No window and no communication.
//   PluginDataScenario <folder to work in> <LuardexPluginTool> <frozen SDK plugin> <notes> <todo> <github> <test.json>
// <notes>, <todo> and <github> are the folders with a built sample and its plugin.json; <test.json> is that of notes.
#include "../samples/plugins/notes/store.h"
#include "core/data_profile.h"
#include "plugins/plugin_manager.h"
#include "plugins/plugin_values.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

using namespace dx;

namespace {
const std::wstring notesId = L"io.github.luardex.notes";
const std::string oldWords = R"({"version":1,"lines":["old words"]})";

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}
void put(const fs::path& file, std::string_view bytes) {
    fs::create_directories(file.parent_path());
    const HANDLE out = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    require(out != INVALID_HANDLE_VALUE && WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr),
        "a file of the test is written");
    CloseHandle(out);
}
std::string bytesOf(const fs::path& file) {
    const HANDLE in = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (in == INVALID_HANDLE_VALUE) return {};
    std::string bytes(128 * 1024, '\0');
    DWORD read = 0;
    require(ReadFile(in, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) != 0, "a file is read");
    CloseHandle(in);
    bytes.resize(read);
    return bytes;
}
void junction(const fs::path& link, const fs::path& target) {
    fs::create_directories(link.parent_path());
    fs::create_directories(target);
    const auto command = L"cmd /d /c mklink /J \"" + link.wstring() + L"\" \"" + target.wstring() + L"\" >nul";
    require(_wsystem(command.c_str()) == 0, "a junction is made");
}
// The program and its plugin.json, without whatever a run of the build left beside them.
void copyPlugin(const fs::path& built, const fs::path& to) {
    fs::create_directories(to);
    for (const auto& entry : fs::directory_iterator(built)) {
        const auto extension = entry.path().extension();
        if (entry.is_regular_file() && (extension == L".exe" || extension == L".dll" || entry.path().filename() == L"plugin.json"))
            fs::copy_file(entry.path(), to / entry.path().filename(), fs::copy_options::overwrite_existing);
    }
}
PluginManifest manifestOf(const fs::path& folder) {
    auto loaded = loadPluginManifest(folder);
    require(loaded.manifest.has_value(), "the manifest loads");
    return *loaded.manifest;
}
PluginLimits patient() {
    PluginLimits limits;
    limits.startMs = 10000;
    limits.requestMs = 5000;
    limits.stopMs = 5000;
    limits.memoryBytes = 1024ull * 1024 * 1024; // AddressSanitizer needs more than a plugin is given.
    limits.cpuPercent = 0;
    return limits;
}
PluginHostInfo hostBefore() { // An application from before data folders.
    auto host = luardexPluginHost();
    std::erase(host.features, L"data-folder");
    return host;
}
std::wstring typedIn(const ViewNode& node) {
    std::wstring all = node.type == ViewType::field ? node.typed + L"\n" : std::wstring{};
    for (const auto& child : node.children) all += typedIn(child);
    return all;
}
// The notes sample as the application runs it: what its widget holds, and then, if given, a line typed into it.
std::wstring notes(const PluginManifest& manifest, const fs::path& data, const wchar_t* type = nullptr,
    const PluginHostInfo& host = luardexPluginHost()) {
    PluginProcess plugin(manifest, patient(), {}, host, data);
    require(plugin.start() && plugin.sendWidgetState(L"note", true), "the sample starts");
    const auto view = plugin.renderWidget(L"note");
    require(view.has_value(), "it draws its widget");
    if (type) {
        PluginPanelInput input;
        input.id = L"note.1";
        input.text = type;
        input.committed = true;
        require(plugin.sendWidgetInput(L"note", input) && plugin.renderWidget(L"note"), "it takes what is typed");
    }
    plugin.requestStop();
    require(plugin.waitForExit(10000), "it ends");
    plugin.stop();
    return typedIn(*view);
}
bool shows(const std::wstring& typed, std::wstring_view words) { return typed.find(words) != std::wstring::npos; }

void checkPlace(const fs::path& root) {
    const auto profile = profileDirectory(root / L"places", DataProfile::development);
    require(profile.filename() == L"DesktopExtension.Dev" &&
        pluginDataFolder(profile, notesId) == profile / L"plugin-data" / notesId, "one folder in the profile");
    require(!fs::exists(profile / L"plugin-data"), "asking makes nothing");
    require(pluginDataFolder({}, notesId).empty(), "none without a profile");
    for (const auto* id : {L"", L"notes", L"..", L"a..b", L"a.b\\c", L"a.b/c", L"a.b:c", L"A.b", L"a.b.", L".a.b", L"a b.c"})
        require(pluginDataFolder(profile, id).empty(), "none for what is not an id");
    for (const auto* id : {L"con.x", L"nul.a.b", L"com1.x", L"lpt9.x", L"aux.x", L"prn.x"})
        require(pluginDataFolder(profile, id) == profile / L"plugin-data" / (L"_" + std::wstring(id)),
            "a device name is not used as it is");
    for (const auto* id : {L"console.x", L"com.x", L"x.con"})
        require(pluginDataFolder(profile, id) == profile / L"plugin-data" / id, "nor is another name changed");

    junction(profile / L"plugin-data" / notesId, root / L"places" / L"elsewhere");
    require(pluginDataFolder(profile, notesId).empty(), "none where the folder is a junction");
    require(!pluginDataFolder(profile, L"io.github.other").empty(), "another one has its own");
    const auto linked = profileDirectory(root / L"places", DataProfile::product);
    junction(linked / L"plugin-data", root / L"places" / L"elsewhere");
    require(pluginDataFolder(linked, notesId).empty(), "none where all of them are behind a junction");

    // The CLI removes its folder this way, with whatever a plugin put into it.
    const auto made = root / L"places" / L"made", kept = root / L"places" / L"outside" / L"kept.txt";
    put(kept, "kept");
    junction(made / L"link", kept.parent_path());
    fs::remove_all(made);
    require(!fs::exists(made) && bytesOf(kept) == "kept", "what a junction points to stays");
}

// Installed under plugins: the folder is the one the sample used before, with a host that gives it or without.
void checkInstalled(const fs::path& root, const fs::path& built) {
    for (const auto which : {DataProfile::product, DataProfile::development}) {
        const auto profile = profileDirectory(root / (which == DataProfile::development ? L"dev" : L"product"), which);
        const auto folder = profile / L"plugins" / L"notes";
        copyPlugin(built, folder);
        const auto manifest = manifestOf(folder);
        const auto data = pluginDataFolder(profile, manifest.id);
        put(data / L"note.json", oldWords);
        require(shows(notes(manifest, data, L"new words"), L"old words"), "what was kept there is shown");
        require(bytesOf(data / L"note.json").find("new words") != std::string::npos, "and saved there");
        require(shows(notes(manifest, {}, L"from an older host", hostBefore()), L"new words"),
            "a host from before gets the same place");
        require(bytesOf(data / L"note.json").find("from an older host") != std::string::npos, "which it writes");
        require(!fs::exists(folder / L"data"), "nothing beside the program");
    }
    require(!fs::exists(root / L"dev" / L"DesktopExtension"), "the development profile is its own");

    // Where the host gives nothing because the folder is a junction, an installed sample keeps to the place it
    // used before, junction or not, so that what was kept there stays in view.
    const auto profile = profileDirectory(root / L"junction", DataProfile::development);
    const auto folder = profile / L"plugins" / L"notes";
    copyPlugin(built, folder);
    const auto manifest = manifestOf(folder);
    const auto target = root / L"junction" / L"elsewhere";
    junction(profile / L"plugin-data" / manifest.id, target);
    put(target / L"note.json", oldWords);
    require(pluginDataFolder(profile, manifest.id).empty(), "no folder is given for it");
    require(shows(notes(manifest, {}, L"typed there"), L"old words"), "what was kept there is still shown");
    require(bytesOf(target / L"note.json").find("typed there") != std::string::npos,
        "and the sample writes it through the junction, as before");
}

// Installed through a junction: what was beside the program is copied into the profile once, and stays.
void checkLinked(const fs::path& root, const fs::path& built) {
    const auto profile = profileDirectory(root / L"linked", DataProfile::development);
    const auto build = root / L"linked" / L"build" / L"notes", source = build / L"data" / L"note.json";
    copyPlugin(built, build);
    put(source, oldWords);
    junction(profile / L"plugins" / L"notes", build);
    const auto found = discoverPlugins(profile / L"plugins");
    require(found.size() == 1 && found[0].manifest && found[0].manifest->folder.parent_path().filename() == L"build",
        "a linked plugin runs from where it is");
    const auto manifest = *found[0].manifest;
    const auto data = pluginDataFolder(profile, manifest.id);
    const auto moving = fs::path(data) += L"~moving";

    require(shows(notes(manifest, {}, nullptr, hostBefore()), L"old words"), "a host from before: beside the program");
    require(!fs::exists(profile / L"plugin-data"), "and nothing is copied for it");
    {
        const HANDLE held = CreateFileW(source.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(held != INVALID_HANDLE_VALUE, "the old file is held");
        notes(manifest, data);
        CloseHandle(held);
    }
    require(!fs::exists(data) && !fs::exists(moving), "what cannot be copied leaves nothing half done");

    put(moving / L"note.json", "cut off"); // As an end on the way would leave it.
    require(shows(notes(manifest, data), L"old words"), "what was beside the program is shown");
    require(bytesOf(data / L"note.json") == oldWords && !fs::exists(moving), "all of it, from the start again");
    require(bytesOf(source) == oldWords, "and the old file is as it was");
    notes(manifest, data, L"new words");
    require(bytesOf(data / L"note.json").find("new words") != std::string::npos && bytesOf(source) == oldWords,
        "what is typed goes to the profile only");
    put(source, R"({"version":1,"lines":["written beside it later"]})");
    require(shows(notes(manifest, data), L"new words"), "it is copied once");
}

// The other two samples copy their files as the program is told of its folder.
void checkCopies(const fs::path& root, const fs::path& built, std::initializer_list<const wchar_t*> names) {
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto build = root / L"build" / built.parent_path().filename(); // .../samples/<name>/<configuration>
    copyPlugin(built, build);
    for (const auto* name : names) put(build / L"data" / name, "as it was");
    const auto manifest = manifestOf(build);
    const auto data = pluginDataFolder(profile, manifest.id);
    PluginProcess plugin(manifest, patient(), {}, luardexPluginHost(), data);
    require(plugin.start(), "the sample starts");
    for (const auto* name : names)
        require(bytesOf(data / name) == "as it was" && bytesOf(build / L"data" / name) == "as it was", "each file is copied");
}

// Linked to a folder that is itself under a "plugins": what the version before kept is beside that one.
void checkNested(const fs::path& root, const fs::path& built, std::initializer_list<const wchar_t*> names) {
    const auto sample = built.parent_path().filename(); // .../samples/<name>/<configuration>
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto build = root / L"other" / L"plugins" / sample;
    copyPlugin(built, build);
    junction(profile / L"plugins" / sample, build);
    const auto manifest = *discoverPlugins(profile / L"plugins")[0].manifest;
    const auto data = pluginDataFolder(profile, manifest.id);
    const auto before = root / L"other" / L"plugin-data" / manifest.id;
    for (const auto* name : names) put(before / name, oldWords);
    const auto run = [&](const fs::path& given, const PluginHostInfo& host) {
        PluginProcess plugin(manifest, patient(), {}, host, given);
        require(plugin.start(), "the sample starts");
        plugin.requestStop();
        require(plugin.waitForExit(10000), "it ends");
        plugin.stop();
    };
    run({}, hostBefore());
    require(!fs::exists(profile / L"plugin-data"), "a host from before copies nothing");
    if (manifest.id == notesId)
        require(shows(notes(manifest, {}, nullptr, hostBefore()), L"old words"), "and shows what was beside the other one");
    run(data, luardexPluginHost());
    for (const auto* name : names)
        require(bytesOf(data / name) == oldWords && bytesOf(before / name) == oldWords,
            "what was beside the other \"plugins\" is copied, and stays");
    if (manifest.id == notesId) require(shows(notes(manifest, data), L"old words"), "and is shown");
}

const std::initializer_list<std::wstring_view> noteNames{L"note.json", L"note2.json"};

// The old place is the given folder, spelled another way: it is used as it is, and nothing is made beside it.
void checkSpellings(const fs::path& root) {
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto program = profile / L"plugins" / L"notes" / L"notes.exe";
    const auto data = profile / L"plugin-data" / notesId;
    const auto nothingBeside = [&] {
        for (const auto& entry : fs::directory_iterator(data.parent_path()))
            require(entry.path().filename() == notesId, "nothing is made beside the folder");
    };
    std::wstring upper = data.wstring();
    CharUpperBuffW(upper.data(), static_cast<DWORD>(upper.size()));
    for (const auto& spelled : {fs::path(upper), fs::path(data.wstring() + L"\\")}) {
        kept::place(spelled, program, notesId, noteNames);
        require(!fs::exists(data), "nothing is made where neither is there yet");
    }
    put(data / L"note.json", oldWords);
    std::wstring shorter(MAX_PATH, L'\0');
    shorter.resize(GetShortPathNameW(data.c_str(), shorter.data(), static_cast<DWORD>(shorter.size())));
    const bool differs = !shorter.empty() && _wcsicmp(shorter.c_str(), data.c_str()) != 0;
    std::printf("short names: %s\n", differs ? "checked" : "off here, not checked");
    for (const auto& spelled : {fs::path(upper), fs::path(data.wstring() + L"\\"), differs ? fs::path(shorter) : data}) {
        require(fs::equivalent(kept::place(spelled, program, notesId, noteNames), data), "the same folder is used");
        require(bytesOf(data / L"note.json") == oldWords, "as it was");
        nothingBeside();
    }

    // Another place, with a separator at the end of the given one: the names beside it are not made inside it.
    const auto built = root / L"build" / L"notes" / L"notes.exe";
    put(built.parent_path() / L"data" / L"note.json", oldWords);
    const auto other = profile / L"plugin-data" / L"io.github.other";
    require(fs::equivalent(kept::place(fs::path(other.wstring() + L"\\"), built, L"io.github.other", noteNames), other) &&
        bytesOf(other / L"note.json") == oldWords, "and it is copied");

    // A folder that is there and empty is not filled again, as after its files were deleted.
    fs::remove(other / L"note.json");
    require(kept::place(other, built, L"io.github.other", noteNames) == other && fs::is_empty(other), "it stays empty");
}

// The last step, where another start was quicker or the folder cannot be moved.
void checkSettling(const fs::path& root) {
    const auto before = root / L"before", given = root / L"given", moving = root / L"given~moving";
    put(moving / L"note.json", "first");
    require(kept::settled(moving, given, before, noteNames) == given && bytesOf(given / L"note.json") == "first" &&
        !fs::exists(moving), "the folder beside takes the name");
    put(moving / L"note.json", "second");
    require(kept::settled(moving, given, before, noteNames) == given, "where the name is taken, that folder is used");
    require(bytesOf(given / L"note.json") == "first" && !fs::exists(moving), "as it is, and nothing stays beside it");
    fs::remove_all(given);
    put(moving / L"note.json", "held");
    const HANDLE held = CreateFileW((moving / L"note.json").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    require(held != INVALID_HANDLE_VALUE, "a file beside is held");
    require(kept::settled(moving, given, before, noteNames) == before && !fs::exists(given),
        "where it cannot be moved, this run keeps the old place");
    CloseHandle(held);
}

// While another start is carrying, this one neither touches the folder beside the given one nor copies.
void checkTurn(const fs::path& root) {
    const auto program = root / L"build" / L"notes.exe";
    const auto before = program.parent_path() / L"data", given = root / L"profile" / notesId;
    const auto moving = fs::path(given) += L"~moving", turn = fs::path(given) += L"~turn";
    put(before / L"note.json", oldWords);
    put(moving / L"note.json", "theirs");
    const HANDLE other = CreateFileW(turn.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(other != INVALID_HANDLE_VALUE, "another start holds its turn");
    require(kept::place(given, program, notesId, noteNames) == before, "this run keeps the old place");
    require(bytesOf(moving / L"note.json") == "theirs" && !fs::exists(given), "and leaves the other one's work");
    CloseHandle(other);
    require(kept::place(given, program, notesId, noteNames) == given && bytesOf(given / L"note.json") == oldWords &&
        !fs::exists(moving) && !fs::exists(turn), "the next start carries, and leaves nothing beside");
}

// A start that finds the turn taken waits for the other one, instead of writing where nothing will carry it from.
void checkWaiting(const fs::path& root) {
    for (const bool finished : {true, false}) {
        const auto here = root / (finished ? L"finished" : L"left");
        const auto program = here / L"build" / L"notes.exe";
        const auto before = program.parent_path() / L"data", given = here / L"profile" / notesId;
        put(before / L"note.json", oldWords);
        fs::create_directories(given.parent_path());
        const HANDLE other = CreateFileW((fs::path(given) += L"~turn").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
            FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        require(other != INVALID_HANDLE_VALUE, "another start holds its turn");
        std::thread rest([&] {
            Sleep(150);
            if (finished) put(given / L"note.json", "the other one's"); // Seen while it still holds the turn.
            else CloseHandle(other); // It ends without having made the folder.
        });
        const auto used = kept::place(given, program, notesId, noteNames);
        rest.join();
        if (finished) CloseHandle(other);
        require(used == given && bytesOf(given / L"note.json") == (finished ? "the other one's" : oldWords),
            finished ? "it takes the folder the other one made" : "it carries once the turn is free");
    }
}

// Two starts at the same moment: both end up with the given folder.
void checkTogether(const fs::path& root) {
    for (int round = 0; round < 100; ++round) {
        const auto here = root / std::to_wstring(round);
        const auto program = here / L"build" / L"notes.exe";
        const auto given = here / L"profile" / notesId;
        put(program.parent_path() / L"data" / L"note.json", oldWords);
        std::atomic<int> ready{0};
        fs::path used[2];
        const auto start = [&](int which) {
            for (++ready; ready < 2;) YieldProcessor();
            used[which] = kept::place(given, program, notesId, noteNames);
        };
        std::thread first(start, 0), second(start, 1);
        first.join();
        second.join();
        require(used[0] == given && used[1] == given && bytesOf(given / L"note.json") == oldWords,
            "starts side by side both use the given folder, with what was carried");
    }
}

// As the application does it, and what it logs where it gives no folder.
void checkManager(const fs::path& root, const fs::path& built) {
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto build = root / L"build" / L"notes";
    copyPlugin(built, build);
    put(build / L"data" / L"note.json", oldWords);
    junction(profile / L"plugins" / L"notes", build);
    const auto manifest = *discoverPlugins(profile / L"plugins")[0].manifest;
    require(approvePlugin(profile, manifest, PluginEntryFile(manifest.entry).sha256()), "approved");

    std::mutex mutex;
    std::vector<std::wstring> lines;
    const auto run = [&] {
        PluginManager manager(profile / L"plugins", [] {}, patient(), [&](const std::wstring&, const std::wstring& line) {
            const std::lock_guard lock(mutex);
            lines.push_back(line);
        }, profile);
        manager.setEnabled({notesId});
        const auto began = GetTickCount64();
        for (;;) {
            const auto status = manager.status();
            if (status.size() == 1 && status[0].state == PluginState::running) break;
            require(GetTickCount64() - began < 20000, "the plugin runs");
            Sleep(20);
        }
    };
    run();
    require(bytesOf(profile / L"plugin-data" / notesId / L"note.json") == oldWords, "the application gives the folder");

    fs::remove_all(profile / L"plugin-data");
    const auto elsewhere = root / L"elsewhere";
    junction(profile / L"plugin-data" / notesId, elsewhere);
    lines.clear();
    run();
    require(fs::is_empty(elsewhere), "nothing is written through a junction");
    require(lines.size() == 1 && lines[0].find(L"junction") != std::wstring::npos &&
        lines[0].find(L'\\') == std::wstring::npos, "one line says so, without a path");
}

// An SDK from before the folder reads past it.
void checkOldPlugin(const fs::path& root, const fs::path& frozen) {
    const auto folder = root / L"frozen";
    fs::create_directories(folder);
    fs::copy_file(frozen, folder / L"old.exe");
    put(folder / L"plugin.json", R"({"manifestVersion":1,"apiVersion":0,"id":"test.old","name":"Old","version":"1.0.0",)"
        R"("entry":"old.exe","contributes":["topbar"]})");
    PluginProcess plugin(manifestOf(folder), patient(), {}, luardexPluginHost(), root / L"its data");
    require(plugin.start() && plugin.render(L"topbar").has_value(), "a plugin from before runs as before");
}

// The exit code of the tool; what it printed goes to output.
DWORD runTool(const fs::path& tool, const std::wstring& arguments, std::string& output) {
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE read{}, write{};
    require(CreatePipe(&read, &write, &inherited, 0) && SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0), "a pipe");
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = startup.hStdError = write;
    std::wstring command = L"\"" + tool.wstring() + L"\" " + arguments;
    PROCESS_INFORMATION process{};
    require(CreateProcessW(tool.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
        &startup, &process), "the tool starts");
    CloseHandle(write);
    char chunk[4096];
    DWORD count = 0;
    output.clear();
    while (ReadFile(read, chunk, sizeof(chunk), &count, nullptr) && count) output.append(chunk, count);
    CloseHandle(read);
    require(WaitForSingleObject(process.hProcess, 30000) == WAIT_OBJECT_0, "the tool ends");
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return code;
}

// The folders of a run that appear in the temporary folder while the tool works. Windows keeps what happened for the
// handle, so nothing is missed although it is read afterwards.
std::vector<std::wstring> madeDuring(const fs::path& folder, const fs::path& tool, const std::wstring& arguments) {
    const HANDLE watched = CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    OVERLAPPED change{};
    change.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    alignas(DWORD) char seen[4096];
    require(watched != INVALID_HANDLE_VALUE && change.hEvent && ReadDirectoryChangesW(watched, seen, sizeof(seen), FALSE,
        FILE_NOTIFY_CHANGE_DIR_NAME, nullptr, &change, nullptr), "the temporary folder is watched");
    std::string output;
    require(runTool(tool, arguments, output) == 0, "the watched run passes");
    DWORD bytes = 0;
    require(WaitForSingleObject(change.hEvent, 10000) == WAIT_OBJECT_0 &&
        GetOverlappedResult(watched, &change, &bytes, FALSE) && bytes, "a folder was made there");
    std::vector<std::wstring> made;
    for (DWORD at = 0;;) {
        const auto* each = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(seen + at);
        if (each->Action == FILE_ACTION_ADDED) made.emplace_back(each->FileName, each->FileNameLength / sizeof(wchar_t));
        if (!each->NextEntryOffset) break;
        at += each->NextEntryOffset;
    }
    CloseHandle(watched);
    CloseHandle(change.hEvent);
    return made;
}

// The CLI never uses the folder of a profile: not even for a plugin installed in one.
void checkTool(const fs::path& root, const fs::path& tool, const fs::path& built, const fs::path& script) {
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto folder = profile / L"plugins" / L"notes";
    copyPlugin(built, folder);
    const auto real = profile / L"plugin-data" / notesId / L"note.json";
    put(real, oldWords);
    const auto temporary = root / L"temporary";
    fs::create_directories(temporary);
    require(SetEnvironmentVariableW(L"TMP", temporary.c_str()) && SetEnvironmentVariableW(L"TEMP", temporary.c_str()),
        "the temporary folder of the tool is one of the test");

    std::string output;
    const auto arguments = L"test --show --json --plugin-dir \"" + folder.wstring() + L"\" --script \"" + script.wstring() + L"\"";
    require(runTool(tool, arguments, output) == 0, "the script of the sample passes beside a profile with content");
    require(bytesOf(real) == oldWords && !fs::exists(folder / L"data"), "the profile and the plugin folder are untouched");
    require(fs::is_empty(temporary), "the folder of the run is removed");
    require(output.find(temporary.filename().string() + "\\") == std::string::npos &&
        output.find("LuardexPluginTool-data") == std::string::npos, "the report gives no path of it");

    const auto named = root / L"named";
    require(runTool(tool, arguments + L" --data-dir \"" + named.wstring() + L"\"", output) == 0, "with a folder named");
    require(!bytesOf(named / L"note.json").empty() && bytesOf(real) == oldWords && fs::is_empty(temporary),
        "it is used and kept");

    // What an earlier version left beside a build does not come into a run of the tool.
    const auto build = root / L"build" / L"notes";
    copyPlugin(built, build);
    put(build / L"data" / L"note.json", oldWords);
    require(runTool(tool, L"test --plugin-dir \"" + build.wstring() + L"\" --script \"" + script.wstring() + L"\"", output) == 0 &&
        bytesOf(build / L"data" / L"note.json") == oldWords, "a build with old content");

    // The folder of a run has a name that cannot be guessed: a random GUID, another for each run.
    const std::wstring prefix = L"LuardexPluginTool-data-";
    const auto first = madeDuring(temporary, tool, arguments), second = madeDuring(temporary, tool, arguments);
    require(first.size() == 1 && second.size() == 1 && first != second, "each run has a folder of its own");
    require(first[0].starts_with(prefix) && first[0].size() == prefix.size() + 38 && first[0][prefix.size() + 15] == L'4',
        "its name ends in a random GUID");

    // Looking into a package unpacks it into a folder named the same way, and removes it, refused or not.
    const auto archive = root / L"notes.luardex-plugin";
    require(runTool(tool, L"pack --plugin-dir \"" + built.wstring() + L"\" --out \"" + archive.wstring() + L"\"", output) == 0,
        "a package of the sample");
    const auto inspect = L"inspect --package \"" + archive.wstring() + L"\"";
    const std::wstring unpacked = L"LuardexPluginTool-";
    const auto third = madeDuring(temporary, tool, inspect), fourth = madeDuring(temporary, tool, inspect);
    require(third.size() == 1 && fourth.size() == 1 && third != fourth, "each look has a folder of its own");
    require(third[0].starts_with(unpacked) && third[0].size() == unpacked.size() + 38 && third[0][unpacked.size() + 15] == L'4',
        "its name ends in a random GUID too");
    require(fs::is_empty(temporary), "the folder of the look is removed");
    put(root / L"broken.luardex-plugin", "not a package");
    require(runTool(tool, L"inspect --package \"" + (root / L"broken.luardex-plugin").wstring() + L"\"", output) == 3 &&
        fs::is_empty(temporary), "also after a refusal");

    // Without a temporary folder to make it in, the run ends before the plugin starts, and nothing is made.
    const auto missing = root / L"missing";
    require(SetEnvironmentVariableW(L"TMP", missing.c_str()) && SetEnvironmentVariableW(L"TEMP", missing.c_str()),
        "the temporary folder of the tool is one that is not there");
    require(runTool(tool, arguments, output) == 3 && output.find("The data folder could not be made.") != std::string::npos &&
        !fs::exists(missing), "a run without a temporary folder");
    require(runTool(tool, inspect, output) == 3 && output.find("No temporary folder is available.") != std::string::npos &&
        !fs::exists(missing), "a look without a temporary folder");
}
}

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment();
    if (argc != 8) {
        std::fprintf(stderr, "a folder, the tool, the old plugin, the three samples and the script of notes\n");
        return 2;
    }
    const fs::path root = argv[1];
    std::error_code ignored;
    fs::remove_all(root, ignored); // Junctions of an earlier run go; what they point to is under the same folder.
    fs::create_directories(root);
    checkPlace(root);
    checkInstalled(root / L"installed", argv[4]);
    checkLinked(root, argv[4]);
    checkCopies(root / L"todo", argv[5], {L"list.json", L"list2.json"});
    checkCopies(root / L"github", argv[6], {L"github.json"});
    checkNested(root / L"nested-notes", argv[4], {L"note.json", L"note2.json"});
    checkNested(root / L"nested-todo", argv[5], {L"list.json", L"list2.json"});
    checkNested(root / L"nested-github", argv[6], {L"github.json"});
    checkSpellings(root / L"spelled");
    checkSettling(root / L"settling");
    checkTurn(root / L"turn");
    checkWaiting(root / L"waiting");
    checkTogether(root / L"together");
    checkManager(root / L"manager", argv[4]);
    checkOldPlugin(root / L"old", argv[3]);
    checkTool(root / L"tool", argv[2], argv[4], argv[7]);
    std::puts("passed");
    return 0;
}
