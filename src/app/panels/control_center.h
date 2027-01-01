#pragma once
// What the controls of the control centre overview show. App draws them from these alone, so that the
// component window of the debug menu shows any state of them without the panel.
#include "app/app_ids.h"
#include "core/common.h"
#include "graphics/design.h"
#include "services/own_scene.h"
#include "services/scene_policy.h"
#include <climits>

namespace dx {
struct ControlBox { int x{},y{},w{},h{}; bool operator==(const ControlBox&) const=default; }; // DIPs.
// The translucent surfaces of the overview, from the palest one up.
enum class ControlVeil { hover, group, track, circle };

struct ControlTile {
    enum class Kind { connection, action, settings, mute, plugin, more, scene };
    Kind kind{};
    ui::Glyph glyph{};
    std::wstring caption,status; // A connection and a plugin's action show both, the others the caption at most.
    bool active{}; // Connected, muted, or the scene in effect.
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

inline constexpr int batteryBody=30; // DIPs; the mark without its end.
// How much of the battery mark, wide pixels, is filled. The least charge still shows.
inline int batteryFill(int percent,int wide) {
    if(percent<=0||wide<=0)return 0;
    return std::clamp(MulDiv(wide,percent,100),std::min(2,wide),wide);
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
    ControlBox settings{328,12,36,36},network{side,62,168,60},bluetooth{196,62,168,60},
        quick{side,134,348,84},volume{side,230,300,controlLevelHeight},mute{324,230,controlLevelHeight,controlLevelHeight},
        brightness{side,280,348,controlLevelHeight},battery{243,23,33,14}; // The mark, left of the header's buttons.
    ControlBox store{284,12,36,36}; // The plugin store button, left of the settings button.
    std::array<ControlBox,controlActions.size()> actions{}; // Click areas: a circle and its caption.
    ControlBox pluginTitle{20,0,240,28},pluginAll{268,0,96,28};
    std::array<ControlBox,4> plugins{}; // Two to a row, as the connections.
    ControlBox sceneRow{side,230,348,32};
    std::array<ControlBox,sceneOrder.size()> scenes{}; // Click areas side by side in that row.
    ControlBox ownRow{side,230,348,32};
    std::array<ControlBox,ownSceneMost> own{}; // The scenes of the user, in a row of their own below it.
    size_t ownCount{};
    bool showBattery{},showScenes{},showStore{true};
    size_t cards{};     // Plugin actions on cards. The others are reached through pluginAll.
    bool all{},allOnTop{}; // pluginAll is shown; at the top left, where no row for it fits below.
    int height{};
    bool operator==(const ControlLayout&) const=default;
};
// room is what the panel can show below the bar. What does not fit gives way in this order: rows of
// plugin cards, the row that leads to their list (its button moves up to the top left). The levels, the
// battery and a way to every action stay. The row of scenes only takes room that nothing else wants: the settings
// have the same choice. Without a store to offer, the battery moves up to the settings button.
inline ControlLayout controlLayout(bool brightness,bool battery,size_t pluginTiles,int room=INT_MAX,bool scenes=false,
    bool store=true,size_t ownScenes=0) {
    ControlLayout to;
    to.showStore=store;
    if(!store)to.battery.x=287;
    for(int i=0;i<static_cast<int>(to.actions.size());++i){
        const int left=16+348*i/5,right=16+348*(i+1)/5;
        to.actions[i]={left,144,right-left,68};
    }
    const auto& last=brightness?to.brightness:to.volume;
    to.showBattery=battery;
    int y=last.y+last.h;
    if(pluginTiles){
        const int head=y+10;
        if(head+to.pluginTitle.h+to.side<=room){
            to.pluginTitle.y=to.pluginAll.y=head;
            y=head+to.pluginTitle.h;
            for(int i=0;i<static_cast<int>(to.plugins.size());++i)
                to.plugins[i]={to.side+(i%2)*180,y+8+i/2*68,168,60};
            const int wanted=static_cast<int>(std::min(pluginTiles,to.plugins.size())+1)/2;
            const int rows=std::min(wanted,(room-to.side-y)/68);
            to.cards=std::min(pluginTiles,static_cast<size_t>(rows)*2);
            to.all=to.cards<pluginTiles;
            y+=rows*68;
        }else{
            to.all=to.allOnTop=true;
            to.pluginAll={to.side,16,98,28};
        }
    }
    to.height=y+to.side;
    constexpr int sceneStep=44;
    if(scenes&&!to.allOnTop&&to.height+sceneStep<=room){
        to.showScenes=true;
        const int count=static_cast<int>(to.scenes.size());
        for(int i=0;i<count;++i){
            const int left=to.sceneRow.w*i/count,right=to.sceneRow.w*(i+1)/count;
            to.scenes[i]={to.sceneRow.x+left,to.sceneRow.y,right-left,to.sceneRow.h};
        }
        for(auto* below:{&to.volume,&to.mute,&to.brightness,&to.pluginTitle,&to.pluginAll})below->y+=sceneStep;
        for(auto& tile:to.plugins)tile.y+=sceneStep;
        to.height+=sceneStep;
        if(ownScenes&&to.height+sceneStep<=room){
            to.ownCount=std::min(ownScenes,to.own.size());
            to.ownRow.y=to.sceneRow.y+sceneStep;
            const int all=static_cast<int>(to.ownCount);
            for(int i=0;i<all;++i){
                const int left=to.ownRow.w*i/all,right=to.ownRow.w*(i+1)/all;
                to.own[i]={to.ownRow.x+left,to.ownRow.y,right-left,to.ownRow.h};
            }
            for(auto* below:{&to.volume,&to.mute,&to.brightness,&to.pluginTitle,&to.pluginAll})below->y+=sceneStep;
            for(auto& tile:to.plugins)tile.y+=sceneStep;
            to.height+=sceneStep;
        }
    }
    return to;
}
} // namespace dx
