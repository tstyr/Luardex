// Each official sample ends when the application does, while its widgets and panel are still on screen.
// The application closes without hiding them first; the CLI's smoke hides them, so it cannot show this.
#include "plugins/plugin_host.h"

#include <cstdio>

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
