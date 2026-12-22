#pragma once
// What the controls of the control centre overview show. App draws them from these alone, so that the
// component window of the debug menu shows any state of them without the panel.
#include "app/app_ids.h"
#include "core/common.h"
#include "graphics/design.h"

namespace dx {
struct ControlBox { int x{},y{},w{},h{}; }; // DIPs.
// The translucent surfaces of the overview, from the palest one up.
enum class ControlVeil { hover, group };

struct ControlTile {
    enum class Kind { connection, action, settings, mute, back };
    Kind kind{};
    ui::Glyph glyph{};
    std::wstring caption,status; // A connection shows both and an action its caption.
    bool active{}; // Connected, or muted.
    bool focused{},disabled{},pressed{},hovered{};
};
SIZE controlTileSize(ControlTile::Kind kind); // DIPs.

struct ControlLevel {
    bool volume{}; // Otherwise the brightness.
    int value{}; // Percent.
    bool muted{},focused{},disabled{};
};
inline constexpr int controlLevelHeight=32; // DIPs.
inline std::pair<int,int> controlLevelTrack(const RECT& area,int left,int valueWidth) {
    const int end=std::max(0,width(area)-valueWidth);
    return {std::min(left,end),end};
}

struct ControlAction { int id; ui::Glyph glyph; const wchar_t* name; const wchar_t* caption; };
inline constexpr std::array<ControlAction,5> controlActions{{
    {controlFocus,ui::Glyph::moon,L"集中モードの設定",L"集中"},
    {controlDisplay,ui::Glyph::monitor,L"ディスプレイの設定",L"画面"},
    {controlWallpaper,ui::Glyph::wallpaper,L"壁紙",L"壁紙"},
    {17,ui::Glyph::controls,L"アプリ別音量",L"アプリ音量"},
    {9,ui::Glyph::chevron,L"オーディオ出力",L"出力"}}};

inline constexpr int controlCenterPreferredWidth=364;
struct ControlCenterLayout {
    ControlBox settings,network,bluetooth,volume,mute,brightness,battery;
    std::array<ControlBox,controlActions.size()> actions{};
    int height{};
};
constexpr ControlCenterLayout controlCenterLayout(int width,bool brightness,bool battery) {
    constexpr int inset=12,gap=6;
    ControlCenterLayout result;
    const int inside=width-2*inset,right=width-inset;
    const int connections=inside-32-2*gap;
    const int network=connections/2;
    result.network={inset,inset,network,44};
    result.bluetooth={inset+network+gap,inset,connections-network,44};
    result.settings={right-32,inset+6,32,32};
    // Output selection belongs beside the master level; the other shortcuts share a row.
    for(int i=0;i<4;++i){
        const int left=inset+inside*i/4,next=inset+inside*(i+1)/4;
        result.actions[i]={left,64,next-left-2,36};
    }
    result.mute={inset,108,32,controlLevelHeight};
    result.actions.back()={right-32,108,32,controlLevelHeight};
    result.volume={inset+32+gap,108,inside-64-2*gap,controlLevelHeight};
    result.brightness={inset,146,inside,controlLevelHeight};
    const int last=brightness?result.brightness.y+result.brightness.h:result.volume.y+result.volume.h;
    result.battery={inset+4,last+4,inside-8,20};
    result.height=(battery?result.battery.y+result.battery.h:last)+inset;
    return result;
}
} // namespace dx
