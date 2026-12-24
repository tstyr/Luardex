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

int standInGuard(const std::wstring& pid, const std::wstring& created) {
    const auto name = L"Local\\DesktopExtension." + pid + L"." + created;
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

int wmain(int argc, wchar_t** argv) {
    std::vector<std::wstring> args(argv + 1, argv + argc);
    const auto profile = dx::takeDataProfile(args);
    try {
        if (profile == dx::DataProfile::development && args.size() == 3 && args[0] == L"--guard")
            return standInGuard(args[1], args[2]);
        if (args.size() == 1 && args[0] == L"--session-end") {
            checkRestoreRetries();
            checkDeferredHide();
            checkSessionEnd();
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
