#pragma once
// What the PC status widget shows, apart from the program so that CTest can set the values and the room.
#include "luardex_plugin.h"
#include "status.h"
#include <optional>

namespace statusview {
inline luardex::View draw(const std::optional<DriveSummary>& drives, const Power& power, const Network& network,
    luardex::Size) {
    luardex::View view;
    auto disk = view.row();
    disk.icon(L'\uEDA2').text(L"ディスク", L"strong").spacer();
    if (!drives) disk.label(L"確認中");
    else if (drives->rows.empty()) disk.label(L"読み取れません");
    else if (!drives->warning.empty()) disk.badge(drives->warning, L"warning");
    else if (drives->others) disk.label(L"ほか " + std::to_wstring(drives->others) + L" 台");
    if (drives)
        for (const auto& row : drives->rows) {
            // Not as the bar's own label: the host adds the bar's percentage to that, and the share in use
            // beside the free space would read as the share that is free.
            view.label(row.text);
            view.progress(row.used);
        }

    auto supply = view.row();
    supply.icon(L'\uE945').text(L"電源", L"strong").spacer();
    if (powerLow(power)) supply.badge(powerText(power), L"warning");
    else supply.label(powerText(power));

    auto connection = view.row();
    connection.icon(L'\uE774').text(L"ネットワーク", L"strong").spacer().label(networkText(network));
    return view;
}
}
