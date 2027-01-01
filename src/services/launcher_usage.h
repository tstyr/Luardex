#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// How often and when each app was opened from the launcher, for its "often used" and "recently used"
// sections. Kept in a file of its own: it is not a setting and is not exported with them.
namespace dx {

struct LauncherUse {
    std::wstring target;
    std::uint32_t count{};
    std::uint64_t last{}; // Seconds since 1970.
};

inline constexpr size_t launcherUsageLimit = 128;
inline constexpr wchar_t launcherUsageFile[] = L"launcher-usage.txt";

// Counts one opening. A full list forgets the app that has not been opened for the longest.
void recordLauncherUse(std::vector<LauncherUse>& uses, std::wstring_view target, std::uint64_t now);
// The apps opened at least `least` times, the most often first; equal counts give the later one.
std::vector<std::wstring> frequentTargets(const std::vector<LauncherUse>& uses, std::uint32_t least);
// The apps in the order they were last opened, the latest first.
std::vector<std::wstring> latestTargets(const std::vector<LauncherUse>& uses);

// What became of the file that was asked for. Neither an unread nor a damaged one may be replaced without a trace.
enum class LauncherUsageFile {
    read,    // Read, or there is none yet.
    unread,  // There, but it could not be opened or read: another program may hold it for now.
    damaged, // It holds something, and not one line of it is a record.
};
// A damaged line is left out. An empty folder reads and writes nothing.
std::vector<LauncherUse> loadLauncherUsage(const std::filesystem::path& folder, LauncherUsageFile* file = nullptr);
// backup: what the file held stays beside it as .bak.
bool saveLauncherUsage(const std::filesystem::path& folder, const std::vector<LauncherUse>& uses, bool backup = false);
}
