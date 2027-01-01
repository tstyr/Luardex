#pragma once
#include "core/common.h"
#include "recovery/recovery_journal.h"
#include "recovery/taskbar_transaction.h"

namespace dx {
class Recovery {
public:
    bool start();
    bool hideTaskbar();
    // Turns taskbar auto-hide on so that a hidden taskbar holds no work area. restoreTaskbar() undoes it,
    // also from the guard. It shows the taskbar for a moment, so hideTaskbar() comes after it.
    bool releaseTaskbarSpace();
    // With auto-hide on, Explorer shows a hidden taskbar again, tucked against the screen edge. This hides
    // the recorded trays once more, and records one that was out of sight at the moment of the hide before it hides
    // that as well. A taskbar that has slid out is in use and is left alone.
    // slidOutToo: also visible secondary trays, which Explorer shows whole right after the primary one is hidden.
    // counted: a record that cannot be written uses up one of the tries. Not in the quick checks after the hide, which
    // end by themselves and would use up all of them within about a second. False: one could not be recorded or hidden
    // now, and another try is worth it.
    bool hideTuckedTaskbar(bool slidOutToo=false, bool counted=true);
    void heartbeat() const;
    bool healthy() const;
    void stop();
    ~Recovery();
private:
    HANDLE guard_{}, pulse_{};
    unsigned additionsLeft_{}; // A record that cannot be written is not tried on every tick for ever.
};
// lockWait is raised only by callers without UI that can afford to wait for another restore.
// requireSpace=false: an auto-hide state that cannot be restored yet, for example before Explorer is up,
// is kept for later and does not count as a failure.
struct TaskbarResult { bool shown{}, space{}; std::optional<UINT> previousSpace{}; };
TaskbarResult restoreTaskbarResult(bool explicitlyRequested=false, DWORD lockWait=1500);
bool restoreTaskbar(bool explicitlyRequested=false, DWORD lockWait=1500, bool requireSpace=true);
// The UI does not wait for the journal lock or poll Explorer in a sleep loop.
TaskbarResult tryRestoreTaskbar(bool explicitlyRequested);
// Records the recently restored value for the existing retry loop after Explorer is replaced. False when another
// restore holds the journal or the record could not be written; RestoredSpace asks again.
bool recheckTaskbarSpace(UINT previous);
// restoreMessage wParam values between --restore-windows and a running Luardex bar.
inline constexpr WPARAM restoreRequest = 0, restoreSpaceHandoff = 1;
// Handles restoreMessage on the bar window: remembers a space state handed off by --restore-windows
// (which already deleted taskbar-space.state) before requesting an explicit taskbar restore.
inline void receiveRestoreMessage(WPARAM w, LPARAM l, ULONGLONG now, RestoredSpace& restoredSpace, auto&& show) {
    if (w == restoreSpaceHandoff && (l == 0 || l == ABS_ALWAYSONTOP))
        restoredSpace.remember(static_cast<UINT>(l), now);
    show(true);
}
struct TaskbarRestore {
    enum class Status { none, visibility, space, visibilityStopped, spaceStopped };
    // The first attempt, one shortly after it, then one per tick.
    static constexpr unsigned limit = 6;
    unsigned remaining{};
    bool pending{}, explicitShow{}, waitingForSpace{};
    bool hideAfter{}; // Hiding was asked for meanwhile and runs once the restore is confirmed.
    void begin(bool requested) {
        explicitShow = requested || (pending && explicitShow);
        remaining = limit;
        pending = true;
        waitingForSpace = false;
    }
    void attempt(bool& hidden, auto&& restore) {
        if (!remaining) return;
        --remaining;
        const auto result = restore(explicitShow);
        if (!result.shown) return;
        hidden = false;
        waitingForSpace = !result.space;
        if (result.space) {
            pending = false;
            remaining = 0;
        }
    }
    // Returns true if the attempts had run out and start again, so that the hide is not lost.
    bool deferHide() {
        hideAfter = true;
        if (remaining) return false;
        begin(false);
        return true;
    }
    bool takeHide() {
        const bool wanted = hideAfter;
        hideAfter = false;
        return wanted;
    }
    // Another path confirmed both the taskbar and its work area.
    void finish() {
        pending = waitingForSpace = false;
        remaining = 0;
    }
    // The show is asynchronous, so the first attempt says nothing about a failure yet.
    Status status() const {
        if (!pending || remaining + 1 >= limit) return Status::none;
        if (waitingForSpace) return remaining ? Status::space : Status::spaceStopped;
        return remaining ? Status::visibility : Status::visibilityStopped;
    }
};
// Whether a taskbar shown for the notification area is hidden again afterwards. A restore that this app
// started by itself still counts as hidden; one that the user asked for does not.
constexpr bool hideAfterPeek(bool shellHidden, bool showRequested, bool hideDeferred) {
    return hideDeferred || (shellHidden && !showRequested);
}
// WM_QUERYENDSESSION. The end may still be cancelled, and a failed restore can still have shown a tray,
// so the result of restore() does not count: a hidden taskbar is no longer treated as hidden and is
// recorded for hiding again. A repeated query keeps the record.
constexpr void querySessionEnd(bool& shellHidden, bool& sessionRehide, auto&& restore) {
    restore();
    sessionRehide = sessionRehide || shellHidden;
    shellHidden = false;
}
// Cancelled session end. restore() runs again before hide(): a failed restore leaves the journal, which
// refuses a new hide. A show request (temporaryTray) or a new hide since the query takes precedence.
constexpr void cancelSessionEnd(bool shellHidden, bool& sessionRehide, bool temporaryTray, auto&& restore, auto&& hide) {
    const bool rehide = sessionRehide && !shellHidden && !temporaryTray;
    sessionRehide = false;
    if (!rehide) return;
    restore();
    hide();
}
// The guard exited. Windows may end it while a session end is pending; with nothing hidden then, only
// restore() runs. show() also records a show request, which would keep a cancel from hiding the tray.
constexpr void guardExited(bool shellHidden, bool sessionRehide, auto&& restore, auto&& show) {
    if (sessionRehide && !shellHidden) restore();
    else show();
}
// WM_ENDSESSION. With the session, Windows ends the process itself. The Restart Manager sends the same messages
// for an installer that needs our files, and then waits for the process to leave on its own.
constexpr bool leaveAfterSessionEnd(bool ending, LPARAM reason) {
    return ending && (reason & ENDSESSION_CLOSEAPP) && !(reason & ENDSESSION_LOGOFF);
}
// How long the guard goes on after a restore that failed. Explorer may be starting again at that moment and
// answers after several seconds. Once another Luardex runs, the restore is up to that one: it does so before
// it hides anything, and a late restore from here would show a taskbar that it has hidden.
constexpr ULONGLONG guardPatience = 15000;
constexpr bool guardRetries(int failures, ULONGLONG waited, bool successor) {
    return failures < 3 || (waited < guardPatience && !successor);
}
// launch: the number of this guard among those the process started. instanceMutex: held by a running Luardex.
int runGuard(DWORD pid, ULONGLONG created, unsigned launch, const wchar_t* instanceMutex);
bool taskbarVisible();
ShellSnapshot shellSnapshot();
}
