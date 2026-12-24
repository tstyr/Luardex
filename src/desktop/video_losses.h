#pragma once
#include "core/common.h"

namespace dx {
// Bounds how often a video wallpaper is opened again after its GPU device was lost. A video or a driver that
// loses the device each time must not go on doing so: Windows itself stops after a few such resets a minute.
class VideoLosses {
public:
    static constexpr int limit = 3;
    static constexpr ULONGLONG calm = 600000; // Playing this long starts the count again.
    // Notes a loss. Whether the video may be opened again.
    constexpr bool reopen(ULONGLONG now) {
        if (count_ && now - last_ >= calm) count_ = 0;
        last_ = now;
        if (count_ < limit) { ++count_; return true; }
        return false;
    }
private:
    int count_{};
    ULONGLONG last_{};
};
}
