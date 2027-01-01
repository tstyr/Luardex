#include "services/own_scene.h"
#include "plugins/plugin_text.h"
#include "services/config.h"
#include <algorithm>

namespace dx {
std::wstring ownSceneName(std::wstring_view written) {
    std::wstring spaced(written.substr(0,1024));
    for(auto& c:spaced)if(c==L'\t'||c==L'\r'||c==L'\n')c=L' ';
    auto name=pluginShownText(spaced).text;
    const auto first=name.find_first_not_of(L' ');
    if(first==std::wstring::npos)return {};
    name=name.substr(first);
    if(name.size()>ownSceneNameMost){
        name.resize(ownSceneNameMost);
        if(name.back()>=0xd800&&name.back()<=0xdbff)name.pop_back(); // Never half of a pair.
    }
    const auto last=name.find_last_not_of(L' ');
    name.resize(last==std::wstring::npos?0:last+1);
    return name;
}

OwnScene captureOwnScene(const Config& config,std::wstring name) {
    OwnScene scene;
    scene.name=std::move(name);
    scene.light=config.light;
    scene.systemTheme=config.systemTheme;
    scene.wallAccent=config.wallAccent;
    scene.tint=config.tint;
    scene.wallpaper=config.video.empty()?config.image:config.video;
    scene.pins=config.pins;
    scene.dockAlways=config.dockAlways;
    scene.widgets=config.widgets;
    for(const auto& placed:config.pluginWidgets)
        scene.pluginWidgets.push_back({topologyWidgetId(placed.plugin,placed.widget),placed.monitor,placed.x,placed.y,
            placed.width,placed.height,placed.visible,false,0,placed.stackId,placed.stackOrder,placed.stackActive});
    return scene;
}

void applyOwnScene(const OwnScene& scene,Config& config) {
    config.light=scene.light;
    config.systemTheme=scene.systemTheme;
    config.wallAccent=scene.wallAccent;
    config.tint=scene.tint;
    config.pins=scene.pins;
    config.dockAlways=scene.dockAlways;
    config.widgets=scene.widgets;
    for(std::size_t kind=0;kind<builtInWidgetCount;++kind)firstWidget(config.widgets,static_cast<BuiltInWidget>(kind));
    for(auto& placed:config.pluginWidgets){
        const auto id=topologyWidgetId(placed.plugin,placed.widget);
        const auto to=std::find_if(scene.pluginWidgets.begin(),scene.pluginWidgets.end(),[&](const auto& each){return each.id==id;});
        if(to==scene.pluginWidgets.end()){placed.visible=false;placed.stackId.clear();continue;} // It was added later.
        placed.monitor=to->monitor;placed.x=to->x;placed.y=to->y;placed.visible=to->visible;
        if(to->width>0&&to->height>0){placed.width=to->width;placed.height=to->height;}
        placed.stackId=to->stackId;placed.stackOrder=to->stackOrder;placed.stackActive=to->stackActive;
    }
}

bool ownSceneShown(const OwnScene& scene,const Config& config) {
    auto wanted=config;
    applyOwnScene(scene,wanted);
    auto is=captureOwnScene(wanted,{}),now=captureOwnScene(config,{});
    is.wallpaper=scene.wallpaper.empty()?now.wallpaper:scene.wallpaper;
    return is==now;
}

std::optional<std::size_t> ownSceneDue(const std::vector<OwnScene>& scenes,std::int64_t last,std::int64_t now) {
    constexpr std::int64_t day=24*60;
    if(now<=last)return std::nullopt;
    last=std::max(last,now-day);
    std::optional<std::size_t> due;
    std::int64_t when{};
    for(std::size_t i=0;i<scenes.size();++i){
        if(scenes[i].at<0||scenes[i].at>=day)continue;
        auto hit=now-now%day+scenes[i].at; // Today, or yesterday when that is still to come.
        if(hit>now)hit-=day;
        if(hit<=last||(due&&hit<when))continue;
        due=i;when=hit;
    }
    return due;
}

std::wstring ownSceneTime(int at) {
    if(at<0)return {};
    const auto minute=std::to_wstring(at%60);
    return std::to_wstring(at/60)+L":"+(minute.size()<2?L"0":L"")+minute;
}
} // namespace dx
