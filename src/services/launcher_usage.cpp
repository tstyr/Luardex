#include "services/launcher_usage.h"
#include "core/common.h"
#include "core/storage.h"
#include <algorithm>
#include <charconv>
#include <fstream>

namespace dx {
namespace {
constexpr size_t longestTarget = 4096;

std::string narrow(std::wstring_view text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(std::max(0, size)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
    return result;
}
std::wstring wide(std::string_view text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<size_t>(std::max(0, size)), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), size);
    return result;
}
bool sameApp(std::wstring_view a, std::wstring_view b) {
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}
std::vector<std::wstring> ordered(std::vector<LauncherUse> uses, bool byCount) {
    std::stable_sort(uses.begin(), uses.end(), [byCount](const LauncherUse& a, const LauncherUse& b) {
        if (byCount && a.count != b.count) return a.count > b.count;
        return a.last > b.last;
    });
    std::vector<std::wstring> result;
    result.reserve(uses.size());
    for (auto& use : uses) result.push_back(std::move(use.target));
    return result;
}
}

void recordLauncherUse(std::vector<LauncherUse>& uses, std::wstring_view target, std::uint64_t now) {
    // A target with a tab or a line break would break its line; Windows paths cannot hold either.
    if (target.empty() || target.size() > longestTarget || target.find_first_of(L"\t\r\n") != target.npos) return;
    auto found = std::find_if(uses.begin(), uses.end(), [&](const LauncherUse& use) { return sameApp(use.target, target); });
    if (found == uses.end()) {
        if (uses.size() >= launcherUsageLimit)
            uses.erase(std::min_element(uses.begin(), uses.end(),
                [](const LauncherUse& a, const LauncherUse& b) { return a.last < b.last; }));
        uses.push_back({std::wstring(target), 0, now});
        found = std::prev(uses.end());
    }
    if (found->count < 1000000) ++found->count;
    found->last = now;
}

std::vector<std::wstring> frequentTargets(const std::vector<LauncherUse>& uses, std::uint32_t least) {
    std::vector<LauncherUse> often;
    for (const auto& use : uses)
        if (use.count >= least) often.push_back(use);
    return ordered(std::move(often), true);
}

std::vector<std::wstring> latestTargets(const std::vector<LauncherUse>& uses) { return ordered(uses, false); }

std::vector<LauncherUse> loadLauncherUsage(const std::filesystem::path& folder) {
    std::vector<LauncherUse> uses;
    if (folder.empty()) return uses;
    std::error_code error;
    const auto file = folder / launcherUsageFile;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size == 0 || size > 2 * 1024 * 1024) return uses;
    std::ifstream stream(file, std::ios::binary);
    std::string line;
    while (uses.size() < launcherUsageLimit && std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        LauncherUse use;
        const char* at = line.data();
        const char* const end = at + line.size();
        const auto count = std::from_chars(at, end, use.count);
        if (count.ec != std::errc{} || count.ptr == end || *count.ptr != '\t' || !use.count) continue;
        const auto last = std::from_chars(count.ptr + 1, end, use.last);
        if (last.ec != std::errc{} || last.ptr == end || *last.ptr != '\t') continue;
        use.target = wide({last.ptr + 1, static_cast<size_t>(end - last.ptr - 1)});
        if (use.target.empty() || use.target.size() > longestTarget) continue;
        uses.push_back(std::move(use));
    }
    return uses;
}

bool saveLauncherUsage(const std::filesystem::path& folder, const std::vector<LauncherUse>& uses) {
    if (folder.empty()) return false;
    std::string bytes;
    for (const auto& use : uses)
        bytes += std::to_string(use.count) + '\t' + std::to_string(use.last) + '\t' + narrow(use.target) + '\n';
    return atomicWrite(folder / launcherUsageFile, bytes);
}
}
