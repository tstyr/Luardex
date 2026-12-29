#include "recovery/recovery_journal.h"
#include <charconv>
#include <shellapi.h>

namespace dx {
namespace {
constexpr size_t journalLimit = 64 * 1024; // Far beyond one line per tray.
constexpr std::string_view journalHeader = "DesktopExtension taskbar 1";
constexpr std::string_view barStateHeader = "DesktopExtension taskbar-space 1";
constexpr std::string_view blanks = " \t";

// The writer never records a zero.
template<class Value> bool field(std::string_view& line, Value& value) {
    line.remove_prefix(std::min(line.find_first_not_of(blanks), line.size()));
    const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), value);
    if (error != std::errc{} || !value) return false;
    line.remove_prefix(static_cast<size_t>(end - line.data()));
    return line.empty() || blanks.find(line.front()) != std::string_view::npos;
}
bool record(std::string_view line, Tray& tray) {
    return field(line, tray.window) && field(line, tray.pid) && field(line, tray.created)
        && line.find_first_not_of(blanks) == std::string_view::npos;
}
void addOnce(std::vector<HWND>& windows, HWND window) {
    if (std::find(windows.begin(), windows.end(), window) == windows.end()) windows.push_back(window);
}
}
Journal parseJournal(std::string_view bytes) {
    Journal journal;
    if (bytes.size() > journalLimit) return journal;
    bool header = false, intact = true;
    while (!bytes.empty()) {
        const auto end = bytes.find('\n');
        const bool terminated = end != std::string_view::npos;
        auto line = bytes.substr(0, end);
        bytes.remove_prefix(terminated ? end + 1 : bytes.size());
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (!header) {
            if (line != journalHeader) return journal;
            header = true;
        } else if (line.find_first_not_of(blanks) != std::string_view::npos) {
            // A record cut inside its last number still reads as one, so the newline is required.
            Tray tray;
            if (terminated && record(line, tray)) journal.trays.push_back(tray);
            else intact = false;
        }
    }
    // The app never writes a journal without records.
    if (intact && !journal.trays.empty()) journal.status = JournalStatus::complete;
    return journal;
}
Journal readJournal(const fs::path& path) {
    // Not a stream: a failed read must stay distinct from the end of the file.
    std::string bytes(journalLimit + 1, '\0');
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        const bool absent = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
        return {absent ? JournalStatus::missing : JournalStatus::unreadable, {}};
    }
    size_t size = 0;
    DWORD count = 0;
    BOOL ok = TRUE;
    do {
        ok = ReadFile(file, bytes.data() + size, static_cast<DWORD>(bytes.size() - size), &count, nullptr);
        if (ok) size += count;
    } while (ok && count && size < bytes.size());
    CloseHandle(file);
    if (!ok) return {JournalStatus::unreadable, {}};
    bytes.resize(size);
    return parseJournal(bytes);
}
JournalRestore restoreJournal(const Journal& journal, bool explicitlyRequested, const TrayWindows& windows) {
    const bool corrupt = journal.status == JournalStatus::corrupt;
    // A corrupt journal cannot say what was hidden, so it asks for every current tray as well.
    const bool everyTray = explicitlyRequested || corrupt;
    std::vector<HWND> recorded, current;
    for (const auto& tray : journal.trays)
        if (windows.recorded(tray)) addOnce(recorded, reinterpret_cast<HWND>(tray.window));
    if (everyTray) current = windows.current();
    auto targets = recorded;
    for (HWND window : current) addOnce(targets, window);
    const auto hidden = targets.empty() ? std::vector<HWND>{} : windows.show(targets);
    const auto shown = [&](const std::vector<HWND>& list) {
        return std::find_first_of(list.begin(), list.end(), hidden.begin(), hidden.end()) == list.end();
    };
    const bool recordsShown = shown(recorded);
    JournalRestore result;
    result.revealed = !current.empty() && shown(current);
    result.restored = journal.status != JournalStatus::unreadable && recordsShown && (!everyTray || result.revealed);
    if (journal.status == JournalStatus::complete && recordsShown) result.action = JournalAction::remove;
    if (corrupt && result.restored) result.action = JournalAction::quarantine;
    return result;
}
bool taskbarTucked(RECT taskbar, RECT monitor, LONG sliver) {
    const LONG shownWidth = std::min(taskbar.right, monitor.right) - std::max(taskbar.left, monitor.left);
    const LONG shownHeight = std::min(taskbar.bottom, monitor.bottom) - std::max(taskbar.top, monitor.top);
    return std::min(shownWidth, shownHeight) <= sliver;
}
std::string barStateRecord(UINT previous) {
    return std::string(barStateHeader) + "\n" + std::to_string(previous) + "\n";
}
bool restoreBarState(const fs::path& path, const BarState& bar, std::optional<UINT>* changedState) {
    if (changedState) changedState->reset();
    char bytes[128]{};
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    DWORD size = 0;
    const BOOL ok = ReadFile(file, bytes, sizeof(bytes), &size, nullptr);
    CloseHandle(file);
    if (!ok) return false;
    const auto current = bar.get();
    if (!current) return false; // Without a taskbar nothing can be verified.
    std::string_view text(bytes, size);
    UINT previous{};
    bool recorded = text.starts_with(barStateHeader);
    if (recorded) {
        text.remove_prefix(barStateHeader.size());
        if (text.starts_with("\r")) text.remove_prefix(1);
        recorded = text.starts_with("\n");
        if (recorded) {
            text.remove_prefix(1);
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), previous);
            // ABM_GETSTATE knows two bits, auto-hide and always on top. The newline shows the value is whole.
            recorded = error == std::errc{} && end != text.data() + text.size() && (*end == '\n' || *end == '\r') &&
                previous <= 3;
        }
    }
    // The file only exists after auto-hide was turned on by the app, so turning it off is the way back.
    const UINT target = recorded ? previous : *current & ~static_cast<UINT>(ABS_AUTOHIDE);
    if (*current != target) {
        bar.set(target);
        if (bar.get() != std::optional<UINT>(target)) return false;
    }
    if (!DeleteFileW(path.c_str())) return false;
    if (changedState && recorded && *current != target) *changedState = target;
    return true;
}
bool settleJournal(const fs::path& path, JournalAction action) {
    if (action == JournalAction::keep) return true;
    if (action == JournalAction::remove) return DeleteFileW(path.c_str()) != FALSE;
    // Renamed rather than deleted, so the damaged bytes stay available.
    auto aside = path; aside += L".invalid-" + std::to_wstring(ticks());
    return MoveFileExW(path.c_str(), aside.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
}
}
