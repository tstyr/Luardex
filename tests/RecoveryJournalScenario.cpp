#include "recovery/recovery_journal.h"
#include "recovery/taskbar_transaction.h"

#include <cstdio>
#include <fstream>
#include <iterator>

// Trays are plain numbers here. This scenario never enumerates, shows or hides a window.
namespace {
using namespace dx;
using Status = JournalStatus;
using Action = JournalAction;

int failures = 0;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        ++failures;
    }
}

const std::string header = "DesktopExtension taskbar 1\n";

HWND handle(UINT_PTR value) { return reinterpret_cast<HWND>(value); }

struct Desktop {
    std::vector<HWND> recorded, current, stuck;
    std::vector<std::vector<HWND>> shows;
    int enumerations = 0;
    TrayWindows windows() {
        return {
            [this](const Tray& tray) { return std::find(recorded.begin(), recorded.end(), handle(tray.window)) != recorded.end(); },
            [this] { ++enumerations; return current; },
            [this](const std::vector<HWND>& targets) {
                shows.push_back(targets);
                std::vector<HWND> hidden;
                for (HWND window : targets)
                    if (std::find(stuck.begin(), stuck.end(), window) != stuck.end()) hidden.push_back(window);
                return hidden;
            }};
    }
    bool requested(UINT_PTR value) const {
        return std::any_of(shows.begin(), shows.end(), [&](const std::vector<HWND>& targets) {
            return std::find(targets.begin(), targets.end(), handle(value)) != targets.end();
        });
    }
};

void expectCorrupt(std::string_view bytes, size_t records, const char* message) {
    const auto journal = parseJournal(bytes);
    require(journal.status == Status::corrupt && journal.trays.size() == records, message);
}

void checkParsing() {
    auto journal = parseJournal(header + "65538 1234 133700000000000000\n131074 1234 133700000000000001\n");
    require(journal.status == Status::complete && journal.trays.size() == 2, "a journal written by the app was rejected");
    require(journal.trays.size() == 2 && journal.trays[0].window == 65538 && journal.trays[0].pid == 1234 &&
        journal.trays[0].created == 133700000000000000ULL && journal.trays[1].window == 131074, "record fields changed");
    journal = parseJournal("DesktopExtension taskbar 1\r\n1 2 3\r\n\r\n");
    require(journal.status == Status::complete && journal.trays.size() == 1, "CRLF or a trailing blank line was rejected");
    journal = parseJournal(header + "18446744073709551615 4294967295 18446744073709551615\n");
    require(journal.status == Status::complete && journal.trays.size() == 1, "the largest field values were rejected");
    journal = parseJournal(header + "1 2 3\n1 2 3\n");
    require(journal.status == Status::complete && journal.trays.size() == 2, "a repeated record is still understood");

    expectCorrupt("", 0, "an empty file must be corrupt");
    expectCorrupt(std::string(64, '\0'), 0, "a zero-filled file must be corrupt");
    expectCorrupt("garbage\n1 2 3\n", 0, "a bad header must be corrupt");
    expectCorrupt("DesktopExtension taskbar 2\n1 2 3\n", 0, "another format version must not be applied");
    expectCorrupt("DesktopExtension taskbar 1x\n1 2 3\n", 0, "text after the header must be corrupt");
    expectCorrupt(header, 0, "a journal without records is never written by the app");
    expectCorrupt("DesktopExtension taskbar 1", 0, "a bare header must be corrupt");
    expectCorrupt(header + "1 2 3\n4 5", 1, "a record cut between fields must be corrupt");
    expectCorrupt(header + "1 2 3\n4 5 6", 1, "a record cut inside the last number must be corrupt");
    expectCorrupt(header + "1 2\n4 5 6\n", 1, "a short record must not borrow from the next line");
    expectCorrupt(header + "xx\n", 0, "a non-numeric line must be corrupt");
    expectCorrupt(header + "1 two 3\n", 0, "a non-numeric field must be corrupt");
    expectCorrupt(header + "0x10 2 3\n", 0, "a hexadecimal field must be corrupt");
    expectCorrupt(header + "-1 2 3\n", 0, "a negative field must be corrupt");
    expectCorrupt(header + "18446744073709551616 2 3\n", 0, "window overflow must be corrupt");
    expectCorrupt(header + "1 4294967296 3\n", 0, "process id overflow must be corrupt");
    expectCorrupt(header + "1 2 18446744073709551616\n", 0, "creation time overflow must be corrupt");
    expectCorrupt(header + "1 2 3 4\n", 0, "a fourth field must be corrupt");
    expectCorrupt(header + "1 2 3x\n", 0, "text glued to the last field must be corrupt");
    expectCorrupt(header + "1 2 3\nxx\n", 1, "a garbage line after a record must be corrupt");
    expectCorrupt(header + "0 2 3\n", 0, "a zero window is never written");
    expectCorrupt(header + "1 0 3\n", 0, "a zero process id is never written");
    expectCorrupt(header + "1 2 0\n", 0, "a zero creation time is never written");
    expectCorrupt(header + "1 2 3\n" + std::string(70000, '\n'), 0, "an oversized journal must be corrupt");
}

void write(const fs::path& path, std::string_view bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    require(static_cast<bool>(stream), "could not write a test journal");
}

std::string read(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::vector<fs::path> quarantined(const fs::path& directory) {
    std::vector<fs::path> result;
    for (const auto& entry : fs::directory_iterator(directory))
        if (entry.path().filename().wstring().find(L".state.invalid-") != std::wstring::npos) result.push_back(entry.path());
    return result;
}

void checkFiles(const fs::path& root) {
    const auto directory = root / L"journal-files"; // Only this subfolder is ever cleared.
    fs::remove_all(directory);
    fs::create_directories(directory);
    const auto path = directory / L"taskbar-1.state";
    require(readJournal(path).status == Status::missing, "an absent journal must be missing");
    require(readJournal(directory / L"absent" / L"taskbar-1.state").status == Status::missing,
        "an absent folder must be missing");
    write(path, header + "1 2 3\n");
    require(readJournal(path).status == Status::complete, "a journal file was not read");
    write(path, "");
    require(readJournal(path).status == Status::corrupt, "an empty journal file must be corrupt");

    write(path, header + "1 2 3\n");
    HANDLE exclusive = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(exclusive != INVALID_HANDLE_VALUE, "could not lock the test journal");
    require(readJournal(path).status == Status::unreadable, "an open failure must be unreadable");
    CloseHandle(exclusive);

    // The file opens, but reading the locked bytes fails.
    HANDLE locker = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    OVERLAPPED range{};
    require(locker != INVALID_HANDLE_VALUE && LockFileEx(locker, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, 0, &range),
        "could not lock a byte range");
    require(readJournal(path).status == Status::unreadable, "a read failure must be unreadable, not an empty or short file");
    CloseHandle(locker);

    require(settleJournal(path, Action::keep) && read(path) == header + "1 2 3\n", "keeping changed the journal");
    require(settleJournal(path, Action::remove) && !fs::exists(path), "a restored journal was not deleted");

    write(path, "garbage");
    require(settleJournal(path, Action::quarantine) && !fs::exists(path), "a corrupt journal stayed in place");
    const auto aside = quarantined(directory);
    require(aside.size() == 1 && read(aside.front()) == "garbage", "quarantine must keep the damaged bytes");

    write(path, "garbage");
    HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(!settleJournal(path, Action::quarantine) && fs::exists(path), "a failed rename must be reported");
    CloseHandle(held);

    fs::remove(path);
    fs::create_directory(path);
    require(readJournal(path).status == Status::unreadable, "a folder in place of the journal must be unreadable");
    fs::remove_all(directory);
}

void checkBarState(const fs::path& root) {
    const auto directory = root / L"bar-state";
    fs::remove_all(directory);
    fs::create_directories(directory);
    const auto path = directory / L"taskbar-space-1.state";
    // The taskbar is a plain number here: 1 is auto-hide, 2 always on top.
    std::optional<UINT> state = 1;
    bool accepts = true;
    std::vector<UINT> sets;
    const BarState bar{[&] { return state; }, [&](UINT value) { sets.push_back(value); if (accepts) state = value; }};

    std::optional<UINT> changedState = 0u;
    require(restoreBarState(path, bar, &changedState) && sets.empty() && !changedState,
        "nothing recorded must change nothing");
    for (const UINT previous : {0u, 2u}) {
        write(path, barStateRecord(previous));
        state = 1;
        sets.clear();
        require(restoreBarState(path, bar, &changedState) && state == previous && sets.size() == 1 &&
            !fs::exists(path) && changedState == previous, "the recorded state did not come back");

        RestoredSpace space;
        space.remember(*changedState, 1000);
        // Simulate Explorer restarting with auto-hide still enabled before flushing StuckRects3.
        state = previous | ABS_AUTOHIDE;
        space.explorerRestarted(1500);
        const auto check = space.check(1500, [&](unsigned remembered) {
            write(path, barStateRecord(remembered));
            return true;
        });
        require(check == RestoredSpace::Check::settled && fs::exists(path),
            "recheck did not rewrite the remembered bar state record");
        sets.clear();
        require(restoreBarState(path, bar, &changedState) && state == previous && sets.size() == 1 &&
            !fs::exists(path) && changedState == previous,
            "follow-up restore did not apply the rewritten bar state record");
    }

    write(path, barStateRecord(0));
    state = 0;
    sets.clear();
    require(restoreBarState(path, bar, &changedState) && sets.empty() && !fs::exists(path) && !changedState,
        "an already restored state was set again");

    write(path, barStateRecord(0));
    state = 1;
    accepts = false;
    require(!restoreBarState(path, bar) && fs::exists(path), "a refused change must keep the record");
    accepts = true;
    state = std::nullopt;
    require(!restoreBarState(path, bar) && fs::exists(path), "without a taskbar the record must be kept");

    for (const std::string_view damaged : {"", "garbage", "DesktopExtension taskbar-space 1\n",
             "DesktopExtension taskbar-space 1\n2", "DesktopExtension taskbar-space 1\n9\n",
             "DesktopExtension taskbar-space 1\n0\r", "DesktopExtension taskbar-space 1\n0\nextra",
             "DesktopExtension taskbar-space 1\n1\n"}) {
        write(path, damaged);
        state = 3;
        require(restoreBarState(path, bar) && state == 2u && !fs::exists(path),
            "a damaged record must still turn auto-hide off and keep the other bit");
    }

    write(path, barStateRecord(0));
    HANDLE exclusive = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    state = 1;
    sets.clear();
    require(!restoreBarState(path, bar) && sets.empty(), "an unreadable record must change nothing");
    CloseHandle(exclusive);
    fs::remove_all(directory);
}

void checkTucked() {
    const RECT monitor{0, 0, 2560, 1600};
    require(taskbarTucked({0, 1598, 2560, 1670}, monitor, 6), "an auto-hidden taskbar at the edge is tucked away");
    require(taskbarTucked({0, 1600, 2560, 1672}, monitor, 6), "a taskbar below the screen is tucked away");
    require(!taskbarTucked({0, 1528, 2560, 1600}, monitor, 6), "a slid-out taskbar is in use");
    require(!taskbarTucked({0, 1560, 2560, 1632}, monitor, 6), "a sliding taskbar is in use");
    require(taskbarTucked({-70, 0, 2, 1600}, monitor, 6), "a tucked taskbar on a side edge");
    require(!taskbarTucked({0, 0, 72, 1600}, monitor, 6), "a slid-out side taskbar is in use");
}

const Journal twoTrays{Status::complete, {{10, 1, 1}, {20, 1, 1}}};

void checkComplete() {
    Desktop desktop;
    desktop.recorded = {handle(10), handle(20)};
    auto result = restoreJournal(twoTrays, false, desktop.windows());
    require(result.action == Action::remove && result.restored, "restored trays must delete the journal");
    require(desktop.requested(10) && desktop.requested(20) && !desktop.enumerations, "only recorded trays are shown");

    desktop = {};
    desktop.recorded = desktop.current = {handle(10), handle(20)};
    desktop.stuck = {handle(10)};
    result = restoreJournal(twoTrays, false, desktop.windows());
    require(result.action == Action::keep && !result.restored, "a hidden tray must keep the journal");
    require(desktop.requested(20), "one hidden tray stopped the others");
    result = restoreJournal(twoTrays, true, desktop.windows());
    require(result.action == Action::keep && !result.restored, "explicit recovery must report a hidden tray");

    desktop = {};
    desktop.recorded = {handle(10)};
    desktop.stuck = {handle(10)};
    desktop.current = {handle(10), handle(30)};
    result = restoreJournal(twoTrays, true, desktop.windows());
    require(desktop.requested(30), "a hidden recorded tray skipped the explicit fallback");

    desktop = {};
    desktop.recorded = desktop.current = {handle(10), handle(20)};
    result = restoreJournal(twoTrays, true, desktop.windows());
    require(result.action == Action::remove && result.restored && result.revealed, "explicit recovery failed");
    require(desktop.shows.size() == 1 && desktop.shows.front().size() == 2, "trays must share one request and wait");

    desktop = {};
    desktop.current = {handle(30)};
    result = restoreJournal(twoTrays, false, desktop.windows());
    require(result.action == Action::remove && result.restored && desktop.shows.empty(),
        "records of a previous Explorer need no window");

    desktop = {};
    desktop.recorded = {handle(10)};
    desktop.current = {handle(10), handle(30)};
    desktop.stuck = {handle(30)};
    result = restoreJournal(twoTrays, true, desktop.windows());
    require(result.action == Action::remove && !result.restored,
        "an unrecorded hidden tray fails explicit recovery without keeping a restored journal");

    desktop = {};
    result = restoreJournal(twoTrays, true, desktop.windows());
    require(result.action == Action::remove && !result.restored, "explicit recovery without a tray must fail");

    desktop = {};
    desktop.recorded = {handle(10)};
    result = restoreJournal({Status::complete, {{10, 1, 1}, {10, 1, 1}}}, false, desktop.windows());
    require(result.action == Action::remove && desktop.shows.size() == 1 && desktop.shows.front().size() == 1,
        "a repeated record must be shown once");
}

void checkCorrupt() {
    const Journal damaged{Status::corrupt, {{10, 1, 1}}};
    for (const bool explicitly : {false, true}) {
        Desktop desktop;
        desktop.recorded = {handle(10)};
        desktop.current = {handle(10), handle(20)};
        auto result = restoreJournal(damaged, explicitly, desktop.windows());
        require(result.action == Action::quarantine && result.restored, "a corrupt journal must be quarantined once trays show");
        require(desktop.requested(10) && desktop.requested(20), "a corrupt journal must reveal every current tray");

        desktop.shows.clear();
        desktop.stuck = {handle(20)};
        result = restoreJournal(damaged, explicitly, desktop.windows());
        require(result.action == Action::keep && !result.restored, "quarantine needs every tray to be visible");

        desktop = {};
        result = restoreJournal(damaged, explicitly, desktop.windows());
        require(result.action == Action::keep && !result.restored, "quarantine needs a tray");
    }
}

void checkAbsentAndUnreadable() {
    Desktop desktop;
    desktop.current = {handle(10)};
    auto result = restoreJournal({Status::missing, {}}, false, desktop.windows());
    require(result.action == Action::keep && result.restored && desktop.shows.empty(), "nothing to restore must succeed");
    result = restoreJournal({Status::missing, {}}, true, desktop.windows());
    require(result.restored && desktop.requested(10), "explicit recovery without a journal must reveal trays");

    desktop.shows.clear();
    result = restoreJournal({Status::unreadable, {}}, false, desktop.windows());
    require(result.action == Action::keep && !result.restored && desktop.shows.empty(), "an unreadable journal must be kept");
    result = restoreJournal({Status::unreadable, {}}, true, desktop.windows());
    require(result.action == Action::keep && !result.restored && result.revealed && desktop.requested(10),
        "explicit recovery must still reveal trays when the journal cannot be read");
}
}

void checkShellChange() {
    const ShellSnapshot before{5, 100, {10, 20}};
    require(shellChange(before, {5, 100, {20, 10}}) == ShellChange::none, "reordered taskbars must be no change");
    require(shellChange(before, {5, 100, {10, 30}}) == ShellChange::trays, "a replaced taskbar is not a restart");
    require(shellChange(before, {5, 100, {10}}) == ShellChange::trays, "a removed taskbar is not a restart");
    require(shellChange(before, {6, 200, {30}}) == ShellChange::restarted, "another process is a restart");
    require(shellChange(before, {5, 200, {10, 20}}) == ShellChange::restarted, "a reused process id is a restart");
    require(shellChange(before, {0, 0, {20}}) == ShellChange::none, "no primary taskbar decides nothing");
    require(shellChange({}, before) == ShellChange::restarted, "the first taskbar ever seen is a new shell");
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    checkShellChange();
    checkParsing();
    checkFiles(argv[1]);
    checkBarState(argv[1]);
    checkTucked();
    checkComplete();
    checkCorrupt();
    checkAbsentAndUnreadable();
    return failures ? 1 : 0;
}
