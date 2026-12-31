#pragma once
// Where Luardex's own surfaces stand for each set of connected displays. Only the places of the bar, the Dock and the
// widgets are kept; windows of other programs are never read or moved. Tests build this without Windows: the part that asks
// Windows is in display_topology.cpp.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "desktop/widget_stack_group.h"

namespace dx {
struct TopologyMonitor {
    std::wstring path; // Device interface path. It goes into the key only as a part of the hash.
    int width{},height{};
    unsigned dpi{};
    bool primary{};
};
struct TopologyWidget {
    std::wstring id; // Of a built-in widget its own, of a plugin's topologyWidgetId().
    std::wstring monitor;
    int x{},y{},width{},height{}; // A built-in widget has no size of its own here: 0.
    bool visible{true};
    bool automatic{}; // Only of a built-in widget: it stands in the corner instead of at x, y.
    int corner{};
    std::wstring stackId{}; // As of the widget itself: those of a stack lie on one spot, so both belong together.
    int stackOrder{};
    bool stackActive{true};
    bool operator==(const TopologyWidget&) const=default;
};
struct TopologyProfile {
    std::wstring key;
    std::wstring shellDisplay;
    bool dockAlways{},dockWorkArea{};
    std::vector<TopologyWidget> widgets;
    bool operator==(const TopologyProfile&) const=default;
};
inline constexpr std::size_t topologyProfileLimit=16,topologyWidgetLimit=32,topologyKeyLength=16;

inline std::wstring topologyWidgetId(std::wstring_view plugin,std::wstring_view widget) {
    std::wstring id(plugin);
    id+=L'/';id+=widget;
    return id;
}
inline bool topologyKeyValid(std::wstring_view key) {
    return key.size()==topologyKeyLength&&std::all_of(key.begin(),key.end(),[](wchar_t c){
        return (c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f');
    });
}
// The same for the same displays, in whatever order Windows lists them; fit for the log. Empty while a display cannot
// be told from others, as in the middle of a change: nothing may be saved or restored then.
inline std::wstring topologyKey(const std::vector<TopologyMonitor>& monitors) {
    std::vector<std::wstring> lines;
    for(const auto& monitor:monitors){
        if(monitor.path.empty()||monitor.width<=0||monitor.height<=0)return {};
        std::wstring line;
        for(const wchar_t c:monitor.path)line+=c>=L'A'&&c<=L'Z'?static_cast<wchar_t>(c-L'A'+L'a'):c;
        line+=L'|'+std::to_wstring(monitor.width)+L'x'+std::to_wstring(monitor.height)+L'|'+
            std::to_wstring(monitor.dpi)+(monitor.primary?L"|1\n":L"|0\n");
        lines.push_back(std::move(line));
    }
    if(lines.empty())return {};
    std::sort(lines.begin(),lines.end());
    std::uint64_t hash=14695981039346656037ull; // FNV-1a, 64 bits.
    for(const auto& line:lines)for(const wchar_t c:line)for(const int shift:{0,8}){
        hash^=(static_cast<std::uint32_t>(c)>>shift)&0xffu;
        hash*=1099511628211ull;
    }
    std::wstring key(topologyKeyLength,L'0');
    for(std::size_t i=0;i<key.size();++i)key[key.size()-1-i]=L"0123456789abcdef"[(hash>>(4*i))&15u];
    return key;
}

// The newest comes first; the one that was not used for the longest time makes room.
inline void saveTopologySnapshot(std::vector<TopologyProfile>& profiles,TopologyProfile now) {
    if(!topologyKeyValid(now.key))return;
    if(now.widgets.size()>topologyWidgetLimit)now.widgets.resize(topologyWidgetLimit);
    std::erase_if(profiles,[&](const auto& each){return each.key==now.key;});
    profiles.insert(profiles.begin(),std::move(now));
    if(profiles.size()>topologyProfileLimit)profiles.resize(topologyProfileLimit);
}
// Puts what is kept for the key into current. False, and current as it was, when nothing is kept. A widget that is no
// longer there does not come back, and one that was added since then stays where it is. Stacks come back with the
// places. One that is not kept with them, as by a version before, goes on where its widgets still lie on each other.
inline bool applyTopologySnapshot(std::vector<TopologyProfile>& profiles,std::wstring_view key,TopologyProfile& current) {
    const auto found=std::find_if(profiles.begin(),profiles.end(),[&](const auto& each){return each.key==key;});
    if(found==profiles.end())return false;
    std::rotate(profiles.begin(),found,found+1);
    const auto& kept=profiles.front();
    current.key=kept.key;
    current.shellDisplay=kept.shellDisplay;
    current.dockAlways=kept.dockAlways;
    current.dockWorkArea=kept.dockWorkArea;
    const auto before=current.widgets;
    for(auto& widget:current.widgets){
        const auto place=std::find_if(kept.widgets.begin(),kept.widgets.end(),[&](const auto& each){return each.id==widget.id;});
        if(place!=kept.widgets.end())widget=*place;
        else clearStack(widget);
    }
    const auto placed=current.widgets;
    const auto together=[&](std::size_t a,std::size_t b){
        const auto& one=placed[a];const auto& other=placed[b];
        return a!=b&&before[a].stackId==before[b].stackId&&one.stackId.empty()&&other.stackId.empty()&&one.visible&&
            other.visible&&!one.automatic&&!other.automatic&&one.monitor==other.monitor&&one.x==other.x&&one.y==other.y;
    };
    for(std::size_t i=0;i<placed.size();++i){
        if(before[i].stackId.empty()||!current.widgets[i].stackId.empty())continue;
        std::vector<std::size_t> spot{i};
        for(std::size_t other=i+1;other<placed.size();++other)if(together(i,other))spot.push_back(other);
        if(spot.size()<2)continue;
        // The name may be that of a stack that is kept, or of the other half of this one at another place.
        auto name=before[i].stackId;
        if(std::any_of(current.widgets.begin(),current.widgets.end(),[&](const auto& each){return each.stackId==name;}))
            name=newStackId(current.widgets);
        for(const auto member:spot){
            auto& widget=current.widgets[member];
            widget.stackId=name;widget.stackOrder=before[member].stackOrder;widget.stackActive=before[member].stackActive;
        }
    }
    normalizeStacks(current.widgets);
    return true;
}
}

#ifdef _WIN32
struct HMONITOR__;
namespace dx {
struct Config;
// path tells the device interface path of a display (displayDevicePath).
std::vector<TopologyMonitor> connectedMonitors(std::wstring (*path)(HMONITOR__*));
TopologyProfile captureTopology(const Config& config,std::wstring key);
void restoreTopology(const TopologyProfile& from,Config& config);
}
#endif
