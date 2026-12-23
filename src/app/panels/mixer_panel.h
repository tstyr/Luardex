#pragma once
// The page of the control panel that shows every output with the apps that play on it, each with a slider of its
// own. The rows are drawn by the pane; the controls in them take the input and stay invisible.
#include "app/panels/mixer_layout.h"

namespace dx {
struct MixerItem {
    MixerRow row;
    std::wstring name;
    HWND toggle{},slider{},mute{};
    int volume{};           // As shown: ahead of the snapshot while a change of the user is on its way.
    bool muted{},adjustable{};
    std::uint64_t sent{};   // The user's last change; older snapshots do not know it yet.
    int placed{};           // Where its controls are, which may lag behind while they are out of sight.
};
struct MixerPane {
    HWND window{},bar{};    // bar: the scroll bar.
    std::shared_ptr<const AudioSnapshot> shown;
    std::vector<MixerItem> items;
    std::set<std::wstring> collapsed; // Outputs, by id.
    MixerWheel wheel;
    int content{},scroll{};
    int barGrab{};
    int hover{-1};
    bool barDragging{};
    bool waiting{};         // A change of the rows arrived during a drag.
    bool changing{};        // Controls are being made or removed; the focus may move without the user.
};
} // namespace dx
