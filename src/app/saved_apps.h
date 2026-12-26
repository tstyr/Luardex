#pragma once

#include "core/common.h"

namespace dx {
enum class SavedAppChange { add, remove, earlier, later };

// The Shell can dispatch other commands while a menu is open. Apply the action that was offered to
// the named app in the current list, even if the list has been replaced or reordered meanwhile.
inline bool changeSavedApp(std::vector<std::wstring>& apps, std::wstring_view target, size_t limit, SavedAppChange change) {
    if (target.empty()) return false;
    const auto matches = [&](const auto& entry) { return equal(entry, target); };
    if (change == SavedAppChange::remove) return std::erase_if(apps, matches) != 0;
    const auto found = std::find_if(apps.begin(), apps.end(), matches);
    if (change == SavedAppChange::add) {
        if (found != apps.end() || apps.size() >= limit) return false;
        apps.emplace_back(target);
        return true;
    }
    if (found == apps.end()) return false;
    if (change == SavedAppChange::earlier) {
        if (found == apps.begin()) return false;
        std::iter_swap(found, found - 1);
    } else {
        if (found + 1 == apps.end()) return false;
        std::iter_swap(found, found + 1);
    }
    return true;
}
}
