// Each official sample ends when the application does, while its widgets and panel are still on screen.
// The application closes without hiding them first; the CLI's smoke hides them, so it cannot show this.
#include "plugins/plugin_host.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

namespace {
std::wstring hostVersion(int major, int minor, int patch, int build) {
    return std::to_wstring(major) + L'.' + std::to_wstring(minor) + L'.' +
        std::to_wstring(patch) + L'.' + std::to_wstring(build);
}
// What the monitors show in place of a figure they do not have yet.
bool waiting(const dx::ViewNode& node) {
    return node.text==L"計測中"||std::any_of(node.children.begin(),node.children.end(),waiting);
}
// A widget that was hidden behind a window and is seen again shows what it showed, not that it has nothing yet.
// In a process of its own, which is given long to answer and much memory: what is checked here is what it draws,
// and a loaded or instrumented machine can miss the host's limits for any program. With AddressSanitizer the GPU
// sample passes the 256 MiB a plugin is given while it reads the counters.
bool keepsItsFigure(const dx::PluginManifest& manifest,const std::wstring& widget) {
    dx::PluginLimits limits;
    limits.requestMs=5000;
    limits.memoryBytes=1024ull*1024*1024;
    dx::PluginProcess plugin(manifest,limits);
    if(!plugin.start()||!plugin.sendWidgetState(widget,true)){
        std::fprintf(stderr,"keep: not shown (%ls)\n",plugin.error().c_str());
        return false;
    }
    std::optional<dx::ViewNode> view;
    // The first figure needs two readings, and opening the counters of the GPU can take a while.
    for(int attempt=0;attempt<75;++attempt){
        view=plugin.renderWidget(widget);
        if(!view||!waiting(*view))break;
        Sleep(200);
    }
    if(!view||waiting(*view)||!plugin.sendWidgetState(widget,false)){
        std::fprintf(stderr,"keep: no first figure (view %d, %ls)\n",view?1:0,plugin.error().c_str());
        return false;
    }
    Sleep(500); // The readings have stopped.
    if(!plugin.sendWidgetState(widget,true)){
        std::fprintf(stderr,"keep: not shown again (%ls)\n",plugin.error().c_str());
        return false;
    }
    // Before and after the first reading since its return, which has no figure to give. Opening the counters of the
    // GPU takes longer than reading the processor.
    for(const DWORD wait:{150u,1100u}){
        Sleep(wait);
        view=plugin.renderWidget(widget);
        if(!view||waiting(*view)){
            std::fprintf(stderr,"keep: %lu ms after its return (view %d, %ls)\n",wait,view?1:0,plugin.error().c_str());
            return false;
        }
    }
    plugin.requestStop();
    plugin.waitForExit(5000); // Whether it ends is checked below, for every sample.
    plugin.stop();
    return true;
}

dx::PluginHostInfo alpha8Host() {
    return {hostVersion(0, 1, 0, 8), {L"topbar", L"theme", L"settings", L"panel", L"native-ui", L"widget", L"search",
        L"media-events", L"window-events", L"quick-actions", L"power-events", L"display-events", L"network-events",
        L"app-events"}};
}
dx::PluginHostInfo pre466Host() {
    auto host = alpha8Host();
    for (const wchar_t* feature : {L"view-image", L"view-field", L"view-grid", L"view-chart", L"widget-size",
             L"events-weather", L"data-folder"})
        host.features.emplace_back(feature);
    return host;
}
dx::PluginLimits compatLimits() {
    dx::PluginLimits limits;
    limits.startMs = 5000;
    limits.requestMs = 3000;
    limits.memoryBytes = 1024ull * 1024 * 1024;
    return limits;
}
bool alpha8ViewAllowed(const dx::ViewNode& node) {
    using dx::ViewType;
    if (node.type == ViewType::image || node.type == ViewType::field || node.type == ViewType::grid ||
        node.type == ViewType::chart) return false;
    if (node.type == ViewType::slider && !node.valueShown) return false;
    return std::all_of(node.children.begin(), node.children.end(), alpha8ViewAllowed);
}
bool hasGridRowHeight(const dx::ViewNode& node) {
    if (node.type == dx::ViewType::grid && node.value > 0) return true;
    return std::any_of(node.children.begin(), node.children.end(), hasGridRowHeight);
}
size_t countViewType(const dx::ViewNode& node, dx::ViewType type) {
    size_t count = node.type == type ? 1 : 0;
    for (const auto& child : node.children) count += countViewType(child, type);
    return count;
}
bool layoutFitsWidth(const dx::ViewNode& view, int width) {
    dx::ViewMetrics metrics;
    metrics.measure = [width](const dx::ViewNode& node, int room) {
        const int wanted = std::max(24, static_cast<int>(node.text.size()) * 8 + 16);
        return SIZE{std::min(std::min(width, room), wanted),
            node.type == dx::ViewType::button || node.type == dx::ViewType::toggle ? 34 : 20};
    };
    const auto layout = dx::layoutPluginView(view, width, metrics);
    if (layout.height < 0) return false;
    for (const auto& part : layout.parts) {
        if (part.box.left < 0 || part.box.right > width || part.box.right < part.box.left ||
            part.box.top < 0 || part.box.bottom < part.box.top || part.box.bottom > layout.height)
            return false;
    }
    return true;
}
winrt::Windows::Data::Json::JsonObject sampleWeatherData() {
    using namespace winrt::Windows::Data::Json;
    const auto nowSeconds = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    JsonObject data;
    data.SetNamedValue(L"available", JsonValue::CreateBooleanValue(true));
    data.SetNamedValue(L"city", JsonValue::CreateStringValue(L"見本の市"));
    data.SetNamedValue(L"stale", JsonValue::CreateBooleanValue(false));
    // Omit "updated" so weatherview::cityDate is empty and all 7 days stay visible regardless of system date.
    data.SetNamedValue(L"fetched", JsonValue::CreateNumberValue(static_cast<double>(nowSeconds)));
    data.SetNamedValue(L"temperature", JsonValue::CreateNumberValue(12));
    data.SetNamedValue(L"code", JsonValue::CreateNumberValue(2));
    JsonArray hours;
    for (int hour = 15; hour < 23; ++hour) {
        JsonObject item;
        item.SetNamedValue(L"time", JsonValue::CreateStringValue(std::to_wstring(hour) + L":00"));
        item.SetNamedValue(L"temperature", JsonValue::CreateNumberValue(11));
        item.SetNamedValue(L"code", JsonValue::CreateNumberValue(61));
        hours.Append(item);
    }
    data.SetNamedValue(L"hours", hours);
    JsonArray days;
    for (int day = 25; day < 32; ++day) {
        JsonObject item;
        item.SetNamedValue(L"date", JsonValue::CreateStringValue(L"2026-12-" + std::to_wstring(day)));
        item.SetNamedValue(L"high", JsonValue::CreateNumberValue(15));
        item.SetNamedValue(L"low", JsonValue::CreateNumberValue(8));
        item.SetNamedValue(L"code", JsonValue::CreateNumberValue(3));
        days.Append(item);
    }
    data.SetNamedValue(L"days", days);
    return data;
}
winrt::Windows::Data::Json::JsonObject samplePowerData() {
    using namespace winrt::Windows::Data::Json;
    JsonObject data;
    data.SetNamedValue(L"source", JsonValue::CreateStringValue(L"battery"));
    data.SetNamedValue(L"percent", JsonValue::CreateNumberValue(15));
    data.SetNamedValue(L"resumes", JsonValue::CreateNumberValue(0));
    return data;
}
winrt::Windows::Data::Json::JsonObject sampleNetworkData() {
    using namespace winrt::Windows::Data::Json;
    JsonObject data;
    data.SetNamedValue(L"connectivity", JsonValue::CreateStringValue(L"internet"));
    data.SetNamedValue(L"metered", JsonValue::CreateBooleanValue(true));
    return data;
}
bool checkOlderHosts(const dx::PluginManifest& manifest) {
    using namespace dx;
    const auto alpha8 = alpha8Host();
    if (!pluginUnmetRequirement(manifest, alpha8).empty()) {
        PluginProcess refused(manifest, compatLimits(), {}, alpha8);
        if (refused.start() || refused.errorCode() != PluginError::unsupported || refused.processId()) {
            std::fprintf(stderr, "%ls: alpha.8 host did not refuse unsupported sample\n", manifest.id.c_str());
            return false;
        }
    } else {
        PluginProcess plugin(manifest, compatLimits(), {}, alpha8);
        if (!plugin.start()) {
            std::fprintf(stderr, "%ls: alpha.8 host failed to start (%ls)\n",
                manifest.id.c_str(), plugin.error().c_str());
            return false;
        }
        if (manifest.has(L"events:power")) plugin.sendEvent(L"power.changed", samplePowerData());
        if (manifest.has(L"events:network")) plugin.sendEvent(L"network.changed", sampleNetworkData());
        for (const auto& widget : manifest.widgets) {
            const std::wstring_view requestedStyle = widget.styles.empty() ? std::wstring_view{}
                                                                           : std::wstring_view(widget.styles.back().id);
            if (!plugin.sendWidgetState(widget.id, true)) return false;
            const auto view = plugin.renderWidget(widget.id, {}, widgetPartsRoom(480, 480), requestedStyle);
            if (!view || !alpha8ViewAllowed(*view) ||
                !layoutFitsWidth(*view, widgetPartsRoom(widget.width, widget.height).width)) {
                std::fprintf(stderr, "%ls: alpha.8 widget view failed (%ls)\n",
                    manifest.id.c_str(), plugin.error().c_str());
                return false;
            }
            if (manifest.id == L"io.github.luardex.clock" &&
                (countViewType(*view, ViewType::label) < 1 || countViewType(*view, ViewType::grid) != 0)) {
                std::fprintf(stderr, "%ls: alpha.8 clock view did not fall back as expected\n", manifest.id.c_str());
                return false;
            }
        }
        if (manifest.offers(L"topbar")) {
            const auto items = plugin.render(L"topbar");
            if (!items) return false;
            if (manifest.offers(L"panel")) {
                for (const auto& item : *items) {
                    if (item.panel.empty()) continue;
                    if (!plugin.sendPanelState(item.panel, true)) return false;
                    const auto panelView = plugin.renderPanel(item.panel);
                    if (!panelView || !alpha8ViewAllowed(*panelView) || !layoutFitsWidth(*panelView, 332)) {
                        std::fprintf(stderr, "%ls: alpha.8 panel view failed (%ls)\n",
                            manifest.id.c_str(), plugin.error().c_str());
                        return false;
                    }
                }
            }
        }
        plugin.stop();
    }

    const auto pre466 = pre466Host();
    if (!pluginUnmetRequirement(manifest, pre466).empty()) {
        std::fprintf(stderr, "%ls: pre-#466 host unexpectedly refused sample\n", manifest.id.c_str());
        return false;
    }
    PluginProcess plugin(manifest, compatLimits(), {}, pre466);
    if (!plugin.start()) {
        std::fprintf(stderr, "%ls: pre-#466 host failed to start (%ls)\n", manifest.id.c_str(), plugin.error().c_str());
        return false;
    }
    if (manifest.has(L"events:weather")) plugin.sendEvent(L"weather.changed", sampleWeatherData());
    if (manifest.has(L"events:power")) plugin.sendEvent(L"power.changed", samplePowerData());
    if (manifest.has(L"events:network")) plugin.sendEvent(L"network.changed", sampleNetworkData());
    for (const auto& widget : manifest.widgets) {
        if (!plugin.sendWidgetState(widget.id, true)) return false;
        const std::wstring_view requestedStyle = widget.styles.empty() ? std::wstring_view{}
                                                                       : std::wstring_view(widget.styles.back().id);
        const WidgetRoom rooms[]{
            widgetPartsRoom(120, 48), widgetPartsRoom(widget.width, widget.height), widgetPartsRoom(480, 480)};
        for (size_t i = 0; i < std::size(rooms); ++i) {
            const auto view = plugin.renderWidget(widget.id, {}, rooms[i], requestedStyle);
            if (!view || hasGridRowHeight(*view) || !layoutFitsWidth(*view, rooms[i].width)) {
                std::fprintf(stderr, "%ls: pre-#466 widget view failed at room %zu (%ls)\n",
                    manifest.id.c_str(), i, plugin.error().c_str());
                return false;
            }
            if (i == 1 && manifest.id == L"io.github.luardex.clock" && countViewType(*view, ViewType::label) < 1) {
                std::fprintf(stderr, "%ls: pre-#466 clock did not keep default style\n", manifest.id.c_str());
                return false;
            }
            if (i == 2 && manifest.id == L"io.github.luardex.calendar" && countViewType(*view, ViewType::grid) != 1) {
                std::fprintf(stderr, "%ls: pre-#466 calendar missing grid\n", manifest.id.c_str());
                return false;
            }
            if (i == 2 && manifest.id == L"io.github.luardex.weather" && countViewType(*view, ViewType::grid) != 2) {
                std::fprintf(stderr, "%ls: pre-#466 weather missing grids\n", manifest.id.c_str());
                return false;
            }
        }
    }
    plugin.stop();
    return true;
}
}

int wmain(int argc,wchar_t** argv) {
    using namespace dx;
    winrt::init_apartment();
    int failures=argc<2;
    for(int index=1;index<argc;++index){
        const auto loaded=loadPluginManifest(argv[index]);
        const auto fail=[&](const char* what){
            std::fprintf(stderr,"%ls: %s\n",argv[index],what);
            ++failures;
        };
        if(!loaded.manifest){
            fail("the manifest does not load");
            continue;
        }
        const auto& manifest=*loaded.manifest;
        if(manifest.id.ends_with(L".system-monitor")||manifest.id.ends_with(L".gpu-monitor"))
            if(manifest.widgets.empty()||!keepsItsFigure(manifest,manifest.widgets.front().id))
                fail("lost its figure while it was hidden");
        if(!checkOlderHosts(manifest))fail("failed older-host compatibility checks");
        const PluginLimits limits;
        PluginProcess plugin(manifest,limits);
        if(!plugin.start()){
            fail("did not start");
            continue;
        }
        if(manifest.has(L"events:weather"))plugin.sendEvent(L"weather.changed",sampleWeatherData());
        bool shown=true;
        for(const auto& widget:manifest.widgets)
            shown=shown&&plugin.sendWidgetState(widget.id,true)&&plugin.renderWidget(widget.id);
        if(shown&&!manifest.widgets.empty()){
            if(manifest.id==L"io.github.luardex.calendar"||manifest.id==L"io.github.luardex.weather"){
                const auto large=plugin.renderWidget(manifest.widgets.front().id,{},widgetPartsRoom(480,480));
                if(!large||!hasGridRowHeight(*large))fail("current host did not get taller grid rows");
            }else if(manifest.id==L"io.github.luardex.clock"){
                const auto simple=plugin.renderWidget(manifest.widgets.front().id,{},widgetPartsRoom(240,112),L"simple");
                if(!simple||countViewType(*simple,ViewType::label)!=0||countViewType(*simple,ViewType::grid)!=0)
                    fail("current host did not apply clock simple style");
            }
        }
        if(manifest.offers(L"topbar")){
            const auto items=plugin.render(L"topbar");
            shown=shown&&items;
            if(items&&manifest.offers(L"panel"))for(const auto& item:*items)
                if(!item.panel.empty())
                    shown=shown&&plugin.sendPanelState(item.panel,true)&&plugin.renderPanel(item.panel);
        }
        if(!shown){
            fail("could not be shown");
            continue;
        }
        Sleep(1000); // Long enough for what a sample starts when it is shown to be under way.
        plugin.requestStop();
        // A sample that never ends is what this looks for. The host's shorter grace period is the smoke
        // tests' business, and a loaded machine can miss it for any program.
        const auto asked=GetTickCount64();
        if(!plugin.waitForExit(5000))fail("was still running 5 seconds after being asked to end");
        else std::printf("%ls: ended after %llu ms\n",manifest.id.c_str(),
            static_cast<unsigned long long>(GetTickCount64()-asked));
        plugin.stop();
    }
    if(!failures)std::puts("every sample ended while shown");
    return failures?1:0;
}
