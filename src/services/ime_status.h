#pragma once

#include "core/common.h"
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace dx {
struct ImeFocus {
    HWND window{};
    HKL keyboard{};
    bool operator==(const ImeFocus&) const = default;
};

std::optional<ImeFocus> foregroundJapaneseIme();
std::optional<bool> shellJapaneseMode(std::wstring_view name);

// Reading the mode asks other processes, and the user changes it through input. So it is read every 100 ms
// only while there was input within the last second, and otherwise when the application asks (once a second).
// Explorer's indicator is searched for every second while there is input, and every ten seconds without it.
constexpr DWORD imeInputRecentMs=1000;
constexpr ULONGLONG imeRescanMs=1000,imeIdleRescanMs=10000;
// Both are GetTickCount values; the difference stays right when the counter wraps.
inline bool imeInputRecent(DWORD now,DWORD lastInput){return now-lastInput<imeInputRecentMs;}

class ImeStatusReader {
public:
    ImeStatusReader(HWND owner, UINT changed);
    void request(ImeFocus focus);
    std::optional<bool> mode(ImeFocus focus);

private:
    void run(std::stop_token stop, HWND owner, UINT changed);

    struct Result {
        ImeFocus focus;
        std::optional<bool> mode;
        bool operator==(const Result&) const = default;
    };

    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<ImeFocus> pending_;
    std::optional<Result> result_;
    std::jthread worker_;
};
}
