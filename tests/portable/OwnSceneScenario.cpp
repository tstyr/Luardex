// The scenes that the user saves: what goes in, what applying one changes, and when one is due.
#include "services/config.h"
#include "services/own_scene.h"
#include <cstdio>
#include <cstdlib>

// Only the constructor of Config asks for them; the real list looks at what is installed.
namespace dx { std::vector<std::wstring> defaultPins() { return {}; } }

namespace {
void require(bool held,const char* what) {
    if(held)return;
    std::fprintf(stderr,"%s\n",what);
    std::exit(1);
}
}

int main() {
    using namespace dx;
    require(ownSceneName(L"  夜\tの机 \n")==L"夜 の机"&&ownSceneName(L" \n").empty()&&ownSceneName(std::wstring(80,L'a')).size()==ownSceneNameMost,
        "a name is kept on one line and within its length");

    Config config;
    config.light=true;config.tint=2;config.video=L"C:\\a.mp4";config.image=L"C:\\b.png";config.pins={L"one.exe",L"two.exe"};
    config.game=L"game.exe";config.layoutMode=1;config.shellDisplay=L"display";
    config.widgets[0].shown=true;config.widgets[0].automatic=false;config.widgets[0].x=40;
    PluginWidgetPlacement notes;
    notes.plugin=L"notes";notes.widget=L"main";notes.x=10;notes.width=200;notes.height=100;notes.settings=L"{\"secret\":1}";
    config.pluginWidgets={notes};
    const auto day=captureOwnScene(config,L"昼");
    require(day.wallpaper==L"C:\\a.mp4"&&day.pins.size()==2&&day.pluginWidgets.size()==1&&day.at==-1,"what is there now goes in");
    require(ownSceneShown(day,config),"a scene that was just saved is the one that is shown");

    auto changed=config;
    changed.light=false;changed.tint=0;changed.pins.clear();changed.widgets=standardWidgets();changed.layoutMode=3;
    changed.pluginWidgets[0].x=500;changed.pluginWidgets[0].visible=false;changed.pluginWidgets[0].settings=L"{}";
    auto later=notes;later.widget=L"later";
    changed.pluginWidgets.push_back(later);
    require(!ownSceneShown(day,changed),"another desk is not the scene");
    applyOwnScene(day,changed);
    require(changed.light&&changed.tint==2&&changed.pins==config.pins&&changed.widgets==config.widgets,"the look, the Dock and the widgets come back");
    require(changed.pluginWidgets[0].x==10&&changed.pluginWidgets[0].visible&&changed.pluginWidgets[0].settings==L"{}","a widget of a plugin comes back to its place and keeps its own settings");
    require(changed.pluginWidgets.size()==2&&!changed.pluginWidgets[1].visible,"one that was added later is hidden, not removed");
    require(changed.layoutMode==3&&changed.game==L"game.exe"&&changed.shellDisplay==L"display","the profile, the rules and the display stay");
    require(ownSceneShown(day,changed),"then it is the one that is shown");
    changed.pluginWidgets.clear();changed.plugins.clear();
    applyOwnScene(day,changed);
    require(changed.pluginWidgets.empty()&&changed.plugins.empty(),"a scene never adds a plugin or its widget");
    auto other=changed;other.video.clear();other.image=L"C:\\c.png";
    require(!ownSceneShown(day,other),"another wallpaper is another desk");

    std::vector<OwnScene> scenes(3);
    constexpr std::int64_t date=100*1440;
    require(!ownSceneDue(scenes,date,date+600),"without a time none is due");
    scenes[0].at=9*60;scenes[1].at=18*60;
    require(!ownSceneDue(scenes,date+539,date+539)&&ownSceneDue(scenes,date+539,date+540)==0&&!ownSceneDue(scenes,date+540,date+541),"it is due in its minute, once");
    require(ownSceneDue(scenes,date+500,date+1200)==1,"after a sleep only the latest counts");
    require(ownSceneDue(scenes,date+1000,date+1440+60)==1,"also over midnight");
    require(ownSceneDue(scenes,date-9*1440,date+600)==0,"and after days");
    require(!ownSceneDue(scenes,date+600,date+500),"a clock that was set back brings none");
    require(ownSceneTime(540)==L"9:00"&&ownSceneTime(5)==L"0:05"&&ownSceneTime(-1).empty(),"the time is written as a clock shows it");
    return 0;
}
