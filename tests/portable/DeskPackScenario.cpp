// The file of a whole desk: what goes in and what never does, what is refused, and what applying and undoing change.
#include "services/desk_pack.h"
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
dx::Config desk() {
    dx::Config config;
    config.light=true;config.tint=3;
    config.video=L"C:\\Users\\somebody\\v.mp4";config.image=L"C:\\Users\\somebody\\i.png";config.city=L"SecretCity";
    config.pins={L"C:\\Users\\somebody\\app.exe"};config.quietNotices={L"SecretApp"};config.shellDisplay=L"SecretDisplay";
    config.plugins={L"notes",L"unplaced"};
    auto& clock=config.widgets[0];
    clock.shown=true;clock.automatic=false;clock.monitor=L"SecretDisplay";clock.x=40;clock.y=60;clock.size=L"large";clock.style=L"accent";
    clock.stackId=L"secret-stack";clock.stackOrder=0;
    dx::PluginWidgetPlacement notes;
    notes.plugin=L"notes";notes.widget=L"main";notes.monitor=L"SecretDisplay";notes.x=40;notes.y=60;notes.width=240;notes.height=160;
    notes.settings=L"{\"text\":\"SecretValue\"}";notes.style=L"small";notes.stackId=L"secret-stack";notes.stackOrder=1;notes.stackActive=false;
    auto hidden=notes;hidden.plugin=L"hiddenplugin";hidden.visible=false;hidden.stackId.clear();
    config.pluginWidgets={notes,hidden};
    return config;
}
}

int main() {
    using namespace dx;
    const auto config=desk();
    const auto pack=exportDeskPack(config,{L"机",{},{}});
    require(pack.widgets.size()==2&&pack.widgets[0].kind==BuiltInWidget::clock&&pack.widgets[1].plugin==L"notes"&&
        pack.widgets[0].stack==1&&pack.widgets[1].stack==1,"only what is shown goes in, with its stack");
    const auto bytes=serializeDeskPack(pack);
    for(const char* secret:{"Secret","secret","somebody","C:","hiddenplugin","unplaced","monitor"})
        require(bytes.find(secret)==std::string::npos,"nothing of the person or the PC goes in");
    ThemePackError why{};
    require(parseDeskPack(bytes,&why)==pack&&why==ThemePackError::none,"the file is read as it was written");
    const auto theme=parseThemePack(bytes);
    require(theme&&theme->light==true&&theme->tint==3,"a version that only knows themes can take the look");
    require(!parseDeskPack(serializeThemePack(pack.look),&why)&&why==ThemePackError::version,"a theme alone is no desk");
    require(!parseDeskPack(bytes.substr(0,bytes.size()/2),&why)&&why==ThemePackError::malformed,"half of a file is refused");
    require(!parseDeskPack(std::string(themePackMostBytes+1,' '),&why)&&why==ThemePackError::tooLarge,"a file that is too large is refused");

    Config here;
    here.pins={L"mine.exe"};here.video=L"mine.mp4";here.plugins={L"notes",L"other"};
    PluginWidgetPlacement mine;
    mine.plugin=L"notes";mine.widget=L"main";mine.x=5;mine.width=300;mine.height=200;mine.settings=L"{\"mine\":1}";
    auto other=mine;other.plugin=L"other";
    here.pluginWidgets={mine,other};
    here.widgets[2].shown=true;
    const auto before=here;
    auto undo=applyDeskPack(here,pack);
    require(here.light&&here.tint==3&&here.shows(BuiltInWidget::clock)&&!here.shows(BuiltInWidget::stats),"the look and the widgets are those of the pack");
    const auto& clock=here.widget(BuiltInWidget::clock);
    require(clock.x==40&&clock.y==60&&clock.size==L"large"&&clock.style==L"accent"&&clock.monitor.empty()&&!clock.stackId.empty(),"with their places on the main display");
    require(here.pluginWidgets.size()==2&&here.pluginWidgets[0].x==40&&here.pluginWidgets[0].width==240&&here.pluginWidgets[0].settings==L"{\"mine\":1}"&&
        here.pluginWidgets[0].stackId==clock.stackId&&!here.pluginWidgets[1].visible,"a widget that was there moves with its own settings, and another is hidden");
    require(here.plugins==before.plugins&&here.pins==before.pins&&here.video==before.video,"plugins, pins and the wallpaper stay");
    here.pluginWidgets[0].settings=L"{\"later\":1}";
    revertDeskPack(here,undo);
    require(here.widgets==before.widgets&&here.light==before.light&&here.tint==before.tint&&here.pluginWidgets.size()==2&&
        here.pluginWidgets[0].x==5&&here.pluginWidgets[0].settings==L"{\"later\":1}"&&here.pluginWidgets[1].visible,"going back brings the desk back");

    Config bare;
    require(missingDeskPlugins(pack,bare)==std::vector<std::wstring>{L"notes"}&&missingDeskPlugins(pack,config).empty(),"plugins that are not in use are named");
    undo=applyDeskPack(bare,pack);
    require(bare.plugins.empty()&&bare.pluginWidgets.empty()&&bare.widget(BuiltInWidget::clock).stackId.empty(),
        "no plugin is turned on or placed, and no stack of one is left");
    revertDeskPack(bare,undo);
    require(bare.widgets==Config{}.widgets,"also without plugins it goes back");
    require(describeDeskPack(pack,Config{}).find(L"notes")!=std::wstring::npos,"the question names what is missing");

    const auto odd=parseDeskPack(R"({"themePackVersion":1,"deskVersion":1,"desk":{"widgets":[1,{"kind":"clock","x":1e9,"corner":-4,"opacity":1},
        {"kind":"unknown"},{"plugin":"p"},{"plugin":"../x","widget":"w"},{"plugin":"p","widget":"w","width":9999,"height":-1}]}})");
    require(odd&&odd->widgets.size()==2&&odd->widgets[0].x==32000&&odd->widgets[0].corner==0&&odd->widgets[0].opacity==35&&
        odd->widgets[1].plugin==L"p"&&odd->widgets[1].width==480,"what cannot be used is left out and numbers are kept within their ranges");
    std::string many=R"({"themePackVersion":1,"deskVersion":1,"desk":{"widgets":[)";
    for(int i=0;i<200;++i)many+=std::string(i?",":"")+R"({"kind":"clock"})";
    const auto crowd=parseDeskPack(many+"]}}");
    require(crowd&&crowd->widgets.size()==builtInPlacementLimit,"no more widgets than can be placed");
    require(!parseDeskPack(R"({"themePackVersion":1,"deskVersion":2,"desk":{}})",&why)&&why==ThemePackError::version,"a later desk is refused");
    return 0;
}
