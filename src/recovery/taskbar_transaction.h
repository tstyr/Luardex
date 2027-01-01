#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace dx {
inline constexpr std::string_view barStateHeader = "DesktopExtension taskbar-space 1";

// The writer only records an auto-hide transition from off to on. Accept LF and CRLF,
// but never restore a truncated value, another record or an already enabled state.
inline std::optional<unsigned> parseBarState(std::string_view text) {
    if (!text.starts_with(barStateHeader)) return {};
    text.remove_prefix(barStateHeader.size());
    if (text.starts_with('\r')) text.remove_prefix(1);
    if (!text.starts_with('\n')) return {};
    text.remove_prefix(1);
    if (text == "0\n" || text == "0\r\n") return 0;
    if (text == "2\n" || text == "2\r\n") return 2;
    return {};
}

// Empty when there is nothing to record, or a tray that cannot be told apart later.
template<class Trays>
std::string trayJournal(const Trays& trays) {
    std::string journal = "DesktopExtension taskbar 1\n";
    for (const auto& tray : trays) {
        if (!tray.window || !tray.pid || !tray.created) return {};
        journal += std::to_string(tray.window) + ' ' + std::to_string(tray.pid) + ' ' +
            std::to_string(tray.created) + '\n';
    }
    return trays.empty() ? std::string{} : journal;
}

// The journal must survive a failed or partial hide. The caller enters the normal
// restore path on false. Explorer and the guard can change while the write flushes.
template<class Trays, class Write, class Recorded, class Healthy, class Hide>
bool journalAndHide(const Trays& targets, Write write, Recorded recorded, Healthy healthy, Hide hide) {
    const auto journal = trayJournal(targets);
    if (journal.empty() || !write(journal)) return false;
    for (const auto& tray : targets) {
        if (!recorded(tray) || !healthy() || !hide(tray)) return false;
    }
    return true;
}

// A tray that Explorer kept from sight at the moment of the hide is missing from the journal, and a restore would not
// bring it back. It is added to what is recorded before it is hidden. Only trays of the recorded Explorer: another one
// is met by a restore and a new hide. False leaves the journal as it was or with a tray that is still visible, which a
// restore only shows once more.
template<class Trays, class Write, class Recorded, class Healthy, class Hide>
bool addToJournalAndHide(const Trays& known, const Trays& late, Write write, Recorded recorded, Healthy healthy, Hide hide) {
    if (known.empty() || late.empty()) return false;
    auto all = known;
    for (const auto& tray : late) {
        if (tray.pid != known.front().pid || tray.created != known.front().created) return false;
        all.push_back(tray);
    }
    const auto journal = trayJournal(all);
    if (journal.empty() || !write(journal)) return false;
    bool hidden = true;
    for (const auto& tray : late) hidden = recorded(tray) && healthy() && hide(tray) && hidden;
    return hidden;
}

// The auto-hide state that an explicit restore just brought back. Explorer saves it some time later, so one that
// is replaced before that starts again with the old value, after the record of the right one is gone.
class RestoredSpace {
public:
    static constexpr unsigned long long patience = 8000; // From the restore, and again from each new Explorer.
    enum class Check { idle, waiting, settled, expired };
    void remember(unsigned previous, unsigned long long now) {
        previous_ = previous;
        until_ = now + patience;
        due_ = false;
    }
    void forget() {
        previous_.reset();
        due_ = false;
    }
    void explorerRestarted(unsigned long long now) {
        if (!previous_) return;
        if (now > until_) { forget(); return; }
        until_ = now + patience;
        due_ = true;
    }
    // recheck(previous) is false when it could not look or save, as while another restore holds the journal. It is
    // asked again on the next call. The value stays known after it settled, for an Explorer that is replaced again.
    template<class Recheck>
    Check check(unsigned long long now, Recheck recheck) {
        if (!due_) return Check::idle;
        if (now > until_) { forget(); return Check::expired; }
        if (!recheck(*previous_)) return Check::waiting;
        due_ = false;
        return Check::settled;
    }
private:
    std::optional<unsigned> previous_;
    unsigned long long until_{};
    bool due_{};
};
}
