#pragma once
// What the controls of the control centre overview show. App draws them from these alone, so that the
// component window of the debug menu shows any state of them without the panel.
#include "app/app_ids.h"
#include "core/common.h"
#include "graphics/design.h"

namespace dx {
struct ControlBox { int x{},y{},w{},h{}; }; // DIPs.
// The translucent surfaces of the overview, from the palest one up.
enum class ControlVeil { hover, group, on };

struct ControlTile {
    enum class Kind { connection, action, settings, mute, plugin, more };
    // What a press leads to, told by a small mark: another page of the panel or a window of Windows.
    enum class Leads { nowhere, page, windows };
    Kind kind{};
    ui::Glyph glyph{};
    std::wstring caption,status; // A connection and a plugin's action show both, the others the caption at most.
    bool active{}; // Connected, or muted.
    bool focused{},disabled{};
    Leads leads{};
    int bars{-1};     // 0 to 3: the strength of a signal instead of the glyph.
    wchar_t symbol{}; // Of a plugin's action, in the plugin icon font; 0 for none.
};
SIZE controlTileSize(ControlTile::Kind kind); // DIPs.
inline constexpr int controlTileRadius=12,controlActionRadius=10; // DIPs.

struct ControlLevel {
    bool volume{}; // Otherwise the brightness.
    int value{}; // Percent.
    bool muted{},focused{},disabled{},held{};
};
inline constexpr int controlLevelHeight=40; // DIPs.
// The value at x for a level whose line goes from left to right.
inline int controlLevelAt(int left,int right,int x) {
    return std::clamp(MulDiv(x-left,100,std::max(1,right-left)),0,100);
}

struct ControlAction { int id; ui::Glyph glyph; const wchar_t* name; const wchar_t* caption; ControlTile::Leads leads; };
inline constexpr std::array<ControlAction,5> controlActions{{
    {controlFocus,ui::Glyph::moon,L"集中モードを Windows の設定で開く",L"集中",ControlTile::Leads::windows},
    {controlDisplay,ui::Glyph::monitor,L"ディスプレイを Windows の設定で開く",L"画面",ControlTile::Leads::windows},
    {controlWallpaper,ui::Glyph::wallpaper,L"壁紙",L"壁紙",ControlTile::Leads::page},
    {9,ui::Glyph::sound,L"オーディオ出力",L"出力",ControlTile::Leads::page},
    {17,ui::Glyph::controls,L"アプリ別音量",L"アプリ音量",ControlTile::Leads::page}}};

// Where the parts of the overview lie. The optional ones take no room when they have nothing to show.
struct ControlLayout {
    static constexpr int width=430,side=16,gap=12;
    ControlBox network{side,16,173,54},bluetooth{197,16,173,54},settings{378,25,36,36};
    std::array<ControlBox,controlActions.size()> actions{};
    ControlBox levels{side,152,398,48},mute{22,158,36,36},volume{60,156,346,controlLevelHeight},
        brightnessIcon{22,198,36,36},brightness{60,196,346,controlLevelHeight},battery{22,0,386,20};
    ControlBox pluginTitle{20,0,240,24},pluginAll{298,0,116,24};
    std::array<ControlBox,4> plugins{};
    int height{};
};
inline ControlLayout controlLayout(bool brightness,bool battery,size_t pluginTiles) {
    ControlLayout to;
    for(int i=0;i<static_cast<int>(to.actions.size());++i)to.actions[i]={to.side+i*81,82,74,58};
    if(brightness)to.levels.h+=controlLevelHeight;
    int y=to.levels.y+to.levels.h;
    to.battery.y=y+8;
    if(battery)y=to.battery.y+to.battery.h;
    if(pluginTiles){
        to.pluginTitle.y=to.pluginAll.y=y+to.gap-2;
        y=to.pluginTitle.y+to.pluginTitle.h+4;
        const int rows=static_cast<int>(std::min(pluginTiles,to.plugins.size())+1)/2;
        for(int i=0;i<static_cast<int>(to.plugins.size());++i)to.plugins[i]={to.side+(i%2)*202,y+i/2*50,196,44};
        y+=rows*50-6;
    }
    to.height=y+to.side;
    return to;
}
} // namespace dx
