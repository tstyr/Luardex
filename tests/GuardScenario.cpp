#include "recovery/recovery.h"
#include "core/data_profile.h"

#include <cstdio>
#include <stdexcept>

// Recovery::start() launches this executable again as the guard. The stand-in only answers
// the ready/pulse protocol: nothing here reads the journal or touches a taskbar.

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::wstring launchesName(const std::wstring& pid) { return L"Local\\DesktopExtension.GuardScenario." + pid; }

std::wstring slowName(const std::wstring& pid) { return L"Local\\DesktopExtension.GuardScenario.Slow." + pid; }

int standInGuard(const std::wstring& pid, const std::wstring& created, const std::wstring& launch) {
    const auto name = L"Local\\DesktopExtension." + pid + L"." + created + L"." + launch;
    // Taken once: only the next guard is slow. It answers after start() has given up on it.
    HANDLE slow = OpenSemaphoreW(SYNCHRONIZE, FALSE, slowName(pid).c_str());
    const bool late = slow && WaitForSingleObject(slow, 0) == WAIT_OBJECT_0;
    if (slow) CloseHandle(slow);
    if (late) Sleep(2500);
    HANDLE owner = OpenProcess(SYNCHRONIZE, FALSE, std::stoul(pid));
    HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, (name + L".ready").c_str());
    HANDLE pulse = OpenEventW(SYNCHRONIZE, FALSE, (name + L".pulse").c_str());
    HANDLE launches = OpenSemaphoreW(SEMAPHORE_MODIFY_STATE, FALSE, launchesName(pid).c_str());
    if (!owner || !ready || !pulse || !launches || !ReleaseSemaphore(launches, 1, nullptr) || !SetEvent(ready)) return 2;
    HANDLE wait[]{owner, pulse};
    WaitForMultipleObjects(2, wait, FALSE, 10000); // Exit on the first heartbeat. Process exit closes the handles.
    return 0;
}

void checkGuardRestart() {
    HANDLE launches = CreateSemaphoreW(nullptr, 0, 8, launchesName(std::to_wstring(GetCurrentProcessId())).c_str());
    require(launches != nullptr, "could not create the launch counter");
    const auto launched = [&] {
        int count = 0;
        while (WaitForSingleObject(launches, 0) == WAIT_OBJECT_0) ++count;
        return count;
    };
    dx::Recovery recovery;
    require(recovery.start() && recovery.healthy() && launched() == 1, "guard did not start");
    require(recovery.start() && launched() == 0, "a running guard was not reused");
    recovery.heartbeat();
    for (int i = 0; i < 200 && recovery.healthy(); ++i) Sleep(25);
    require(!recovery.healthy(), "guard did not exit");
    require(recovery.start() && recovery.healthy() && launched() == 1, "an exited guard was not replaced");
    recovery.heartbeat();
    recovery.stop();
    require(!recovery.healthy(), "stopped guard still reported healthy");

    HANDLE slow = CreateSemaphoreW(nullptr, 1, 1, slowName(std::to_wstring(GetCurrentProcessId())).c_str());
    require(slow != nullptr, "could not create the slow start");
    require(!recovery.start() && !recovery.healthy(), "a guard that is not ready in time was relied on");
    require(recovery.start() && recovery.healthy() && launched() == 1, "the guard after a slow one did not start");
    Sleep(2000); // Past the moment at which the slow one would answer.
    require(launched() == 0, "a guard that start() gave up on still answered");
    require(recovery.healthy(), "the late guard disturbed the one in use");
    recovery.heartbeat();
    recovery.stop();
    CloseHandle(slow);
    CloseHandle(launches);
}

void checkRestoreRetries() {
    dx::TaskbarRestore state;
    bool hidden = true;
    int calls = 0;
    const auto delayed = [&](bool requested) {
        require(requested, "explicit recovery was lost");
        ++calls;
        if (calls == 1) return dx::TaskbarResult{}; // lock busy
        if (calls == 2) return dx::TaskbarResult{false, true}; // asynchronous show still queued
        return dx::TaskbarResult{true, calls >= 4};
    };
    state.begin(true);
    state.attempt(hidden, delayed);
    require(hidden && state.pending && !state.waitingForSpace, "a busy lock counted as a show");
    state.begin(false); // Explorer reconnected
    state.attempt(hidden, delayed);
    require(hidden && state.pending && !state.waitingForSpace, "a delayed show counted as visible");
    state.attempt(hidden, delayed);
    require(!hidden && state.pending && state.waitingForSpace, "partial restore allowed a new hide");
    state.attempt(hidden, delayed);
    require(!hidden && !state.pending && !state.waitingForSpace, "successful retry did not finish");
    state.attempt(hidden, delayed);
    require(calls == 4, "a completed restore was repeated");

    hidden = true;
    calls = 0;
    state.begin(false);
    for (unsigned i = 0; i < 20; ++i) state.attempt(hidden, [&](bool requested) {
        require(!requested, "a past explicit request carried over");
        ++calls;
        return dx::TaskbarResult{};
    });
    require(calls == dx::TaskbarRestore::limit && state.pending && hidden && !state.remaining, "unbounded retry or lost failure");
    state.begin(true);
    state.attempt(hidden, [](bool requested) { return dx::TaskbarResult{requested, true}; });
    require(!state.pending && !hidden, "manual retry did not resume recovery");
}

void checkDeferredHide() {
    using Status = dx::TaskbarRestore::Status;
    const auto unseen = [](bool) { return dx::TaskbarResult{false, true}; };
    const auto partial = [](bool) { return dx::TaskbarResult{true, false}; };
    const auto complete = [](bool) { return dx::TaskbarResult{true, true}; };

    // A hide during the restore waits for the confirmation and then runs once.
    dx::TaskbarRestore state;
    bool hidden = true;
    state.begin(true);
    state.attempt(hidden, unseen);
    require(state.status() == Status::none, "the first asynchronous show was reported as a failure");
    require(!state.deferHide() && state.pending, "a deferred hide restarted a running restore");
    state.attempt(hidden, partial);
    require(state.pending && state.hideAfter && state.status() == Status::space, "a partial restore ended the wait");
    state.begin(false); // Explorer reconnected
    require(state.hideAfter, "a reconnect dropped the deferred hide");
    state.attempt(hidden, complete);
    require(!state.pending && state.takeHide() && !state.takeHide(), "the deferred hide did not run exactly once");

    // After the last attempt a hide starts the restore again instead of being ignored.
    hidden = true;
    state.begin(false);
    while (state.remaining) state.attempt(hidden, unseen);
    require(state.status() == Status::visibilityStopped, "a stopped restore was not reported");
    require(state.deferHide() && state.remaining == dx::TaskbarRestore::limit, "a hide after the limit was lost");

    // A restore confirmed elsewhere no longer blocks hiding.
    while (state.remaining) state.attempt(hidden, partial);
    require(state.status() == Status::spaceStopped, "a missing work area was not reported");
    state.finish();
    require(!state.pending && !state.remaining && state.status() == Status::none, "a confirmed restore stayed pending");

    require(dx::hideAfterPeek(true, false, false), "a peek during an automatic restore kept the taskbar");
    require(dx::hideAfterPeek(false, false, true), "a peek dropped a deferred hide");
    require(!dx::hideAfterPeek(true, true, false), "a peek hid a taskbar the user asked for");
    require(!dx::hideAfterPeek(false, false, false), "a peek hid a taskbar that was visible anyway");
}

void checkSessionEnd() {
    // Fakes for restoreTaskbar() and taskbar(true): a failed restore leaves the journal, which refuses a hide.
    bool journal = false, restoreFails = false;
    int restores = 0, hides = 0;
    const auto restore = [&] {
        ++restores;
        if (!restoreFails) journal = false;
        return !restoreFails;
    };
    const auto hide = [&] { if (!journal) ++hides; };

    bool hidden = true, pending = false;
    journal = restoreFails = true;
    dx::querySessionEnd(hidden, pending, restore);
    require(restores == 1 && !hidden && pending, "a failed restore at query time was not recorded for hiding again");
    dx::querySessionEnd(hidden, pending, restore);
    require(pending, "a repeated query dropped the pending hide");
    restoreFails = false;
    dx::cancelSessionEnd(hidden, pending, false, restore, hide);
    require(hides == 1 && !pending, "a cancelled session end did not restore and then hide again");
    dx::cancelSessionEnd(hidden, pending, false, restore, hide);
    require(hides == 1, "a cancelled session end hid twice");

    restores = hides = 0;
    pending = true;
    dx::cancelSessionEnd(false, pending, true, restore, hide);
    require(!restores && !hides && !pending, "a show request did not suppress the hide");
    pending = true;
    dx::cancelSessionEnd(true, pending, false, restore, hide);
    require(!restores && !hides && !pending, "a new hide was restored and hidden again");

    dx::querySessionEnd(hidden, pending, restore);
    dx::cancelSessionEnd(hidden, pending, false, restore, hide);
    require(!hides, "a shown taskbar was hidden after a cancel");

    // Windows may end the guard while the session end is still pending, and the periodic check can notice
    // that before the cancel arrives. show() stands in for App::taskbar(false).
    bool temporaryTray = false;
    const auto show = [&] { temporaryTray = true; restore(); hidden = false; };
    const auto guardExited = [&] { dx::guardExited(hidden, pending, restore, show); };

    hidden = true; pending = false; restores = hides = 0;
    journal = restoreFails = true;
    dx::querySessionEnd(hidden, pending, restore);
    restoreFails = false;
    guardExited();
    require(restores == 2 && !journal, "an exited guard did not retry the restore");
    dx::cancelSessionEnd(hidden, pending, temporaryTray, restore, hide);
    require(hides == 1, "a guard that exited during a cancelled session end left the taskbar shown");

    hidden = true; pending = false; temporaryTray = false;
    guardExited();
    require(temporaryTray && !hidden, "an exited guard did not show the tray");
    temporaryTray = false;
    guardExited();
    require(temporaryTray, "an exited guard with nothing hidden did not record the shown tray");
    // An installer that needs our files asks through the Restart Manager and waits for the process to leave.
    require(dx::leaveAfterSessionEnd(true, ENDSESSION_CLOSEAPP), "a request to leave the files was ignored");
    require(!dx::leaveAfterSessionEnd(false, ENDSESSION_CLOSEAPP), "a withdrawn request closed the app");
    require(!dx::leaveAfterSessionEnd(true, 0), "a shutdown is ended by Windows");
    require(!dx::leaveAfterSessionEnd(true, static_cast<LPARAM>(ENDSESSION_LOGOFF | ENDSESSION_CLOSEAPP)), "a sign-out is ended by Windows");

    // The guard waits for an Explorer that starts again, but not beside the next Luardex.
    require(dx::guardRetries(1, 0, true) && dx::guardRetries(2, 60000, true), "the first attempts depend on nothing");
    require(dx::guardRetries(3, 800, false) && dx::guardRetries(40, dx::guardPatience - 1, false), "the guard gave up during an Explorer restart");
    require(!dx::guardRetries(3, 800, true), "the guard went on beside the next instance");
    require(!dx::guardRetries(40, dx::guardPatience, false), "the guard never gave up");
    // Hidden again while the query is still unanswered: nothing would guard that tray.
    hidden = true; pending = true; temporaryTray = false;
    guardExited();
    require(temporaryTray && !hidden, "an exited guard left a tray hidden during a pending session end");
}
}

void checkRestoreMessageHandoff() {
    // Signature/link check only; do not invoke against the live desktop taskbar.
    dx::TaskbarResult (*restoreResultFn)(bool, DWORD) = &dx::restoreTaskbarResult;
    require(restoreResultFn != nullptr, "restoreTaskbarResult missing");

    struct SimulatedShell {
        bool spaceRecordPresent{true};
        UINT savedPrevious{};
        UINT barState{};
        bool lockBusy{};
        bool hidden{true};
        bool temporaryTray{};
        dx::TaskbarRestore trayRestore;
        dx::RestoredSpace restoredSpace;

        explicit SimulatedShell(UINT previous)
            : savedPrevious(previous), barState(previous | ABS_AUTOHIDE) {}

        dx::TaskbarResult restoreOnce() {
            if (lockBusy) return {};
            std::optional<UINT> previous;
            if (spaceRecordPresent) {
                barState = savedPrevious;
                spaceRecordPresent = false;
                previous = savedPrevious;
            }
            return {true, true, previous};
        }

        void appShow(bool explicitlyRequested, ULONGLONG now) {
            temporaryTray = true;
            trayRestore.hideAfter = false;
            trayRestore.begin(explicitlyRequested);
            trayRestore.attempt(hidden, [&](bool requested) {
                const auto restored = restoreOnce();
                if (requested && restored.previousSpace)
                    restoredSpace.remember(*restored.previousSpace, now);
                return restored;
            });
        }

        void appMessage(WPARAM w, LPARAM l, ULONGLONG now) {
            dx::receiveRestoreMessage(w, l, now, restoredSpace, [&](bool explicitlyRequested) {
                appShow(explicitlyRequested, now);
            });
        }

        void restartExplorerAndRecover(ULONGLONG now) {
            // Explorer restarts before flushing StuckRects3, reverting auto-hide to on.
            barState = savedPrevious | ABS_AUTOHIDE;
            restoredSpace.explorerRestarted(now);
            const auto check = restoredSpace.check(now, [&](unsigned previous) {
                if (!(barState & ABS_AUTOHIDE)) return true;
                savedPrevious = previous;
                spaceRecordPresent = true;
                return true;
            });
            if (check == dx::RestoredSpace::Check::settled) {
                trayRestore.begin(false);
                trayRestore.attempt(hidden, [&](bool) { return restoreOnce(); });
            }
        }
    };

    for (const UINT previous : {0u, static_cast<UINT>(ABS_ALWAYSONTOP)}) {
        // 1. App remembers first before --restore-windows runs its restore.
        {
            SimulatedShell shell(previous);
            shell.appMessage(dx::restoreRequest, 0, 1000);
            require(!shell.spaceRecordPresent && shell.barState == previous, "app did not restore space first");
            const auto cli = shell.restoreOnce();
            require(cli.shown && cli.space && !cli.previousSpace, "cli saw a deleted space record");
            shell.restartExplorerAndRecover(1500);
            require(shell.barState == previous && !shell.spaceRecordPresent,
                "app-first restore lost auto-hide state after Explorer restart");
            shell.restartExplorerAndRecover(3000);
            require(shell.barState == previous && !shell.spaceRecordPresent,
                "app-first restore lost auto-hide state after second Explorer restart");
        }

        // 2. CLI restores and deletes taskbar-space.state before the app handles restoreMessage, then hands off w=1.
        {
            SimulatedShell shell(previous);
            const auto cli = shell.restoreOnce();
            require(cli.shown && cli.space && cli.previousSpace == previous, "cli did not report restored previousSpace");
            require(!shell.spaceRecordPresent && shell.barState == previous, "cli did not clear space record");
            shell.appMessage(dx::restoreRequest, 0, 1000);
            shell.appMessage(dx::restoreSpaceHandoff, static_cast<LPARAM>(*cli.previousSpace), 1010);
            shell.restartExplorerAndRecover(1500);
            require(shell.barState == previous && !shell.spaceRecordPresent,
                "cli-first handoff lost auto-hide state after Explorer restart");
        }

        // 3. Initial w=0 hits a busy journal lock while CLI restores, then w=1 hands off previousSpace.
        {
            SimulatedShell shell(previous);
            shell.lockBusy = true;
            shell.appMessage(dx::restoreRequest, 0, 1000);
            require(shell.hidden && shell.trayRestore.pending && shell.spaceRecordPresent,
                "busy lock did not defer app restore");
            shell.lockBusy = false;
            const auto cli = shell.restoreOnce();
            require(cli.shown && cli.space && cli.previousSpace == previous, "cli did not restore after lock released");
            shell.appMessage(dx::restoreSpaceHandoff, static_cast<LPARAM>(*cli.previousSpace), 1020);
            require(!shell.hidden && !shell.trayRestore.pending && shell.temporaryTray,
                "handoff message did not complete deferred restore");
            shell.restartExplorerAndRecover(1520);
            require(shell.barState == previous && !shell.spaceRecordPresent,
                "busy-lock handoff lost auto-hide state after Explorer restart");
        }
    }

    // 4. Invalid handoff values and non-handoff wParam are ignored, while show(true) still runs.
    for (const auto& [w, l] : std::vector<std::pair<WPARAM, LPARAM>>{
             {dx::restoreSpaceHandoff, ABS_AUTOHIDE},
             {dx::restoreSpaceHandoff, ABS_AUTOHIDE | ABS_ALWAYSONTOP},
             {dx::restoreSpaceHandoff, -1},
             {dx::restoreRequest, ABS_ALWAYSONTOP}}) {
        dx::RestoredSpace space;
        bool shown = false, explicitlyRequested = false;
        unsigned rechecked = 0;
        dx::receiveRestoreMessage(w, l, 1000, space, [&](bool requested) {
            shown = true;
            explicitlyRequested = requested;
        });
        require(shown && explicitlyRequested, "restoreMessage did not request an explicit show");
        space.explorerRestarted(1500);
        const auto check = space.check(1500, [&](unsigned) { ++rechecked; return true; });
        require(check == dx::RestoredSpace::Check::idle && rechecked == 0,
            "invalid restoreMessage state was remembered");
    }

    // 5. A newer previousSpace restored during show(true) supersedes an older handed-off value.
    {
        dx::RestoredSpace space;
        unsigned recheckedValue = 99;
        dx::receiveRestoreMessage(dx::restoreSpaceHandoff, 0, 1000, space, [&](bool explicitlyRequested) {
            require(explicitlyRequested, "handoff did not call show(true)");
            space.remember(ABS_ALWAYSONTOP, 1000);
        });
        space.explorerRestarted(1500);
        const auto check = space.check(1500, [&](unsigned previous) {
            recheckedValue = previous;
            return true;
        });
        require(check == dx::RestoredSpace::Check::settled && recheckedValue == ABS_ALWAYSONTOP,
            "newer restored state did not supersede handed-off value");
    }
}

int wmain(int argc, wchar_t** argv) {
    std::vector<std::wstring> args(argv + 1, argv + argc);
    const auto profile = dx::takeDataProfile(args);
    try {
        if (profile == dx::DataProfile::development && args.size() == 4 && args[0] == L"--guard")
            return standInGuard(args[1], args[2], args[3]);
        if (args.size() == 1 && args[0] == L"--session-end") {
            checkRestoreRetries();
            checkDeferredHide();
            checkSessionEnd();
            checkRestoreMessageHandoff();
            return 0;
        }
        // An explicit switch keeps an unexpected guard command line from starting the test again.
        if (args.size() != 1 || args[0] != L"--restart") {
            std::fputs("Usage: GuardScenario --restart | --session-end\n", stderr);
            return 2;
        }
        dx::setDataProfile(dx::DataProfile::development);
        checkGuardRestart();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "GuardScenario: %s\n", error.what());
        return 1;
    }
    return 0;
}
