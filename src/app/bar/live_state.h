#pragma once
// What the pills of the top bar that tell what goes on now keep (bar/live_capsule.cpp).
#include "app/app_ids.h"
#include "app/app_types.h"
#include "app/bar/activity_pill.h"
#include "core/common.h"
#include "services/activity_list.h"
#include "services/mic_monitor.h"
#include "services/privacy_shield.h"
#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace dx {
inline constexpr wchar_t activityCommandSource[]=L"command"; // ActivityItem::source of what --activity tells.

// A look at every process can take long enough to be seen, so the regular ones happen on another thread.
struct CaptureLook {
    std::mutex lock;
    HWND owner{}; // None once the app ends.
    bool busy{};
    unsigned number{}; // LiveUi::captureNumber when it began.
    std::optional<std::vector<std::wstring>> running;
};

struct LiveUi {
    std::array<BarItem,livePills> buttons;
    ActivityList tasks;
    std::vector<ActivityUpdate> arrived; // From another process, until activityArrived.
    ActivityPill activity;               // As the bar shows it, made of the tasks.
    ActivityState activityTone{};
    MicMonitor mic; // Open while the app runs, except in safe mode.
    std::shared_ptr<const MicSnapshot> micNow{std::make_shared<MicSnapshot>()};
    PrivacyShield privacy;
    std::shared_ptr<CaptureLook> captureLook{std::make_shared<CaptureLook>()};
    ULONGLONG captureLookAt{};
    unsigned captureNumber{}; // Of the looks made at once. What began before the last of them is out of date.
    std::vector<std::wstring> captureRunning; // What the last look found.
    bool captureUnknown{};                    // It found out nothing; logged once.
};

} // namespace dx
