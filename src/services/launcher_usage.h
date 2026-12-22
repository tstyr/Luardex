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

// An unreadable or damaged file, or a damaged line, is left out. An empty folder reads and writes nothing.
std::vector<LauncherUse> loadLauncherUsage(const std::filesystem::path& folder);
bool saveLauncherUsage(const std::filesystem::path& folder, const std::vector<LauncherUse>& uses);
}
