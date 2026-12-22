#include "update/package_path.h"
#include <algorithm>
#include <string>

namespace dx::update {
namespace {
// CON, NUL.txt and so on open a device in any directory.
bool deviceName(std::wstring_view segment) {
    std::wstring stem{segment.substr(0, segment.find(L'.'))};
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    for (auto& c : stem) if (c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - L'a' + L'A');
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
        stem == L"CONIN$" || stem == L"CONOUT$") return true;
    return stem.size() == 4 && (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) &&
        stem[3] >= L'0' && stem[3] <= L'9';
}
bool safeSegment(std::wstring_view segment) {
    if (segment.empty() || segment.size() > 64 || segment == L"." || segment == L"..") return false;
    // Windows drops these, which would turn one listed name into another.
    if (segment.back() == L'.' || segment.back() == L' ' || segment.front() == L' ') return false;
    const bool characters = std::all_of(segment.begin(), segment.end(), [](wchar_t c) {
        return c >= 0x20 && c < 0x7f && std::wstring_view(L"\\/:*?\"<>|").find(c) == std::wstring_view::npos;
    });
    // '~' followed by a digit is how a short name of another file looks.
    for (size_t i = 0; i + 1 < segment.size(); ++i)
        if (segment[i] == L'~' && segment[i + 1] >= L'0' && segment[i + 1] <= L'9') return false;
    return characters && !deviceName(segment);
}
}
bool safePackagePath(std::wstring_view path) {
    if (path.empty() || path.size() > 160) return false;
    size_t depth = 0;
    for (size_t start = 0;; ++depth) {
        const auto end = path.find(L'/', start);
        if (!safeSegment(path.substr(start, end == std::wstring_view::npos ? end : end - start))) return false;
        if (end == std::wstring_view::npos) return depth < 4;
        start = end + 1;
    }
}
}
