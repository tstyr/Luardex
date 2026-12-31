// Plugins that wait without a process until something needs them, with real processes. The rules themselves are
// checked by tests/portable/PluginDemandScenario.cpp.
#include "core/data_profile.h"
#include "plugins/plugin_manager.h"

#include <fstream>
#include <iostream>
#include <mutex>

using namespace dx;

namespace {
void require(bool value, const std::string& message) {
    if (value) return;
    std::cerr << "on demand: " << message << std::endl;
    std::exit(1);
}
template <class Done> bool eventually(Done done) {
    const auto until = GetTickCount64() + 15000; // A start can be slow under a virus scanner.
    while (!done()) {
        if (GetTickCount64() >= until) return false;
        Sleep(10);
    }
    return true;
}
bool gone(DWORD pid) {
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process) return true;
    const bool ended = WaitForSingleObject(process, 5000) == WAIT_OBJECT_0;
    CloseHandle(process);
    return ended;
}

const char* const widgetOnly =
    R"(,"contributes":["widget"],"widgets":[{"id":"clock","name":"Clock"},{"id":"counter","name":"Counter"}])";
const char* const searchOnly = R"(,"contributes":["search"],"permissions":["launcher:query"])";
const char* const topbar = R"(,"contributes":["topbar"])";
const char* const actionOnly = R"(,"quickActions":[{"id":"slow","label":"Slow"}])";

struct Setup {
    fs::path testPlugin, scratch;
    std::wstring add(const fs::path& root, const std::string& id, const std::string& mode, const std::string& rest) const {
        const auto folder = root / id;
        fs::create_directories(folder);
        fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
        std::ofstream(folder / "mode.txt") << mode;
        std::ofstream(folder / "plugin.json") << "{\"manifestVersion\":1,\"apiVersion\":0,\"name\":\"Test\","
            "\"version\":\"1.0.0\",\"id\":\"" << id << "\",\"entry\":\"plugin.exe\"" << rest << "}";
        const auto loaded = loadPluginManifest(folder);
        require(loaded.manifest && pluginRunnable(*loaded.manifest), "fixture " + id);
        return loaded.manifest->id;
    }
};

struct Host {
    std::mutex mutex;
    std::vector<std::pair<std::wstring, std::wstring>> lines;
    PluginManager manager;
    explicit Host(const fs::path& root, const fs::path& profile = {})
        : manager(root, [] {}, limits(), [this](const std::wstring& id, const std::wstring& line) {
              std::lock_guard lock(mutex);
              lines.emplace_back(id, line);
          }, profile) {}
    static PluginLimits limits() {
        PluginLimits limits;
        limits.startMs = 8000;
        limits.requestMs = 1500;
        limits.stopMs = 1000;
        limits.actionMs = 1500;
        return limits;
    }
    PluginStatus status(const std::wstring& id) const {
        for (const auto& each : manager.status())
            if (each.id == id) return each;
        return {};
    }
    PluginUsage usage(const std::wstring& id) const {
        for (const auto& each : manager.usage())
            if (each.id == id) return each;
        return {};
    }
    PluginQuickAction action(const std::wstring& id) const {
        for (const auto& each : manager.quickActions())
            if (each.plugin == id) return each;
        return {};
    }
    auto logged(const std::wstring& id, std::wstring_view line) {
        std::lock_guard lock(mutex);
        return std::count(lines.begin(), lines.end(), std::pair{id, std::wstring(line)});
    }
    bool is(const std::wstring& id, PluginState state, PluginHold hold = PluginHold::none) const {
        const auto now = status(id);
        return now.state == state && now.hold == hold && (state == PluginState::running) == (now.pid != 0);
    }
    bool runs(const std::wstring& id) const { return is(id, PluginState::running); }
    bool waits(const std::wstring& id) const { return is(id, PluginState::idle) && status(id).error.empty(); }
    std::wstring title(const std::wstring& id, uint64_t generation) const {
        const auto now = status(id);
        return now.search && now.search->generation == generation && !now.search->results.empty() ?
            now.search->results.front().title : std::wstring{};
    }
    // Two whole rounds of the coordinator, so that it has decided about everything asked for before.
    void settle() {
        for (int i = 0; i < 2; ++i) {
            const auto before = manager.rounds();
            manager.settingsChanged(L"test.demand.none");
            require(eventually([&] { return manager.rounds() > before; }), "the manager did not wake");
        }
    }
};

// 32 enabled plugins, none of which is needed: no process and no worker. Then one at a time.
void checkStandby(const Setup& setup) {
    const auto root = setup.scratch / L"standby";
    std::vector<std::wstring> ids;
    for (size_t i = 0; i <= pluginMaxStandby; ++i)
        ids.push_back(setup.add(root, "test.demand.p" + std::to_string(i), i % 2 ? "search" : "widgets",
            i % 2 ? searchOnly : widgetOnly));
    Host host(root);
    host.manager.setEnabled(ids);
    require(eventually([&] { return std::all_of(ids.begin(), ids.end() - 1, [&](const auto& id) { return host.waits(id); }); }),
        "32 wait");
    require(host.is(ids.back(), PluginState::failed, PluginHold::tooMany), "one more than can be enabled");
    host.settle();
    require(host.manager.workers() == 0, "no worker for one that waits");
    for (const auto& id : ids) require(host.usage(id).starts == 0, "none was started");

    // Beyond the eighth as well, the user can stop one and have it back.
    host.manager.stop(ids[20]);
    require(eventually([&] { return host.status(ids[20]).phase == pluginStoppedPhase; }), "a waiting one is stopped");
    host.manager.setWidgets({{ids[20], L"clock"}});
    host.settle();
    require(host.status(ids[20]).phase == pluginStoppedPhase && !host.usage(ids[20]).starts, "a widget does not start it");
    host.manager.restart(ids[20]);
    require(eventually([&] { return host.runs(ids[20]); }), "started again for its widget");
    require(host.manager.workers() == 1, "and only that one");

    host.manager.setIdleHibernateMs(700);
    const auto first = host.status(ids[20]);
    const auto hidden = GetTickCount64();
    host.manager.setWidgets({});
    require(eventually([&] { return host.waits(ids[20]); }), "ended once its widget is gone");
    require(GetTickCount64() - hidden >= 600, "not before the time is over");
    require(gone(first.pid) && host.status(ids[20]).generation != first.generation, "its process ended");
    const auto usage = host.usage(ids[20]);
    require(!usage.errors && !usage.timeouts && usage.lastFailure.empty(), "which is no failure");

    host.manager.setWidgets({{ids[20], L"counter"}});
    require(eventually([&] {
        const auto now = host.status(ids[20]);
        return now.state == PluginState::running && now.widgets.size() == 1 && now.widgets[0].view;
    }), "back and drawn when it is seen again");
    // What the user did may be nowhere but in this process.
    const auto pressed = host.manager.widgetInput(ids[20], L"counter", {L"add"});
    require(pressed != 0, "a press");
    const auto used = host.status(ids[20]).pid;
    host.manager.setWidgets({});
    Sleep(1500);
    host.settle();
    require(host.status(ids[20]).pid == used, "one that was given input is not ended for being unused");
    host.manager.stop(ids[20]);
    require(eventually([&] { return host.status(ids[20]).phase == pluginStoppedPhase; }) && gone(used),
        "the user still can");
}

void checkTargets(const Setup& setup) {
    const auto root = setup.scratch / L"targets";
    const auto one = setup.add(root, "test.demand.one", "search-told", searchOnly);
    const auto two = setup.add(root, "test.demand.two", "search-told", searchOnly);
    Host host(root);
    host.manager.setEnabled({one, two});
    require(eventually([&] { return host.waits(one) && host.waits(two); }), "search waits");
    host.manager.setSearchTargets({one});
    const auto asked = host.manager.setSearch(L"abc");
    require(eventually([&] { return host.title(one, asked) == L"3"; }), "the target is started and answers");
    require(host.waits(two) && !host.usage(two).starts, "the other is not even started");
    // Open to every one again: what was typed for one stays with it until it is given once more.
    host.manager.setSearchTargets({});
    host.settle();
    require(!host.usage(two).starts, "a text for one is not passed on by lifting the limit");
    const auto again = host.manager.setSearch(L"abc");
    require(again != asked && eventually([&] { return host.title(one, again) == L"3" && host.title(two, again) == L"3"; }),
        "the same text for every one");
    require(host.manager.setSearch(L"abc") == again, "and not asked twice");
    host.manager.setSearchTargets({two});
    require(!host.manager.activateSearch(one, L"length", again), "nothing of one left out can be chosen");
    require(eventually([&] { return !host.status(one).search; }) && host.title(two, again) == L"3",
        "its candidates go, those of the target stay");
    const auto narrow = host.manager.setSearch(L"abcd");
    require(eventually([&] { return host.title(two, narrow) == L"4"; }), "the target is asked");
    require(host.logged(one, L"asked 4") == 0, "and no other that runs");
    require(eventually([&] { return host.logged(two, L"asked 4") == 1; }), "once"); // Logs are read a moment later.
    require(host.manager.activateSearch(two, L"length", narrow), "a choice");
    // One pipe, in order: had the first been sent the text for the other, its log would say so before this one.
    host.manager.setSearchTargets({one});
    host.manager.setSearch(L"abcde");
    require(eventually([&] { return host.logged(one, L"asked 5") == 1; }), "the first is asked again");
    require(host.logged(one, L"asked 4") == 0, "and never had the text that was for the other");
    host.manager.setIdleHibernateMs(300);
    host.manager.setSearch(L"");
    require(eventually([&] { return host.waits(one) && host.waits(two); }), "ended after the search");
    require(eventually([&] { return host.logged(two, L"chosen length") == 1; }), "the choice arrived before that");
}

void checkBudget(const Setup& setup) {
    const auto root = setup.scratch / L"budget";
    std::vector<std::wstring> ids;
    for (size_t i = 0; i < pluginMaxRunning; ++i)
        ids.push_back(setup.add(root, "test.demand.bar" + std::to_string(i), "counting", topbar));
    const auto widget = setup.add(root, "test.demand.widget", "widgets", widgetOnly);
    const auto quick = setup.add(root, "test.demand.quick", "quick", actionOnly);
    auto all = ids;
    all.insert(all.end(), {widget, quick});
    Host host(root);
    host.manager.setIdleHibernateMs(500);
    host.manager.setEnabled(all);
    const auto running = [&] {
        return std::count_if(all.begin(), all.end(), [&](const auto& id) { return host.runs(id); });
    };
    require(eventually([&] { return running() == 8 && host.waits(widget) && host.waits(quick); }), "eight run");
    std::vector<DWORD> pids;
    for (const auto& id : ids) pids.push_back(host.status(id).pid);

    host.manager.setWidgets({{widget, L"clock"}});
    require(eventually([&] { return host.runs(widget); }), "a widget goes before the top bar");
    require(host.is(ids.back(), PluginState::idle, PluginHold::budget) && !host.status(ids.back()).error.empty() &&
        gone(pids.back()), "the last of the top bar waits for a place and says so");
    require(running() == 8 && host.manager.workers() <= pluginMaxRunning, "never more than eight");
    for (size_t i = 0; i + 1 < ids.size(); ++i) require(host.status(ids[i]).pid == pids[i], "the others go on");
    host.manager.setWidgets({});
    require(eventually([&] { return host.runs(ids.back()); }), "it comes back when there is a place");

    // With input in every one of them, nothing is ended for another. The action says so and is not left waiting.
    for (const auto& id : ids) {
        require(eventually([&] { return host.status(id).items.size() == 1; }), "drawn");
        host.manager.press(id, L"go");
        require(eventually([&] { return host.status(id).items.at(0).text == L"1"; }), "a press");
    }
    pids.clear();
    for (const auto& id : ids) pids.push_back(host.status(id).pid);
    require(eventually([&] { return host.waits(widget); }), "the widget waits again");
    host.manager.runQuickAction(quick, L"slow");
    require(eventually([&] { return host.action(quick).state == PluginQuickActionState::failed; }) &&
        !host.action(quick).message.empty(), "no place for an action");
    host.settle();
    require(host.waits(quick) && host.action(quick).enabled && !host.usage(quick).starts, "it can be used later");
    for (size_t i = 0; i < ids.size(); ++i) require(host.status(ids[i]).pid == pids[i], "no process with input was ended");
    host.manager.setWidgets({{widget, L"clock"}});
    require(eventually([&] { return host.is(widget, PluginState::idle, PluginHold::budget); }), "the widget waits its turn");
    host.manager.stop(ids.front());
    require(eventually([&] { return host.runs(widget); }), "and starts by itself when there is a place");
}

void checkScene(const Setup& setup) {
    const auto root = setup.scratch / L"scene";
    const auto bar = setup.add(root, "test.demand.bar", "ok", topbar);
    const auto used = setup.add(root, "test.demand.used", "counting", topbar);
    const auto widget = setup.add(root, "test.demand.widget", "widgets", widgetOnly);
    const auto quick = setup.add(root, "test.demand.quick", "quick", actionOnly);
    Host host(root);
    host.manager.setWidgets({{widget, L"clock"}});
    host.manager.setEnabled({bar, used, widget, quick});
    require(eventually([&] { return host.runs(bar) && host.runs(used) && host.runs(widget) && host.waits(quick); }), "before");
    host.manager.press(used, L"go");
    require(eventually([&] { return host.status(used).items.at(0).text == L"1"; }), "a press");
    const auto kept = host.status(used).pid;

    host.manager.setSceneSuspended(true);
    require(eventually([&] { return host.is(bar, PluginState::idle, PluginHold::scene) &&
        host.is(widget, PluginState::idle, PluginHold::scene); }), "a scene puts off the top bar and the widget");
    require(host.status(bar).items.empty() && !host.status(bar).error.empty(), "and says so");
    require(host.status(used).pid == kept, "not the one that was given input");
    host.manager.runQuickAction(quick, L"slow");
    require(eventually([&] { return host.action(quick).state == PluginQuickActionState::ready &&
        !host.action(quick).message.empty(); }), "what the user runs still runs");
    require(host.is(bar, PluginState::idle, PluginHold::scene), "without bringing back the others");
    host.manager.setSceneSuspended(false);
    require(eventually([&] { return host.runs(bar) && host.runs(widget); }), "back after the scene");
    require(host.status(used).pid == kept && host.status(used).items.at(0).text == L"1", "with what was given to it");
}

// Needed and unneeded again faster than a process starts or ends.
void checkRace(const Setup& setup) {
    const auto root = setup.scratch / L"race";
    const auto widget = setup.add(root, "test.demand.widget", "widgets", widgetOnly);
    const auto search = setup.add(root, "test.demand.search", "search", searchOnly);
    Host host(root);
    host.manager.setIdleHibernateMs(0);
    host.manager.setEnabled({widget, search});
    for (int round = 0; round < 60; ++round) {
        host.manager.setWidgets(round % 2 ? std::vector<PluginWidgetRequest>{} :
            std::vector<PluginWidgetRequest>{{widget, L"clock"}});
        host.manager.setSearch(round % 3 ? L"" : std::wstring(1 + round % 5, L'a'));
        if (round % 7 == 0) host.manager.setSceneSuspended(round % 2 == 0);
        Sleep(static_cast<DWORD>(round * 7 % 40));
        require(host.manager.workers() <= 2, "one process for each");
    }
    host.manager.setSceneSuspended(false);
    host.manager.setWidgets({{widget, L"clock"}});
    const auto last = host.manager.setSearch(L"abcdef");
    require(eventually([&] { return host.runs(widget) && host.title(search, last) == L"6"; }), "the last wish counts");
    host.manager.setWidgets({});
    host.manager.setSearch(L"");
    require(eventually([&] { return host.waits(widget) && host.waits(search) && host.manager.workers() == 0; }), "all rest");
    require(!host.usage(widget).errors && !host.usage(search).errors && !host.usage(widget).timeouts &&
        !host.usage(search).timeouts, "none of it was a failure");
}

// Waiting takes the approval as running does.
void checkApproval(const Setup& setup) {
    const auto root = setup.scratch / L"approval";
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto id = setup.add(root / L"plugins", "test.demand.widget", "widgets", widgetOnly);
    const auto manifest = *loadPluginManifest(root / L"plugins" / id).manifest;
    Host host(root / L"plugins", profile);
    host.manager.setEnabled({id});
    require(eventually([&] { return host.is(id, PluginState::failed, PluginHold::approval); }), "not approved");
    host.manager.setWidgets({{id, L"clock"}});
    host.settle();
    require(host.is(id, PluginState::failed, PluginHold::approval) && !host.usage(id).starts, "nor started for a widget");
    host.manager.setWidgets({});
    require(approvePlugin(profile, manifest, PluginEntryFile(manifest.entry).sha256()), "approve");
    host.manager.restart(id);
    require(eventually([&] { return host.waits(id); }), "approved");
    std::ofstream(manifest.entry, std::ios::binary | std::ios::app) << 'x'; // Changed while it waits.
    host.manager.setWidgets({{id, L"clock"}});
    require(eventually([&] { return host.is(id, PluginState::failed, PluginHold::approval); }) && !host.usage(id).starts,
        "a changed program is not started from waiting");
}
}

int wmain(int argc, wchar_t** argv) {
    require(argc == 3, "arguments: test plugin, scratch folder");
    winrt::init_apartment();
    const Setup setup{argv[1], argv[2]};
    std::error_code error;
    fs::remove_all(setup.scratch, error);
    checkStandby(setup);
    checkTargets(setup);
    checkBudget(setup);
    checkScene(setup);
    checkRace(setup);
    checkApproval(setup);
    return 0;
}
