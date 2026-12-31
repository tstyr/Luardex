#include "services/display_topology.h"
#include "services/config.h"
#include <shellscalingapi.h>

#pragma comment(lib,"shcore.lib")

namespace dx {
static_assert(builtInPlacementLimit+pluginPlacementLimit<=topologyWidgetLimit);

std::vector<TopologyMonitor> connectedMonitors(std::wstring (*path)(HMONITOR)) {
    struct Reading { std::wstring (*path)(HMONITOR); std::vector<TopologyMonitor> monitors; } reading{path,{}};
    const auto whole=EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR handle,HDC,LPRECT,LPARAM value)->BOOL{
        auto& to=*reinterpret_cast<Reading*>(value);
        MONITORINFO info{sizeof(info)};
        TopologyMonitor monitor;
        // One that cannot be read stays in the list without a path, which leaves the whole without a key.
        if(GetMonitorInfoW(handle,&info)){
            UINT across{},down{};
            monitor.path=to.path(handle);
            monitor.width=static_cast<int>(width(info.rcMonitor));
            monitor.height=static_cast<int>(height(info.rcMonitor));
            monitor.primary=(info.dwFlags&MONITORINFOF_PRIMARY)!=0;
            if(SUCCEEDED(GetDpiForMonitor(handle,MDT_EFFECTIVE_DPI,&across,&down)))monitor.dpi=across;
        }
        to.monitors.push_back(std::move(monitor));
        return TRUE;
    },reinterpret_cast<LPARAM>(&reading));
    if(!whole)return {};
    return std::move(reading.monitors);
}

TopologyProfile captureTopology(const Config& config,std::wstring key) {
    TopologyProfile now{std::move(key),config.shellDisplay,config.dockAlways,config.dockWorkArea,{}};
    for(const auto& placed:config.widgets)
        now.widgets.push_back({placed.id,placed.monitor,placed.x,placed.y,0,0,placed.shown,placed.automatic,placed.corner,
            placed.stackId,placed.stackOrder,placed.stackActive});
    for(const auto& placed:config.pluginWidgets)
        now.widgets.push_back({topologyWidgetId(placed.plugin,placed.widget),placed.monitor,placed.x,placed.y,
            placed.width,placed.height,placed.visible,false,0,placed.stackId,placed.stackOrder,placed.stackActive});
    return now;
}

void restoreTopology(const TopologyProfile& from,Config& config) {
    config.shellDisplay=from.shellDisplay;
    config.dockAlways=from.dockAlways;
    config.dockWorkArea=from.dockWorkArea;
    const auto kept=[&](const std::wstring& id){
        const auto found=std::find_if(from.widgets.begin(),from.widgets.end(),[&](const auto& each){return each.id==id;});
        return found==from.widgets.end()?nullptr:&*found;
    };
    const auto stack=[](auto& placed,const TopologyWidget& to){
        placed.stackId=to.stackId;placed.stackOrder=to.stackOrder;placed.stackActive=to.stackActive;
    };
    for(auto& placed:config.widgets)if(const auto* to=kept(placed.id)){
        stack(placed,*to);
        placed.monitor=to->monitor;placed.x=to->x;placed.y=to->y;
        placed.shown=to->visible;placed.automatic=to->automatic;placed.corner=to->corner;
    }
    for(auto& placed:config.pluginWidgets)if(const auto* to=kept(topologyWidgetId(placed.plugin,placed.widget))){
        placed.monitor=to->monitor;placed.x=to->x;placed.y=to->y;placed.visible=to->visible;
        if(to->width>0&&to->height>0){placed.width=to->width;placed.height=to->height;}
        stack(placed,*to);
    }
}
}
