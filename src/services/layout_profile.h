#pragma once

#include <array>
#include <string_view>

namespace dx {
enum class LayoutMode { regular, work, game, simple };
inline constexpr std::array<std::wstring_view,4> layoutNames{L"通常",L"作業",L"ゲーム",L"シンプル"};
struct LayoutProfile {
    bool clockOnly{}, hideBar{}, hideDock{}, autoDock{}, hideWidgets{}, pauseVideo{}, quiet{};
};
inline constexpr LayoutProfile layoutProfile(LayoutMode mode) {
    switch(mode){
    case LayoutMode::work:return {.autoDock=true};
    case LayoutMode::game:return {.hideBar=true,.hideDock=true,.hideWidgets=true,.pauseVideo=true,.quiet=true};
    case LayoutMode::simple:return {.clockOnly=true,.hideDock=true,.hideWidgets=true,.pauseVideo=true};
    default:return {};
    }
}
}
