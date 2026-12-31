#pragma once

#include <array>
#include <string_view>

namespace dx {
// Saved as numbers in settings.json and in shared profiles, so a new one goes to the end.
enum class LayoutMode { regular, work, game, simple, presentation, battery };
inline constexpr std::array<std::wstring_view,6> layoutNames{L"通常",L"作業",L"ゲーム",L"シンプル",L"プレゼン",L"省電力"};
struct LayoutProfile {
    bool clockOnly{}, hideBar{}, hideDock{}, autoDock{}, hideWidgets{}, pauseVideo{}, quiet{};
    bool privacyShield{};       // What arrives is shown without its text.
    bool suspendHeavyPlugins{}; // Widgets of plugins behind a window are not drawn, whatever the setting says.
    bool widgetSaver{};         // The others are drawn less often, unless the user turned that off.
};
inline constexpr LayoutProfile layoutProfile(LayoutMode mode) {
    switch(mode){
    case LayoutMode::work:return {.autoDock=true};
    case LayoutMode::game:return {.hideBar=true,.hideDock=true,.hideWidgets=true,.pauseVideo=true,.quiet=true,
        .suspendHeavyPlugins=true,.widgetSaver=true};
    case LayoutMode::simple:return {.clockOnly=true,.hideDock=true,.hideWidgets=true,.pauseVideo=true};
    case LayoutMode::presentation:return {.hideWidgets=true,.pauseVideo=true,.quiet=true,.privacyShield=true,
        .suspendHeavyPlugins=true,.widgetSaver=true};
    case LayoutMode::battery:return {.pauseVideo=true,.suspendHeavyPlugins=true,.widgetSaver=true};
    default:return {};
    }
}
}
