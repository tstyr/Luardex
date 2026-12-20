#pragma once
#include <windows.h>

namespace dx {
// Gathers a burst of window events into one refresh, without letting a steady stream postpone it for ever.
struct RefreshDelay {
    static constexpr UINT quietMs=100;
    static constexpr ULONGLONG longestMs=500;
    bool pending{};
    ULONGLONG since{};

    // True when the quietMs timer should be started again for this event.
    bool event(ULONGLONG now){
        if(!pending){pending=true;since=now;return true;}
        return now-since<=longestMs-quietMs;
    }
    void done(){pending=false;} // The refresh ran, or its timer could not be started.
};
}
