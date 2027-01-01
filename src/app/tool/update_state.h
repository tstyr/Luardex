#pragma once
// What is kept about the updater while the app runs (tool/update_settings.cpp).
#include "core/common.h"
#include "update/state.h"
#include <string>

namespace dx {

struct UpdateUi {
    HANDLE updater{};
    bool checkQuiet{},noticeShown{};
    update::Status status;
    update::State pageState{};
    bool pageRunning{};
    std::wstring problem; // What the status file cannot say: the updater did not start or end.
};

} // namespace dx
