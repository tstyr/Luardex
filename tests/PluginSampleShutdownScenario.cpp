// Each official sample ends when the application does, while its widgets and panel are still on screen.
// The application closes without hiding them first; the CLI's smoke hides them, so it cannot show this.
#include "plugins/plugin_host.h"

#include <algorithm>
#include <cstdio>

namespace {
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
        const PluginLimits limits;
        PluginProcess plugin(manifest,limits);
        if(!plugin.start()){
            fail("did not start");
            continue;
        }
        bool shown=true;
        for(const auto& widget:manifest.widgets)
            shown=shown&&plugin.sendWidgetState(widget.id,true)&&plugin.renderWidget(widget.id);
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
