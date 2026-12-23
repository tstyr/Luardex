#pragma once
// What the controls of the control centre overview show. App draws them from these alone, so that the
// component window of the debug menu shows any state of them without the panel.
#include "app/app_ids.h"
#include "core/common.h"
#include "graphics/design.h"

namespace dx {
struct ControlBox { int x{},y{},w{},h{}; }; // DIPs.
// The translucent surfaces of the overview, from the palest one up.
enum class ControlVeil { hover, group, track, circle };

struct ControlTile {
    enum class Kind { connection, action, settings, mute, plugin, more };
    Kind kind{};
    ui::Glyph glyph{};
    std::wstring caption,status; // A connection and a plugin's action show both, the others the caption at most.
    bool active{}; // Connected, or muted.
    bool focused{},disabled{};
    int bars{-1};     // 0 to 3: the strength of a signal instead of the glyph.
    wchar_t symbol{}; // Of a plugin's action, in the plugin icon font; 0 for none.
};
SIZE controlTileSize(ControlTile::Kind kind); // DIPs.

struct ControlLevel {
    bool volume{}; // Otherwise the brightness.
    int value{}; // Percent.
    bool muted{},focused{},disabled{};
};
inline constexpr int controlLevelHeight=40; // DIPs.
// The value at x: the ends of the range are half a height inside the level.
inline int controlLevelAt(const RECT& area,int x) {
    const int h=height(area);
    return std::clamp(MulDiv(x-h/2,100,std::max(1,static_cast<int>(width(area))-h)),0,100);
}

struct ControlAction { int id; ui::Glyph glyph; const wchar_t* name; const wchar_t* caption; };
inline constexpr std::array<ControlAction,5> controlActions{{
    {controlFocus,ui::Glyph::moon,L"集中モードを Windows の設定で開く",L"集中"},
    {controlDisplay,ui::Glyph::monitor,L"ディスプレイを Windows の設定で開く",L"画面"},
    {controlWallpaper,ui::Glyph::wallpaper,L"壁紙",L"壁紙"},
    {9,ui::Glyph::sound,L"オーディオ出力",L"出力"},
    {17,ui::Glyph::controls,L"アプリ別音量",L"アプリ音量"}}};

// Where the parts of the overview lie. The optional ones take no room when they have nothing to show.
struct ControlLayout {
    static constexpr int width=380,side=16;
    ControlBox title{20,12,290,31},settings{328,12,36,36},network{side,62,168,60},bluetooth{196,62,168,60},
        quick{side,134,348,84},volume{side,230,300,controlLevelHeight},mute{324,230,controlLevelHeight,controlLevelHeight},
        brightness{side,280,348,controlLevelHeight},battery{22,0,336,20};
    std::array<ControlBox,controlActions.size()> actions{}; // Click areas: a circle and its caption.
    ControlBox pluginTitle{20,0,240,28},pluginAll{268,0,96,28};
    std::array<ControlBox,4> plugins{}; // Two to a row, as the connections.
    int height{};
};
inline ControlLayout controlLayout(bool brightness,bool battery,size_t pluginTiles) {
    ControlLayout to;
    for(int i=0;i<static_cast<int>(to.actions.size());++i){
        const int left=16+348*i/5,right=16+348*(i+1)/5;
        to.actions[i]={left,144,right-left,68};
    }
    const auto& last=brightness?to.brightness:to.volume;
    int y=last.y+last.h;
    to.battery.y=y+10;
    if(battery)y=to.battery.y+to.battery.h;
    if(pluginTiles){
        to.pluginTitle.y=to.pluginAll.y=y+10;
        y=to.pluginTitle.y+to.pluginTitle.h+8;
        for(int i=0;i<static_cast<int>(to.plugins.size());++i)
            to.plugins[i]={to.side+(i%2)*180,y+i/2*68,168,60};
        y+=static_cast<int>(std::min(pluginTiles,to.plugins.size())+1)/2*68-8;
    }
    to.height=y+to.side;
    return to;
}
} // namespace dx
