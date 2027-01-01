#pragma once
// A desk that the user saved under a name: the look, the wallpaper, the Dock and the widgets. Unlike the layout
// profiles (layout_profile.h) it is applied once and then plain settings again, so it changes nothing of which profile
// is in effect. Standard library only: tests/portable builds it.
#include "services/display_topology.h"
#include "services/widget_placement.h"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
struct Config;

inline constexpr std::size_t ownSceneMost=6,ownSceneNameMost=24; // Names in UTF-16 code units.

struct OwnScene {
    std::wstring name;
    int at{-1}; // The minute of the day at which it is applied by itself; -1: never.
    bool light{},systemTheme{},wallAccent{};
    int tint{};
    std::wstring wallpaper; // A video or a picture. Empty: that of Windows was left alone, and stays so.
    std::vector<std::wstring> pins;
    bool dockAlways{};
    std::vector<WidgetPlacement> widgets;     // The built-in ones, whole.
    std::vector<TopologyWidget> pluginWidgets; // Of plugins only where they stand and whether they show.
    bool operator==(const OwnScene&) const=default;
};

// The name as it is kept: on one line, without what is not for showing, and not too long. Empty: nothing was left.
std::wstring ownSceneName(std::wstring_view written);
// How things are now.
OwnScene captureOwnScene(const Config& config,std::wstring name);
// Everything but the wallpaper, which can fail and belongs to the app. A widget of a plugin that is not there any more
// is passed over: a scene never adds one or turns a plugin on.
void applyOwnScene(const OwnScene& scene,Config& config);
// Whether it looks as the scene says, whoever made it so. The name and the time do not count.
bool ownSceneShown(const OwnScene& scene,const Config& config);

// Which scene is due: the one with the latest time in (last, now], both local minutes since any fixed midnight. After
// more than a day asleep only the last day counts; a clock that was set back brings nothing.
std::optional<std::size_t> ownSceneDue(const std::vector<OwnScene>& scenes,std::int64_t last,std::int64_t now);
// "7:30", or nothing for a scene without a time.
std::wstring ownSceneTime(int at);
} // namespace dx
