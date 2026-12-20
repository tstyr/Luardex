#pragma once
#include "core/common.h"

namespace dx {
// How long a temporary show of the standard taskbar lasts. Touches no window.
class TaskbarPeek {
public:
    static constexpr ULONGLONG unusedMs=10000; // Nobody came to it: time to reach the bottom of the screen.
    static constexpr ULONGLONG leftMs=3000;    // After the last moment it was in use.
    constexpr void start(ULONGLONG now){active_=true;used_=false;since_=now;}
    constexpr void cancel(){active_=false;}
    constexpr bool active() const{return active_;}
    // True once, when the taskbar should be hidden again. Never while it is in use.
    constexpr bool update(bool inUse,ULONGLONG now){
        if(!active_)return false;
        if(inUse){used_=true;since_=now;return false;}
        if(now-since_<(used_?leftMs:unusedMs))return false;
        active_=false;
        return true;
    }
private:
    bool active_{},used_{};
    ULONGLONG since_{};
};
}
