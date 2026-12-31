#pragma once
// What the top bar and its panel keep about the apps of the notification area (bar/tray_ui.cpp).
#include "app/app_ids.h"
#include "app/app_types.h"
#include "app/bar/taskbar_peek.h"
#include "core/common.h"
#include "services/tray_apps.h"
#include <array>
#include <memory>

namespace dx {

struct TrayUi {
    std::array<BarItem,trayIconSlots+1> buttons;
    std::array<int,trayIconSlots> slots{-1,-1,-1};
    TrayApps apps;
    std::shared_ptr<const TraySnapshot> snapshot;
    HWND hoverTarget{};
    bool started{};
    int page{},pageRows{};
    TaskbarPeek peek; // The hidden taskbar shown for the notification area, hidden again afterwards.
};

} // namespace dx
