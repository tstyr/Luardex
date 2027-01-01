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
    bool japanese() const { return PRIMARYLANGID(LOWORD(reinterpret_cast<ULONG_PTR>(keyboard))) == LANG_JAPANESE; }
    bool operator==(const ImeFocus&) const = default;
};

// No window while Windows switches from one foreground window to the next.
ImeFocus foregroundIme();
std::optional<bool> shellJapaneseMode(std::wstring_view name);

// Reading the mode asks other processes, and the user changes it through input. So it is read every 100 ms
// only while there was input within the last second, and otherwise when the application asks (once a second).
// To notice new input, the reader wakes at the same pace for a few seconds and then less often: the first change of
// the mode after a pause shows up to 250 ms later instead of 100 ms.
// Explorer's indicator is searched for every second while there is input, and every ten seconds without it.
constexpr DWORD imeInputRecentMs=1000;
constexpr ULONGLONG imeRescanMs=1000,imeIdleRescanMs=10000;
// Both are GetTickCount values; the difference stays right when the counter wraps.
inline bool imeInputRecent(DWORD now,DWORD lastInput){return now-lastInput<imeInputRecentMs;}
constexpr DWORD imeWakeMs=100,imeIdleWakeMs=250,imeIdleAfterMs=5000;
inline DWORD imeWakeInterval(DWORD now,DWORD lastInput){return now-lastInput<imeIdleAfterMs?imeWakeMs:imeIdleWakeMs;}

// unknown: no foreground window, or its mode has not been read yet. unreadable: it was asked and gave no answer.
enum class ImeReading { unknown, unreadable, notJapanese, alphanumeric, japanese };

// How long an unreadable window keeps the last mode. A window that is still being built answers late.
constexpr ULONGLONG imeUnreadableHoldMs=2000;

// What the indicator shows. Hiding it changes the width of the bar, so a switch between windows keeps the last
// mode until the new window's mode is known.
struct ImeIndicatorState {
    std::optional<bool> mode;
    std::optional<ULONGLONG> unreadableSince;

    void update(ImeReading reading, ULONGLONG now) {
        if (reading == ImeReading::unreadable) {
            if (!unreadableSince) unreadableSince = now;
            if (now - *unreadableSince >= imeUnreadableHoldMs) mode.reset();
            return;
        }
        unreadableSince.reset();
        if (reading == ImeReading::notJapanese) mode.reset();
        else if (reading != ImeReading::unknown) mode = reading == ImeReading::japanese;
    }
};

class ImeStatusReader {
public:
    ImeStatusReader(HWND owner, UINT changed);
    void request(ImeFocus focus);
    ImeReading reading(ImeFocus focus);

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
