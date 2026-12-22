#pragma once
// Names the application and the updater agree on.
#include <string>

namespace dx::update {
// Held by the one updater that runs, and set to stop its download.
inline constexpr wchar_t updaterMutex[] = L"Local\\Luardex.Updater";
inline constexpr wchar_t cancelEvent[] = L"Local\\Luardex.Updater.Cancel";
// The health check: a program started by the updater gets `--update-health <token>` and sets the event of that
// name once it has started up and its message loop answers. The updater makes the event; nothing else does.
inline constexpr wchar_t healthOption[] = L"--update-health";
inline std::wstring healthEventName(const std::wstring& token) { return L"Local\\Luardex.Health." + token; }
// 32 lower case hexadecimal digits.
inline bool healthToken(const std::wstring& token) {
    if (token.size() != 32) return false;
    for (const wchar_t c : token)
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'))) return false;
    return true;
}
}
