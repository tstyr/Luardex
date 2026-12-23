// Where the parts of the control centre overview lie, and what it says of connections and plugin actions.
#include "app/panels/control_center.h"
#include "app/panels/control_rows.h"
#include <cstdio>

namespace {
int failures=0;
void check(bool ok,const char* what) {
    if(!ok){++failures;std::printf("FAIL %s\n",what);}
}
bool apart(const dx::ControlBox& a,const dx::ControlBox& b) {
    return a.x+a.w<=b.x||b.x+b.w<=a.x||a.y+a.h<=b.y||b.y+b.h<=a.y;
}
void layout() {
    for(const bool brightness:{false,true})for(const bool battery:{false,true})for(const size_t plugins:{0,1,2,3,4,9}){
        const auto rows=dx::controlLayout(brightness,battery,plugins);
        std::vector<dx::ControlBox> shown{rows.network,rows.bluetooth,rows.settings,rows.levels};
        for(const auto& box:rows.actions)shown.push_back(box);
        if(battery)shown.push_back(rows.battery);
        if(plugins)shown.push_back(rows.pluginTitle);
        if(plugins>4)shown.push_back(rows.pluginAll);
        for(size_t i=0;i<std::min<size_t>(plugins,4);++i)shown.push_back(rows.plugins[i]);
        int bottom=0;
        for(size_t i=0;i<shown.size();++i){
            check(shown[i].x>=rows.side&&shown[i].x+shown[i].w<=rows.width-rows.side,"every part keeps the margin");
            bottom=std::max(bottom,shown[i].y+shown[i].h);
            for(size_t j=0;j<i;++j)check(apart(shown[i],shown[j]),"no part covers another");
        }
        check(rows.height==bottom+rows.side,"the panel ends below its last part");
        for(const auto& inner:{rows.mute,rows.volume})
            check(inner.x>=rows.levels.x&&inner.x+inner.w<=rows.levels.x+rows.levels.w&&
                inner.y>=rows.levels.y&&inner.y+inner.h<=rows.levels.y+rows.levels.h,"the volume lies in its group");
        if(brightness)check(rows.brightness.y+rows.brightness.h<=rows.levels.y+rows.levels.h,"and the brightness");
    }
    check(dx::controlLayout(false,false,0).height<dx::controlLayout(true,false,0).height,"nothing is kept free for what is missing");
    check(dx::controlLevelAt(10,110,10)==0&&dx::controlLevelAt(10,110,60)==50&&dx::controlLevelAt(10,110,110)==100,"the ends of the line are 0 and 100");
    check(dx::controlLevelAt(10,110,-50)==0&&dx::controlLevelAt(10,110,900)==100&&dx::controlLevelAt(10,10,10)==0,"and hold beyond it");
}
void connections() {
    dx::RadioStatus radio;
    dx::WifiSnapshot wifi;
    radio.wifi=L"接続済み";
    auto card=dx::networkCard(radio,wifi);
    check(card.status==L"接続済み"&&card.active&&card.bars<0,"until the networks are read Windows' own answer stands");
    wifi.state=dx::WifiState::ready;
    dx::WifiNetwork network;
    network.name=L"Sample";network.signal=80;network.inRange=network.connected=true;
    wifi.networks={network};
    card=dx::networkCard(radio,wifi);
    check(card.status==L"Sample"&&card.active&&card.bars==3,"the name and the strength of the joined network");
    wifi.networks[0].connected=false;wifi.networks[0].connecting=true;
    card=dx::networkCard(radio,wifi);
    check(card.status==L"接続しています…"&&!card.active,"joining is not joined");
    wifi.networks.clear();
    check(dx::networkCard(radio,wifi).status==L"未接続","an older answer does not outlive the connection");
    // Location refused: neither the networks around nor the link are told, only the saved ones.
    wifi.denied=true;
    network.name=L"Saved";network.inRange=network.connected=false;
    wifi.networks={network};
    card=dx::networkCard(radio,wifi);
    check(card.status==L"接続済み"&&card.active&&card.bars<0,"what Windows told stands where the networks are kept back");
    radio.wifi=L"未接続";
    card=dx::networkCard(radio,wifi);
    check(card.status==L"未接続"&&!card.active,"whichever it told");
    radio.wifi=L"接続済み";
    wifi.networks[0].connecting=true;
    card=dx::networkCard(radio,wifi);
    check(card.status==L"接続しています…"&&!card.active,"joining is told all the same");
    wifi.networks[0].connecting=false;wifi.networks[0].connected=true;
    check(dx::networkCard(radio,wifi).status==L"Saved","and so is a joined network that is known");
    wifi.denied=false;wifi.networks.clear();
    wifi.state=dx::WifiState::off;
    card=dx::networkCard(radio,wifi);
    check(card.status==L"オフ"&&!card.active,"off");
    radio.ethernet=L"接続済み";
    card=dx::networkCard(radio,wifi);
    check(card.caption==L"イーサネット"&&card.active&&card.glyph==dx::ui::Glyph::ethernet,"a computer on a cable");
    radio.bluetooth=L"オン";
    check(dx::bluetoothCard(radio).active,"Bluetooth on");
    radio.bluetooth=L"オフ";
    check(!dx::bluetoothCard(radio).active&&dx::bluetoothCard(radio).status==L"オフ","Bluetooth off");
}
// The radios are read again on the way back to the overview, without one reading beside another.
void radioReads() {
    dx::ReadTurns reads;
    check(reads.ask(),"the first request starts a reading");
    check(!reads.ask()&&!reads.ask(),"none starts beside it");
    check(reads.done(),"it goes round once more for what was asked meanwhile");
    check(!reads.done(),"once, however often it was asked");
    check(reads.ask(),"the next request starts anew");
    check(!reads.done()&&reads.ask(),"and so does one after a quiet reading");
    check(!reads.ask(),"under way again");
    reads.fail();
    check(reads.ask(),"a reading that failed does not block the next");
}
void actions() {
    dx::PluginQuickAction a;
    a.plugin=L"one";a.pluginName=L"One";a.id=L"x";a.label=L"Start";a.description=L"What it does";
    auto b=a;b.plugin=L"two";b.pluginName=L"Two";
    auto c=b;c.id=L"y";
    std::vector actions{a,b,c};
    check(dx::quickActionKey(a)!=dx::quickActionKey(b),"the same id in two plugins are two actions");
    check(dx::quickActionLine(a)==L"One","at rest the tile names the plugin");
    auto next=actions;
    next[0].state=dx::PluginQuickActionState::running;
    check(dx::quickActionLine(next[0])==L"実行しています…","running");
    check(dx::sameQuickActions(actions,next),"a state keeps the tiles");
    next[0].state=dx::PluginQuickActionState::ready;next[0].message=L"Done";
    check(dx::quickActionLine(next[0])==L"Done","the answer");
    next[1].enabled=false;
    check(dx::quickActionLine(next[1])==L"使用できません","one that cannot run says so");
    const auto rows=dx::quickActionRows(next);
    int headings=0,items=0;
    for(const auto& row:rows){
        headings+=row.kind==dx::ListRow::Kind::heading;
        items+=row.kind==dx::ListRow::Kind::item;
        if(row.key==dx::quickActionKey(next[1]))check(row.action.empty()&&row.quiet,"and has no button");
        if(row.key==L"message\n"+dx::quickActionKey(next[0]))check(row.name==L"Done"&&row.below,"the answer stands below its row");
    }
    check(headings==2&&items==3,"one heading for every plugin");
    next.pop_back();
    check(!dx::sameQuickActions(actions,next),"one less");
    check(dx::quickActionRows({}).empty(),"none");
}
}

int main() {
    layout();
    connections();
    radioReads();
    actions();
    if(!failures)std::puts("ok");
    return failures?1:0;
}
