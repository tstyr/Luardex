// The automatic restart of a plugin that stopped on its own, and what a plugin is started with. Arguments: the
// test plugin and a scratch folder. Time for the restarts is a counter that only this test moves on, so nothing
// here waits for 2, 10 or 60 seconds. Only copies of the test plugin are ever ended.
#include "plugins/plugin_manager.h"
#include "plugins/plugin_reason.h"
#include "plugins/plugin_values.h"
#include "core/data_profile.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace dx;

namespace {
void require(bool value, const std::string& message) {
    if (value) return;
    std::fprintf(stderr, "plugin recovery: %s\n", message.c_str());
    std::exit(1);
}

void checkRule() {
    using Error = PluginError;
    constexpr ULONGLONG start = 5000, window = 10 * 60 * 1000;
    for (const auto why : {Error::exited, Error::timeout, Error::protocol, Error::rpc}) {
        PluginRestartRule rule;
        require(rule.stopped(why, true, start).delayMs == 2000u, "what stops a running plugin is tried again");
    }
    for (const auto why : {Error::none, Error::manifest, Error::unsupported, Error::launch, Error::capacity,
             static_cast<Error>(1000)}) {
        PluginRestartRule rule;
        const auto decision = rule.stopped(why, true, start);
        require(!decision.delayMs && !decision.limited, "a reason that is not listed was tried again");
        require(rule.stopped(Error::exited, true, start).delayMs == 2000u, "and was counted");
    }
    {
        PluginRestartRule rule;
        for (int i = 0; i < 5; ++i)
            require(!rule.stopped(Error::exited, false, start).delayMs, "a failed start is not repeated");
        require(rule.stopped(Error::exited, true, start).delayMs == 2000u, "and is not counted");
    }
    {
        PluginRestartRule rule;
        require(rule.stopped(Error::exited, true, start).delayMs == 2000u, "first");
        require(rule.stopped(Error::timeout, true, start + 3000).delayMs == 10000u, "second");
        require(rule.stopped(Error::protocol, true, start + 20000).delayMs == 60000u, "third");
        const auto fourth = rule.stopped(Error::exited, true, start + 90000);
        require(!fourth.delayMs && fourth.limited, "no fourth within ten minutes");
        const auto later = rule.stopped(Error::exited, true, start + 100 * window);
        require(!later.delayMs && later.limited, "once over the limit it stays so, however late");
        rule.reset();
        require(rule.stopped(Error::exited, true, start + 100 * window).delayMs == 2000u, "until it is reset");
    }
    {
        // The first restart counts until exactly ten minutes after it.
        PluginRestartRule rule;
        require(rule.stopped(Error::exited, true, start).delayMs == 2000u, "first");
        require(rule.stopped(Error::exited, true, start + window - 1).delayMs == 10000u, "still inside the window");
        require(rule.stopped(Error::exited, true, start + window).delayMs == 10000u, "the first one has left it");
        require(rule.stopped(Error::exited, true, start + window + 1).delayMs == 60000u, "a third inside");
        require(rule.stopped(Error::exited, true, start + window + 2).limited, "a fourth inside");
    }
    {
        PluginRestartRule rule; // Spread out, it is never limited.
        for (ULONGLONG i = 0; i < 20; ++i)
            require(rule.stopped(Error::exited, true, start + i * window).delayMs == 2000u, "one in ten minutes");
    }
}

struct Setup {
    fs::path testPlugin, scratch;
    // A plugin folder that runs the test plugin in one of its modes.
    PluginManifest add(const fs::path& root, const std::string& id, const std::string& mode,
        const std::string& rest = R"(,"contributes":["topbar"])") const {
        const auto folder = root / id;
        fs::create_directories(folder);
        fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
        std::ofstream(folder / "mode.txt") << mode;
        std::ofstream(folder / "plugin.json") << "{\"manifestVersion\":1,\"apiVersion\":0,\"name\":\"Test\","
            "\"version\":\"1.0.0\",\"id\":\"" << id << "\",\"entry\":\"plugin.exe\"" << rest << "}";
        const auto loaded = loadPluginManifest(folder);
        require(loaded.manifest.has_value(), "fixture manifest " + id);
        return *loaded.manifest;
    }
};

PluginLimits quick() {
    PluginLimits limits;
    limits.startMs = 8000; // A first start can be slow under a virus scanner.
    limits.requestMs = 1500;
    limits.stopMs = 300;
    return limits;
}
// Waits for something that takes a process to start or to end, not for the manager's clock.
template <class Done> bool eventually(Done done) {
    const auto until = GetTickCount64() + 10000;
    while (!done()) {
        if (GetTickCount64() >= until) return false;
        Sleep(10);
    }
    return true;
}

struct Host {
    std::atomic<ULONGLONG> now{1000000};
    std::mutex mutex;
    std::vector<std::wstring> lines;
    PluginManager manager;
    explicit Host(const fs::path& root, PluginLimits limits = quick(), const fs::path& profile = {})
        : manager(root, [] {}, limits, [this](const std::wstring&, const std::wstring& line) {
              std::lock_guard lock(mutex);
              lines.push_back(line);
          }, profile, luardexPluginHost(), [this] { return now.load(); }) {}

    PluginStatus status(const std::wstring& id) {
        for (const auto& each : manager.status())
            if (each.id == id) return each;
        return {};
    }
    PluginUsage usage(const std::wstring& id) {
        for (const auto& each : manager.usage())
            if (each.id == id) return each;
        return {};
    }
    size_t noted(std::wstring_view text) {
        std::lock_guard lock(mutex);
        return static_cast<size_t>(std::count_if(lines.begin(), lines.end(),
            [&](const std::wstring& line) { return line.find(text) != line.npos; }));
    }
    // Wakes the manager with something that changes nothing, so that it looks at its clock.
    void poke() { manager.settingsChanged(L"test.recovery.none"); }
    void pass(ULONGLONG ms) {
        now += ms;
        poke();
    }
    // Returns once the manager has made a whole round that began after this call, and so has looked at its clock.
    // Two are waited for: one already under way may have looked before.
    void settle() {
        for (int i = 0; i < 2; ++i) {
            const auto before = manager.rounds();
            poke();
            require(eventually([&] { return manager.rounds() > before; }), "the manager did not wake");
        }
    }
    // The worker of the only plugin, which ended, is cleared away and nothing of its end is still to be heard.
    void ended() {
        require(eventually([&] { return manager.workers() == 0; }), "the ended plugin was not cleared away");
        settle();
    }
    // Still so after the manager has had the chance to think otherwise.
    bool stays(const std::wstring& id, PluginState state) {
        settle();
        return status(id).state == state;
    }
    bool runs(const std::wstring& id, const char* what) {
        require(eventually([&] {
            const auto current = status(id);
            return current.state == PluginState::running && current.pid;
        }), std::string(what) + ": not running");
        return true;
    }
    // Ends the process of a running plugin, as a crash would.
    PluginStatus crash(const std::wstring& id, const char* what) {
        runs(id, what);
        const auto before = status(id);
        const HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, before.pid);
        require(process && TerminateProcess(process, 9), std::string(what) + ": could not end the test plugin");
        require(WaitForSingleObject(process, 5000) == WAIT_OBJECT_0, std::string(what) + ": it did not end");
        CloseHandle(process);
        require(eventually([&] { return status(id).pid != before.pid; }),
            std::string(what) + ": the end was not noticed");
        return status(id);
    }
    void crashWaiting(const std::wstring& id, DWORD delay, const char* what) {
        const auto stopped = crash(id, what);
        require(stopped.state == PluginState::recovering && stopped.restartDelayMs == delay &&
            stopped.restartAt == now + delay && !stopped.restartLimited,
            std::string(what) + ": not waiting the expected time");
    }
    void comesBack(const std::wstring& id, DWORD delay, const char* what) {
        pass(delay);
        runs(id, what);
    }
};

void checkSchedule(const Setup& setup) {
    const auto root = setup.scratch / L"schedule";
    const std::wstring id = L"test.recovery.one";
    setup.add(root, "test.recovery.one", "ok");
    Host host(root);
    host.manager.setEnabled({id});
    host.runs(id, "schedule");

    for (const DWORD delay : {2000u, 10000u, 60000u}) {
        const auto before = host.status(id);
        host.crashWaiting(id, delay, "schedule");
        const auto waiting = host.status(id);
        require(!waiting.pid && waiting.items.empty() && !waiting.error.empty() &&
            waiting.code == PluginError::exited && !host.usage(id).running,
            "a plugin that waits shows nothing of the process that ended");
        host.pass(delay - 1);
        require(host.stays(id, PluginState::recovering), "it was started before its time");
        host.comesBack(id, 1, "schedule");
        const auto after = host.status(id);
        require(after.pid != before.pid && after.generation != before.generation && after.error.empty(),
            "a new process takes the place of the old one");
    }
    const auto last = host.crash(id, "limit");
    require(last.state == PluginState::failed && last.restartLimited && !last.error.empty(),
        "the fourth end within ten minutes stays");
    host.pass(3 * pluginRestartWindowMs);
    require(host.stays(id, PluginState::failed), "a limited plugin was started when the window had passed");
    const auto usage = host.usage(id);
    require(usage.starts == 4 && usage.errors == 4 && !usage.lastFailure.empty(), "what was counted");

    host.manager.restart(id);
    host.runs(id, "restart after the limit");
    require(!host.status(id).restartLimited && !host.usage(id).lastFailure.empty(),
        "the last reason is kept after it runs again");
    host.crashWaiting(id, 2000, "the user's restart counts from zero");
}

void checkUserWins(const Setup& setup) {
    const auto root = setup.scratch / L"user";
    const std::wstring id = L"test.recovery.one";
    setup.add(root, "test.recovery.one", "ok");
    Host host(root);
    host.manager.setEnabled({id});
    host.runs(id, "user");
    // Two automatic restarts first, so that starting the count over can be told from going on with it.
    const auto twice = [&](const char* what) {
        host.crashWaiting(id, 2000, what);
        host.comesBack(id, 2000, what);
        host.crashWaiting(id, 10000, what);
    };

    twice("restart");
    host.manager.restart(id);
    host.runs(id, "restart does not wait");

    twice("retry");
    host.manager.retry();
    host.runs(id, "retry does not wait");

    twice("stop");
    auto starts = host.usage(id).starts;
    host.manager.stop(id);
    require(eventually([&] { return host.status(id).phase == pluginStoppedPhase; }), "stop while waiting");
    host.pass(pluginRestartDelaysMs.back()); // Past any wait, inside the window.
    require(host.stays(id, PluginState::failed) && host.usage(id).starts == starts, "a stopped plugin came back");
    host.manager.restart(id);

    twice("off");
    starts = host.usage(id).starts;
    host.manager.setEnabled({});
    require(eventually([&] { return host.manager.status().empty(); }), "turned off while waiting");
    host.pass(pluginRestartDelaysMs.back());
    host.settle();
    host.manager.setEnabled({id});
    host.runs(id, "on again");
    require(host.usage(id).starts == starts + 1, "a plugin that was off had been started");
    host.crashWaiting(id, 2000, "off and on counts from zero");
    host.comesBack(id, 2000, "off");

    // The time is up, and the user says something at the same moment: the manager hears both at once.
    host.crashWaiting(id, 10000, "stop at the time");
    host.ended();
    starts = host.usage(id).starts;
    host.now += 10000;
    host.manager.stop(id);
    require(eventually([&] { return host.status(id).phase == pluginStoppedPhase; }), "stop at the time");
    require(host.stays(id, PluginState::failed) && host.usage(id).starts == starts, "stop lost to the time");

    host.manager.restart(id);
    twice("restart at the time");
    host.ended();
    starts = host.usage(id).starts;
    host.now += 10000;
    host.manager.restart(id);
    host.runs(id, "restart at the time");
    host.settle();
    require(host.usage(id).starts == starts + 1, "started twice");
    host.crashWaiting(id, 2000, "restart at the time counts from zero");

    host.ended();
    starts = host.usage(id).starts;
    host.now += 2000;
    host.manager.setEnabled({});
    require(eventually([&] { return host.manager.status().empty(); }), "off at the time");
    host.settle();
    host.manager.setEnabled({id});
    host.runs(id, "on after off at the time");
    require(host.usage(id).starts == starts + 1, "off lost to the time");

    host.crashWaiting(id, 2000, "quit");
    starts = host.usage(id).starts;
    host.now += pluginRestartWindowMs;
    host.manager.quit();
    Sleep(300);
    require(host.usage(id).starts == starts, "started while the application was closing");
}

void checkNotRepeated(const Setup& setup) {
    const auto root = setup.scratch / L"never";
    // Each fails before it has shown anything.
    const std::vector<std::wstring> ids{L"test.recovery.crash", L"test.recovery.exit-mid",
        L"test.recovery.init-error", L"test.recovery.absent"};
    for (const auto* mode : {"crash", "exit-mid", "init-error"})
        setup.add(root, std::string("test.recovery.") + mode, mode);
    Host host(root);
    host.manager.setEnabled(ids);
    require(eventually([&] {
        return std::all_of(ids.begin(), ids.end(), [&](const std::wstring& id) {
            const auto state = host.status(id).state;
            return state == PluginState::failed || state == PluginState::recovering;
        });
    }), "failed starts did not settle");
    for (const auto& id : ids)
        require(host.status(id).state == PluginState::failed && !host.status(id).restartDelayMs &&
            !host.status(id).restartLimited, "a failed start was to be repeated");
    host.pass(pluginRestartWindowMs);
    for (const auto& id : ids)
        require(host.stays(id, PluginState::failed) && host.usage(id).starts <= 1, "a failed start was repeated");

    auto off = quick();
    off.restart = false;
    setup.add(setup.scratch / L"off", "test.recovery.one", "ok");
    Host plain(setup.scratch / L"off", off);
    plain.manager.setEnabled({L"test.recovery.one"});
    const auto ended = plain.crash(L"test.recovery.one", "without restarts");
    require(ended.state == PluginState::failed && !ended.restartLimited, "restarts can be turned off");
}

// Ending, not answering and breaking the protocol, each once the plugin was running.
void checkReasons(const Setup& setup) {
    const auto root = setup.scratch / L"reasons";
    const std::vector<std::pair<std::string, PluginError>> cases{{"panel-crash", PluginError::exited},
        {"panel-hang", PluginError::timeout}, {"panel-bad", PluginError::protocol}};
    std::vector<std::wstring> ids;
    for (const auto& [mode, code] : cases) {
        setup.add(root, "test.recovery." + mode, mode, R"(,"contributes":["topbar","panel"])");
        ids.emplace_back(L"test.recovery." + std::wstring(mode.begin(), mode.end()));
    }
    Host host(root);
    host.manager.setEnabled(ids);
    for (size_t i = 0; i < cases.size(); ++i) {
        const auto& id = ids[i];
        host.runs(id, cases[i].first.c_str());
        host.manager.openPanel(id, L"main");
        require(eventually([&] { return host.status(id).state != PluginState::running; }) &&
            host.status(id).state == PluginState::recovering && host.status(id).code == cases[i].second,
            "not tried again: " + cases[i].first);
        host.manager.closePanel();
        host.comesBack(id, 2000, cases[i].first.c_str());
    }
}

// A widget of a plugin that ended is drawn again by the process that takes its place.
void checkWidgetBack(const Setup& setup) {
    const auto root = setup.scratch / L"widget";
    const std::wstring id = L"test.recovery.widget";
    setup.add(root, "test.recovery.widget", "widgets",
        R"(,"contributes":["widget"],"widgets":[{"id":"clock","name":"Clock","width":200,"height":64}])");
    Host host(root);
    const auto drawn = [&] {
        for (const auto& each : host.status(id).widgets)
            if (each.id == L"clock" && each.view) return true;
        return false;
    };
    host.manager.setEnabled({id});
    host.manager.setWidgets({{id, L"clock"}});
    require(eventually(drawn), "the widget is drawn");
    host.crashWaiting(id, 2000, "widget");
    require(host.status(id).widgets.empty(), "no view of the process that ended is left");
    host.comesBack(id, 2000, "widget");
    require(eventually(drawn), "the widget is drawn again");
}

// The panel stays open across the restarts, so that each new process is asked to draw it and ends the same way.
void checkOpenPanel(const Setup& setup) {
    const auto root = setup.scratch / L"panel";
    const std::wstring id = L"test.recovery.panel";
    setup.add(root, "test.recovery.panel", "panel-crash", R"(,"contributes":["topbar","panel"])");
    Host host(root);
    host.manager.setEnabled({id});
    host.runs(id, "open panel");
    host.manager.openPanel(id, L"main");
    for (const DWORD delay : {2000u, 10000u, 60000u}) {
        require(eventually([&] {
            const auto current = host.status(id);
            return current.state == PluginState::recovering && current.restartDelayMs == delay;
        }), "an open panel: not waiting the expected time");
        host.pass(delay);
    }
    require(eventually([&] {
        const auto current = host.status(id);
        return current.state == PluginState::failed && current.restartLimited;
    }), "an open panel does not stop at the limit");
    host.pass(pluginRestartWindowMs);
    require(host.stays(id, PluginState::failed) && host.usage(id).starts == 4, "started past the limit");
}

// One that stops reading is not answering, and is tried again; one that sends more than is taken is not.
void checkQueues(const Setup& setup) {
    const auto root = setup.scratch / L"queues";
    {
        PluginProcess plugin(setup.add(root, "test.recovery.closed", "closed-input"), quick());
        require(plugin.start() && plugin.sendAction(L"go"), "a notification is queued after initialize");
        // A notification has no reply deadline. A single failed write must end the plugin on its own.
        require(plugin.waitForExit(3000) && plugin.errorCode() == PluginError::exited,
            "a closed input was left waiting for the output queue to fill");
    }
    {
        PluginProcess plugin(setup.add(root, "test.recovery.ending", "closed-input"), quick());
        require(plugin.start() && plugin.requestStop() && !plugin.requestStop(), "shutdown is queued once");
        plugin.stop();
        require(plugin.error().empty(), "closing a pipe at shutdown is not a failure");
    }
    {
        PluginProcess plugin(setup.add(root, "test.recovery.one", "deaf"), quick());
        require(plugin.start(), "a plugin that stops reading starts");
        const std::wstring button(1000, L'a');
        int sent = 0;
        while (sent < 1000 && plugin.sendAction(button)) ++sent;
        require(sent < 1000 && plugin.error() == L"the plugin exceeded its output queue budget" &&
            plugin.errorCode() == PluginError::timeout, "one that stops reading is not taken as not answering");
    }
    auto limits = quick();
    limits.queuedLines = 8;
    PluginProcess plugin(setup.add(root, "test.recovery.two", "storm"), limits);
    require(plugin.start(), "a talkative plugin starts");
    require(eventually([&] { return !plugin.error().empty(); }) && plugin.errorCode() == PluginError::capacity,
        "one that sends too much is no longer told apart");
}

void checkFailureLine() {
    require(describePluginFailures(3, L"", false).empty(), "nothing is said before a failure");
    require(describePluginFailures(2, L"the plugin exited", false) ==
        L"異常 2 回 · 直近: プラグインのプログラムが終了しました。", "the count and the last reason");
    require(describePluginFailures(4, L"the plugin exited", true).find(L"3 回まで再開しました") != std::wstring::npos,
        "that it is no longer started again");
    require(describePluginFailures(2, L"the plugin exited", false, true) == L"Failures: 2 · Latest: The plugin exited",
        "the same in English");
}

void checkQuickActions(const Setup& setup) {
    const std::string actions = R"(,"quickActions":[{"id":"crash","label":"Crash"},{"id":"slow","label":"Slow"}])";
    const std::wstring id = L"test.recovery.quick";
    for (const bool onDemand : {false, true}) {
        const auto root = setup.scratch / (onDemand ? L"quick-only" : L"quick");
        setup.add(root, "test.recovery.quick", "quick",
            (onDemand ? std::string() : std::string(R"(,"contributes":["topbar"])")) + actions);
        Host host(root);
        const auto action = [&](std::wstring_view wanted) {
            for (const auto& each : host.manager.quickActions())
                if (each.id == wanted) return each;
            return PluginQuickAction{};
        };
        host.manager.setEnabled({id});
        if (onDemand) require(eventually([&] { return host.status(id).state == PluginState::idle; }), "on demand");
        else host.runs(id, "quick");
        host.manager.runQuickAction(id, L"crash");
        require(eventually([&] { return host.status(id).state == PluginState::recovering; }),
            "a crash during a quick action");
        require(!action(L"crash").enabled && action(L"crash").state == PluginQuickActionState::failed &&
            action(L"crash").message == L"停止しました。まもなく再開します" &&
            action(L"slow").message == L"まもなく再開します", "quick actions say what is coming");
        host.manager.runQuickAction(id, L"slow");
        require(action(L"slow").state == PluginQuickActionState::ready &&
            host.status(id).state == PluginState::recovering, "a use does not cut the wait short");
        host.pass(2000);
        // One that only has quick actions is ready again without a process.
        if (onDemand) require(eventually([&] { return host.status(id).state == PluginState::idle; }) &&
            !host.status(id).pid, "on demand: back without a process");
        else host.runs(id, "quick back");
        require(action(L"slow").enabled && action(L"slow").message.empty(), "usable again");
    }
}

// A program that changed while it waited is not the one the user approved.
void checkApproval(const Setup& setup) {
    const auto root = setup.scratch / L"approval";
    const auto profile = profileDirectory(root, DataProfile::development);
    const std::wstring id = L"test.recovery.one";
    const auto manifest = setup.add(root / L"plugins", "test.recovery.one", "ok");
    require(approvePlugin(profile, manifest, PluginEntryFile(manifest.entry).sha256()), "approved");
    Host host(root / L"plugins", quick(), profile);
    host.manager.setEnabled({id});
    host.runs(id, "approval");
    host.crashWaiting(id, 2000, "approval, unchanged");
    host.comesBack(id, 2000, "approval, unchanged");
    host.crashWaiting(id, 10000, "approval");
    require(eventually([&] { // The ended process may still hold its program for a moment.
        std::ofstream changed(manifest.entry, std::ios::binary | std::ios::app);
        return static_cast<bool>(changed.put('\0').flush());
    }), "program changed");
    const auto starts = host.usage(id).starts;
    host.pass(10000);
    require(eventually([&] { return host.status(id).state == PluginState::failed; }) &&
        host.status(id).code == PluginError::manifest && host.status(id).hold == PluginHold::approval && !host.status(id).pid &&
        host.status(id).error.find(L"再承認") != std::wstring::npos && host.usage(id).starts == starts,
        "a changed program was started again");
    host.pass(pluginRestartWindowMs);
    require(host.stays(id, PluginState::failed), "and stays refused");
}

struct Protections {
    PROCESS_MITIGATION_DEP_POLICY dep{};
    PROCESS_MITIGATION_ASLR_POLICY aslr{};
    PROCESS_MITIGATION_EXTENSION_POINT_DISABLE_POLICY extensions{};
    PROCESS_MITIGATION_IMAGE_LOAD_POLICY images{};
    PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dynamicCode{};
    PROCESS_MITIGATION_BINARY_SIGNATURE_POLICY signature{};
};
// What Windows says about the running process, not what was asked for.
Protections protectionsOf(const PluginProcess& plugin) {
    Protections result;
    const auto read = [&](PROCESS_MITIGATION_POLICY which, void* into, size_t size) {
        require(GetProcessMitigationPolicy(plugin.processHandle(), which, into, size) != FALSE,
            "a mitigation policy could not be read");
    };
    read(ProcessDEPPolicy, &result.dep, sizeof(result.dep));
    read(ProcessASLRPolicy, &result.aslr, sizeof(result.aslr));
    read(ProcessExtensionPointDisablePolicy, &result.extensions, sizeof(result.extensions));
    read(ProcessImageLoadPolicy, &result.images, sizeof(result.images));
    read(ProcessDynamicCodePolicy, &result.dynamicCode, sizeof(result.dynamicCode));
    read(ProcessSignaturePolicy, &result.signature, sizeof(result.signature));
    return result;
}

void checkNetwork(const Setup& setup) {
    constexpr DWORD64 imageBans = PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON |
        PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON;
    require(pluginPathOnNetwork(L"\\\\server\\share\\plugin.exe", DRIVE_NO_ROOT_DIR) &&
        pluginPathOnNetwork(L"\\\\?\\UNC\\server\\share\\plugin.exe", DRIVE_NO_ROOT_DIR) &&
        pluginPathOnNetwork(L"Z:\\plugins\\plugin.exe", DRIVE_REMOTE), "a share is not seen as one");
    require(!pluginPathOnNetwork(L"C:\\plugins\\plugin.exe", DRIVE_FIXED) &&
        !pluginPathOnNetwork(L"E:\\plugin.exe", DRIVE_REMOVABLE) &&
        !pluginPathOnNetwork(L"\\\\?\\C:\\plugins\\plugin.exe", DRIVE_FIXED) &&
        !pluginPathOnNetwork(L"\\\\?\\Volume{0}\\plugin.exe", DRIVE_NO_ROOT_DIR), "a local disk is seen as a share");
    require((pluginMitigations & imageBans) == imageBans &&
        pluginMitigationsFor(pluginMitigations, false) == pluginMitigations &&
        pluginMitigationsFor(pluginMitigations, true) == (pluginMitigations & ~imageBans),
        "more or less than the two bans on images is left out on a share");

    // A real share: this computer's own administrative one, where there is one to be had.
    const auto root = setup.scratch / L"share";
    setup.add(root, "test.recovery.one", "ok");
    auto local = fs::absolute(root / L"test.recovery.one").make_preferred().native();
    const fs::path shared = local.size() > 2 && local[1] == L':' ?
        fs::path(L"\\\\localhost\\" + local.substr(0, 1) + L"$" + local.substr(2)) : fs::path{};
    std::error_code error;
    if (shared.empty() || !fs::exists(shared / L"plugin.json", error)) {
        std::printf("a plugin on a share: skipped, this computer's own share cannot be reached\n");
        return;
    }
    const auto loaded = loadPluginManifest(shared);
    require(loaded.manifest.has_value(), "a manifest on a share");
    PluginProcess plugin(*loaded.manifest, quick());
    const bool started = plugin.start() && plugin.render(L"topbar").has_value();
    require(started && !plugin.mitigationsRefused(),
        "a plugin on a share does not start: " + winrt::to_string(plugin.error()) +
            (plugin.mitigationsRefused() ? " (protections refused)" : ""));
    const auto found = protectionsOf(plugin);
    require(!found.images.NoRemoteImages && !found.images.NoLowMandatoryLabelImages &&
        found.extensions.DisableExtensionPoints, "a plugin on a share: the other protections");
}

// As where the application itself runs inside a job with UI limits, which some launchers and sandboxes do:
// Windows then refuses the plugin's job limits of its own, and it has to run without them rather than not at all.
// This part runs in a copy of this test that was started inside such a job.
void checkInsideUiJob(const Setup& setup) {
    JOBOBJECT_BASIC_UI_RESTRICTIONS outer{};
    require(QueryInformationJobObject(nullptr, JobObjectBasicUIRestrictions, &outer, sizeof(outer), nullptr) &&
        (outer.UIRestrictionsClass & JOB_OBJECT_UILIMIT_HANDLES), "this copy is not inside the job");
    PluginProcess plugin(setup.add(setup.scratch / L"nested", "test.recovery.one", "ok"), quick());
    const bool started = plugin.start() && plugin.render(L"topbar").has_value();
    require(started, "a plugin does not start under a job with UI limits: " + winrt::to_string(plugin.error()));
    require(!plugin.mitigationsRefused() && protectionsOf(plugin).extensions.DisableExtensionPoints,
        "the protections were given up for the UI limits");
    std::printf("under a job with UI limits: %s\n",
        plugin.uiRestrictions() ? "the limits nest here" : "started without them");
}

void startInsideUiJob(const Setup& setup) {
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui{JOB_OBJECT_UILIMIT_HANDLES};
    require(job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) &&
        SetInformationJobObject(job, JobObjectBasicUIRestrictions, &ui, sizeof(ui)), "the outer job");
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> storage(size);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    HANDLE jobs[]{job};
    require(InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size) &&
        UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs, sizeof(jobs),
            nullptr, nullptr), "the outer job's attributes");
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(self) + L"\" \"" + setup.testPlugin.native() + L"\" \"" +
        setup.scratch.native() + L"\" inside-ui-job";
    std::fflush(stdout);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(self, command.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT, nullptr,
            nullptr, &startup.StartupInfo, &child)) {
        // Where this test already runs in a job with UI limits, there cannot be a second one.
        std::printf("under a job with UI limits: skipped (error %lu)\n", GetLastError());
    } else {
        DWORD code = 1;
        require(WaitForSingleObject(child.hProcess, 60000) == WAIT_OBJECT_0 &&
            GetExitCodeProcess(child.hProcess, &code) && code == 0, "inside a job with UI limits");
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    CloseHandle(job);
}

void checkProtections(const Setup& setup) {
    const auto root = setup.scratch / L"protections";
    const auto manifest = setup.add(root, "test.recovery.one", "ok");
    constexpr DWORD limited = JOB_OBJECT_UILIMIT_EXITWINDOWS | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
        JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_DESKTOP;
    {
        PluginProcess plugin(manifest, quick());
        require(plugin.start() && plugin.render(L"topbar").has_value() && !plugin.mitigationsRefused(),
            "a protected plugin runs");
        const auto found = protectionsOf(plugin);
        require(found.dep.Enable, "DEP");
        require(found.aslr.EnableBottomUpRandomization && found.aslr.EnableHighEntropy, "ASLR");
        require(found.extensions.DisableExtensionPoints, "extension point DLLs are allowed");
        require(found.images.NoRemoteImages && found.images.NoLowMandatoryLabelImages,
            "remote or low integrity images are allowed");
        // What was left out on purpose.
        require(!found.images.PreferSystem32Images && !found.aslr.EnableForceRelocateImages &&
            !found.dynamicCode.ProhibitDynamicCode && !found.signature.MicrosoftSignedOnly &&
            !found.signature.StoreSignedOnly, "a protection that stops plugins was asked for");
        // Exactly these: the clipboard, other windows' handles and global atoms stay open.
        require(plugin.uiRestrictions() == limited, "the UI limits of the job");
        const auto resources = plugin.resources();
        require(resources && resources->processes >= 1, "the plugin is in that job");
    }
    {
        // Without them the same program has neither of the two that Windows does not turn on by itself.
        auto none = quick();
        none.mitigations = 0;
        PluginProcess plugin(manifest, none);
        require(plugin.start() && !plugin.mitigationsRefused(), "starts when none are asked for");
        const auto found = protectionsOf(plugin);
        require(!found.extensions.DisableExtensionPoints && !found.images.NoRemoteImages &&
            !found.images.NoLowMandatoryLabelImages, "the check above could not fail");
    }
    // Flags that Windows does not know are refused as a whole, as on an older Windows.
    auto unknown = quick();
    unknown.mitigations = ~0ull;
    {
        PluginProcess plugin(manifest, unknown);
        require(plugin.start() && plugin.render(L"topbar").has_value() && plugin.mitigationsRefused(),
            "a plugin does not start where its protections are refused");
        require(!protectionsOf(plugin).extensions.DisableExtensionPoints && plugin.uiRestrictions() == limited,
            "it runs without them, in the same job");
    }
    setup.add(root, "test.recovery.two", "ok");
    Host host(root, unknown);
    host.manager.setEnabled({L"test.recovery.one", L"test.recovery.two"});
    host.runs(L"test.recovery.one", "refused");
    host.runs(L"test.recovery.two", "refused");
    require(eventually([&] { return host.noted(L"process protections") == 1; }), "it is said");
    host.manager.restart(L"test.recovery.one");
    host.runs(L"test.recovery.one", "refused again");
    Sleep(150);
    require(host.noted(L"process protections") == 1 && !host.noted(L"UI limits"), "and said once");
}
}

int wmain(int argc, wchar_t** argv) {
    require(argc == 3 || argc == 4, "expected: test-plugin scratch-folder");
    winrt::init_apartment();
    const Setup setup{argv[1], argv[2]};
    if (argc == 4) { // Started by startInsideUiJob.
        checkInsideUiJob(setup);
        return 0;
    }
    std::error_code error;
    fs::remove_all(setup.scratch, error);
    fs::create_directories(setup.scratch);
    checkRule();
    checkFailureLine();
    checkSchedule(setup);
    checkUserWins(setup);
    checkNotRepeated(setup);
    checkReasons(setup);
    checkWidgetBack(setup);
    checkOpenPanel(setup);
    checkQueues(setup);
    checkQuickActions(setup);
    checkApproval(setup);
    checkProtections(setup);
    checkNetwork(setup);
    startInsideUiJob(setup);
    return 0;
}
