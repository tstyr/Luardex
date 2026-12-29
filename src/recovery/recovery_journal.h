#pragma once
#include "core/common.h"
#include <functional>
#include <optional>

namespace dx {
// The taskbar recovery journal is the line "DesktopExtension taskbar 1" followed by one
// "window pid created" line per hidden tray. Nothing declared here touches a window.
struct Tray { UINT_PTR window{}; DWORD pid{}; ULONGLONG created{}; };
enum class JournalStatus { missing, unreadable, complete, corrupt };
struct Journal {
    JournalStatus status{JournalStatus::corrupt};
    std::vector<Tray> trays; // Every well-formed record, including those of a corrupt journal.
};
Journal parseJournal(std::string_view bytes);
Journal readJournal(const fs::path& path);

// The window side of a restore, supplied by the caller.
struct TrayWindows {
    std::function<bool(const Tray&)> recorded; // The record still names that Explorer tray.
    std::function<std::vector<HWND>()> current;
    std::function<std::vector<HWND>(const std::vector<HWND>&)> show; // Returns those still hidden.
};
enum class JournalAction { keep, remove, quarantine };
struct JournalRestore { JournalAction action{JournalAction::keep}; bool restored{}, revealed{}; };
JournalRestore restoreJournal(const Journal& journal, bool explicitlyRequested, const TrayWindows& windows);
bool settleJournal(const fs::path& path, JournalAction action);

// Turning taskbar auto-hide on releases its work area. The state that was in force before is kept in a
// separate file, the line "DesktopExtension taskbar-space 1" followed by the value of ABM_GETSTATE, so
// that older builds still read the tray journal unchanged.
struct BarState {
    std::function<std::optional<UINT>()> get; // Empty while there is no taskbar to ask.
    std::function<void(UINT)> set;
};
std::string barStateRecord(UINT previous);
// True when there is nothing left to undo, and the file is gone. False keeps the file for a later attempt.
// On success, changedState records the state applied to undo a valid journal, if one was changed.
bool restoreBarState(const fs::path& path, const BarState& bar, std::optional<UINT>* changedState = nullptr);
// An auto-hidden taskbar that is not slid out shows no more than `sliver` pixels on its monitor.
bool taskbarTucked(RECT taskbar, RECT monitor, LONG sliver);

// The shell as last seen: the process behind the primary taskbar, and every taskbar window in any order.
struct ShellSnapshot {
    DWORD pid{};
    ULONGLONG created{};
    std::vector<UINT_PTR> trays;
};
enum class ShellChange { none, trays, restarted };
// restarted: another Explorer process, which knows none of our app bars. trays: the same process with other
// taskbar windows, for example after a monitor change, so the app bars are still registered. Showing or
// hiding the taskbars reorders them, which is no change at all.
inline ShellChange shellChange(const ShellSnapshot& before, ShellSnapshot now) {
    if (!now.pid) return ShellChange::none; // No primary taskbar to compare with yet.
    if (before.pid != now.pid || before.created != now.created) return ShellChange::restarted;
    auto old = before.trays;
    std::sort(old.begin(), old.end());
    std::sort(now.trays.begin(), now.trays.end());
    return old == now.trays ? ShellChange::none : ShellChange::trays;
}
}
