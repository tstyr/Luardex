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

// The journal must survive a failed or partial hide. The caller enters the normal
// restore path on false. Explorer and the guard can change while the write flushes.
template<class Trays, class Write, class Recorded, class Healthy, class Hide>
bool journalAndHide(const Trays& targets, Write write, Recorded recorded, Healthy healthy, Hide hide) {
    if (targets.empty()) return false;
    std::string journal = "DesktopExtension taskbar 1\n";
    for (const auto& tray : targets) {
        if (!tray.window || !tray.pid || !tray.created) return false;
        journal += std::to_string(tray.window) + ' ' + std::to_string(tray.pid) + ' ' +
            std::to_string(tray.created) + '\n';
    }
    if (!write(journal)) return false;
    for (const auto& tray : targets) {
        if (!recorded(tray) || !healthy() || !hide(tray)) return false;
    }
    return true;
}
}
