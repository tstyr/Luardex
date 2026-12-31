// Which scene is in effect, and what is kept for each set of displays.
#include "services/display_topology.h"
#include "services/scene_policy.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace {
int failures=0;
void check(bool ok,const char* what) {
    if(!ok){++failures;std::fprintf(stderr,"FAIL %s\n",what);}
}
using dx::LayoutMode;
using dx::SceneReason;

void profiles() {
    check(static_cast<int>(LayoutMode::regular)==0&&static_cast<int>(LayoutMode::work)==1&&
        static_cast<int>(LayoutMode::game)==2&&static_cast<int>(LayoutMode::simple)==3,"saved numbers keep their meaning");
    check(static_cast<int>(LayoutMode::presentation)==4&&static_cast<int>(LayoutMode::battery)==5,"new ones follow");
    check(dx::layoutNames.size()==6&&dx::layoutNames[3]==L"シンプル"&&dx::layoutNames[4]==L"プレゼン"&&
        dx::layoutNames[5]==L"省電力","each has its name");
    const std::set<LayoutMode> listed(dx::sceneOrder.begin(),dx::sceneOrder.end());
    check(listed.size()==dx::layoutNames.size()&&dx::sceneOrder.front()==LayoutMode::regular,"the switcher lists each once");

    const auto regular=dx::layoutProfile(LayoutMode::regular);
    check(!regular.clockOnly&&!regular.hideBar&&!regular.hideDock&&!regular.autoDock&&!regular.hideWidgets&&
        !regular.pauseVideo&&!regular.quiet&&!regular.privacyShield&&!regular.suspendHeavyPlugins&&!regular.widgetSaver,
        "the regular scene changes nothing");
    const auto work=dx::layoutProfile(LayoutMode::work);
    check(work.autoDock&&!work.hideBar&&!work.hideWidgets&&!work.pauseVideo&&!work.widgetSaver,"work");
    const auto game=dx::layoutProfile(LayoutMode::game);
    check(game.hideBar&&game.hideDock&&game.hideWidgets&&game.pauseVideo&&game.quiet&&game.suspendHeavyPlugins&&
        game.widgetSaver&&!game.privacyShield,"game");
    const auto simple=dx::layoutProfile(LayoutMode::simple);
    check(simple.clockOnly&&simple.hideDock&&simple.hideWidgets&&simple.pauseVideo&&!simple.hideBar&&!simple.widgetSaver,"simple");
    const auto talk=dx::layoutProfile(LayoutMode::presentation);
    check(talk.hideWidgets&&talk.pauseVideo&&talk.quiet&&talk.privacyShield&&talk.suspendHeavyPlugins&&talk.widgetSaver&&
        !talk.hideBar&&!talk.hideDock,"presentation");
    const auto battery=dx::layoutProfile(LayoutMode::battery);
    check(battery.pauseVideo&&battery.suspendHeavyPlugins&&battery.widgetSaver&&!battery.hideWidgets&&!battery.quiet&&
        !battery.hideBar,"battery");
}

void priority() {
    dx::SceneInputs in;
    const auto is=[&](LayoutMode mode,SceneReason reason){return dx::evaluateScene(in)==dx::SceneDecision{mode,reason};};
    check(is(LayoutMode::regular,SceneReason::standard),"nothing special");
    in.battery=true;
    check(is(LayoutMode::battery,SceneReason::battery),"battery before the regular scene");
    for(const auto mode:{LayoutMode::work,LayoutMode::game,LayoutMode::simple}){
        in.app=mode;
        check(is(mode,SceneReason::app),"an app rule before battery");
    }
    in.presentation=true;
    check(is(LayoutMode::presentation,SceneReason::presentation),"a presentation before an app rule");
    for(const auto mode:dx::sceneOrder){
        in.manual=mode;
        check(is(mode,SceneReason::manual),"a lock before everything, the regular scene included");
    }
    // The default profile of the settings, as before there were scenes.
    in={};
    in.base=LayoutMode::work;
    check(is(LayoutMode::work,SceneReason::base),"the default profile");
    in.battery=true;
    check(is(LayoutMode::work,SceneReason::base),"battery does not replace a chosen default");
    in.app=LayoutMode::game;
    check(is(LayoutMode::game,SceneReason::app),"an app rule does");
}

void transitions() {
    constexpr auto settle=dx::SceneSwitch::settleMs;
    const dx::SceneDecision regular{},battery{LayoutMode::battery,SceneReason::battery},
        game{LayoutMode::game,SceneReason::app},lock{LayoutMode::simple,SceneReason::manual};
    dx::SceneSwitch scene;
    check(!scene.update(regular,1000).changed(),"the same scene is no change");
    check(!scene.update(battery,2000).changed()&&scene.mode()==LayoutMode::regular,"a pulled plug waits");
    check(!scene.update(battery,2000+settle-1).changed(),"until it has settled");
    const auto settled=scene.update(battery,2000+settle);
    check(settled.changed()&&settled.from==LayoutMode::regular&&settled.to==LayoutMode::battery&&
        settled.reason==SceneReason::battery,"then it tells from what to what, and why");
    check(!scene.update(battery,9000).changed(),"once");
    check(!scene.update(regular,10000).changed()&&!scene.update(battery,10100).changed()&&
        !scene.update(regular,10000+settle+50).changed()&&scene.mode()==LayoutMode::battery,"a loose plug starts the wait again");
    check(scene.update(game,11000+settle).changed()&&scene.mode()==LayoutMode::game,"an app in front switches at once");
    check(scene.update(battery,11001+settle).changed(),"and so does leaving it");
    check(scene.update(lock,11002+settle).changed()&&scene.mode()==LayoutMode::simple,"a lock switches at once");
    check(scene.update(battery,11003+settle).changed(),"and so does its release");
}

std::wstring key(std::vector<dx::TopologyMonitor> monitors) { return dx::topologyKey(monitors); }

void keys() {
    const dx::TopologyMonitor laptop{L"\\\\?\\DISPLAY#AAA0001#4&1&UID1#{guid}",1920,1200,144,true};
    const dx::TopologyMonitor desk{L"\\\\?\\DISPLAY#BBB0002#4&1&UID2#{guid}",3840,2160,192,false};
    const auto both=key({laptop,desk});
    check(both==key({desk,laptop}),"the order of the list does not count");
    check(both==key({laptop,desk}),"the key stays the same");
    std::set<std::wstring> seen{both,key({laptop}),key({desk})};
    auto other=desk;other.width=2560;other.height=1440;seen.insert(key({laptop,other}));
    other=desk;other.dpi=96;seen.insert(key({laptop,other}));
    other=desk;other.path+=L"x";seen.insert(key({laptop,other}));
    auto first=laptop;first.primary=false;other=desk;other.primary=true;seen.insert(key({first,other}));
    seen.insert(key({laptop,desk,desk}));
    check(seen.size()==8,"another display, size, scale, main display or number is another key");
    other=laptop;for(auto& c:other.path)if(c==L'D')c=L'd';
    check(key({laptop})==key({other}),"the case of a path does not count");
    for(const auto& each:seen)
        check(dx::topologyKeyValid(each)&&each.find(L"display")==std::wstring::npos,"16 hexadecimal digits and nothing of the path");
    // One fixed value: a key that is computed otherwise would lose what is saved. It holds for both sizes of wchar_t.
    check(key({{L"a",1,1,96,true}})==L"c6d4d8962cd2b66c","saved keys stay valid");
    check(key({}).empty(),"no display, no key");
    other=desk;other.path.clear();
    check(key({laptop,other}).empty(),"nor with one that cannot be told from others");
    other=desk;other.width=0;
    check(key({laptop,other}).empty(),"nor with one that is not ready");
    check(!dx::topologyKeyValid(L"")&&!dx::topologyKeyValid(L"0123456789ABCDEF")&&!dx::topologyKeyValid(L"0123456789abcde/"),
        "anything else is no key");
}

std::wstring numbered(size_t number) {
    auto text=std::to_wstring(number);
    return std::wstring(dx::topologyKeyLength-text.size(),L'0')+text;
}

// A stack belongs to the places: its members lie on one spot, and only one of them is seen.
void stacks() {
    const dx::TopologyWidget clock{L"clock-1",L"",10,10,0,0,true,false,1},weather{L"weather-1",L"",400,10,0,0,true,false,1};
    const auto stacked=[](dx::TopologyWidget widget,int order,bool front){
        widget.x=70;widget.y=80;widget.stackId=L"stack-1";widget.stackOrder=order;widget.stackActive=front;
        return widget;
    };
    const auto alone=[](const dx::TopologyWidget& widget){return widget.stackId.empty()&&widget.stackActive&&!widget.stackOrder;};
    const dx::TopologyProfile apart{numbered(1),L"",false,false,{clock,weather}};
    const dx::TopologyProfile together{numbered(2),L"",false,false,{stacked(clock,0,true),stacked(weather,1,false)}};
    std::vector<dx::TopologyProfile> kept;
    dx::saveTopologySnapshot(kept,apart);
    dx::saveTopologySnapshot(kept,together);
    auto now=together;
    check(dx::applyTopologySnapshot(kept,apart.key,now)&&now==apart,"those that stand apart there are all seen again");
    check(dx::applyTopologySnapshot(kept,together.key,now)&&now==together,"and lie on each other again where they did");

    // A version before kept the places without the stacks. Those on one spot stay a stack, the others are none.
    auto former=together;
    for(auto& widget:former.widgets){widget.stackId.clear();widget.stackOrder=0;widget.stackActive=true;}
    former.widgets[0].x=former.widgets[1].x=90;
    kept={former,apart};
    now=together;
    check(dx::applyTopologySnapshot(kept,former.key,now)&&now.widgets[0].x==90&&now.widgets[0].stackId==L"stack-1"&&
        now.widgets[1].stackId==L"stack-1"&&now.widgets[0].stackActive&&!now.widgets[1].stackActive,"a stack without a record stays one");
    now=together;
    check(dx::applyTopologySnapshot(kept,apart.key,now)&&alone(now.widgets[0])&&alone(now.widgets[1]),"but not at two places");

    // One that was added since stays where it is. It is of no stack that is elsewhere now, whatever its name.
    dx::TopologyWidget stats{L"stats-1",L"",500,500,0,0,true,false,1};
    stats.stackId=L"stack-1";stats.stackOrder=1;stats.stackActive=false;
    kept={together,apart};
    now={numbered(1),L"",false,false,{clock,weather,stats}};
    check(dx::applyTopologySnapshot(kept,together.key,now)&&now.widgets[0]==together.widgets[0]&&
        now.widgets[1]==together.widgets[1]&&alone(now.widgets[2]),"an added one joins no stack by its name");

    // Two that were added as a stack stay one, under a name that is free.
    auto calendar=stats;
    calendar.id=L"calendar-1";calendar.stackOrder=0;calendar.stackActive=true;
    now={numbered(1),L"",false,false,{clock,weather,stats,calendar}};
    check(dx::applyTopologySnapshot(kept,together.key,now)&&now.widgets[0]==together.widgets[0]&&
        now.widgets[1]==together.widgets[1]&&now.widgets[2].stackId==L"stack-2"&&now.widgets[3].stackId==L"stack-2"&&
        !now.widgets[2].stackActive&&now.widgets[3].stackActive,"an added stack stays one");

    // One stack that lies at two places there becomes two, and one of each is seen.
    now={numbered(1),L"",false,false,{stacked(clock,0,true),stacked(weather,1,false),stacked(stats,2,false),stacked(calendar,3,false)}};
    former=now;
    former.key=numbered(3);
    for(auto& widget:former.widgets){widget.stackId.clear();widget.stackOrder=0;widget.stackActive=true;}
    former.widgets[2].x=former.widgets[3].x=300;
    kept={former};
    check(dx::applyTopologySnapshot(kept,former.key,now)&&now.widgets[0].stackId==now.widgets[1].stackId&&
        now.widgets[2].stackId==now.widgets[3].stackId&&!now.widgets[2].stackId.empty()&&
        now.widgets[0].stackId!=now.widgets[2].stackId&&now.widgets[0].stackActive&&!now.widgets[1].stackActive&&
        now.widgets[2].stackActive!=now.widgets[3].stackActive,"each place shows one of its own");
}

void snapshots() {
    const dx::TopologyWidget clock{L"clock-1",L"desk",40,50,0,0,true,false,2};
    const dx::TopologyWidget player{dx::topologyWidgetId(L"sample.player",L"main"),L"laptop",10,20,240,120,true};
    const dx::TopologyProfile docked{numbered(1),L"desk",true,true,{clock,player}};
    std::vector<dx::TopologyProfile> kept;
    dx::saveTopologySnapshot(kept,docked);
    check(kept.size()==1&&kept[0]==docked,"kept as it was");

    // On the road: other places, one widget more and one less.
    dx::TopologyProfile now{numbered(2),L"",false,false,{clock,{L"weather-1",L"",7,8,0,0,true,true,1}}};
    now.widgets[0].monitor.clear();now.widgets[0].x=1;now.widgets[0].visible=false;
    const auto road=now;
    check(!dx::applyTopologySnapshot(kept,road.key,now)&&now==road,"displays that are new change nothing");
    dx::saveTopologySnapshot(kept,road);
    check(dx::applyTopologySnapshot(kept,docked.key,now),"back at the desk");
    check(now.key==docked.key&&now.shellDisplay==L"desk"&&now.dockAlways&&now.dockWorkArea&&now.widgets[0]==clock,
        "the places come back");
    check(now.widgets.size()==2&&now.widgets[1]==road.widgets[1],"an added widget stays and a removed one stays away");
    check(dx::applyTopologySnapshot(kept,road.key,now)&&now==road,"and on the road again");

    stacks();

    kept.clear();
    for(size_t i=1;i<=dx::topologyProfileLimit;++i)dx::saveTopologySnapshot(kept,{numbered(i),L"",false,false,{}});
    check(kept.size()==dx::topologyProfileLimit&&kept.front().key==numbered(16)&&kept.back().key==numbered(1),"the newest first");
    check(dx::applyTopologySnapshot(kept,numbered(1),now)&&kept.front().key==numbered(1),"use counts");
    dx::saveTopologySnapshot(kept,{numbered(2),L"again",false,false,{}});
    check(kept.size()==dx::topologyProfileLimit&&kept.front().shellDisplay==L"again","one entry for each key");
    dx::saveTopologySnapshot(kept,{numbered(17),L"",false,false,{}});
    const auto has=[&](size_t number){return std::any_of(kept.begin(),kept.end(),[&](const auto& each){return each.key==numbered(number);});};
    check(kept.size()==dx::topologyProfileLimit&&has(17)&&has(1)&&has(2)&&!has(3),"the one unused for longest makes room");
    const auto before=kept;
    dx::saveTopologySnapshot(kept,{L"",L"",false,false,{}});
    check(kept==before,"nothing is kept without a key");
    dx::saveTopologySnapshot(kept,{numbered(18),L"",false,false,std::vector<dx::TopologyWidget>(dx::topologyWidgetLimit+5)});
    check(kept.front().widgets.size()==dx::topologyWidgetLimit,"the widgets of one are bounded");
}
}

int main() {
    profiles();
    priority();
    transitions();
    keys();
    snapshots();
    if(!failures)std::puts("ok");
    return failures?1:0;
}
