// Where the parts of the control centre overview lie, and what it says of connections and plugin actions.
#include "app/panels/control_center.h"
#include "app/panels/control_rows.h"
#include <climits>
#include <cstdio>

namespace {
int failures=0;
void check(bool ok,const char* what) {
    if(!ok){++failures;std::printf("FAIL %s\n",what);}
}
bool apart(const dx::ControlBox& a,const dx::ControlBox& b) {
    return a.x+a.w<=b.x||b.x+b.w<=a.x||a.y+a.h<=b.y||b.y+b.h<=a.y;
}
// The header: the settings button, the store button left of it where there is a store, and the battery left of those.
void header(const dx::ControlLayout& rows,bool store) {
    check(rows.showStore==store,"the store button only where there is a store");
    if(store)check(rows.store.x+rows.store.w<rows.settings.x&&rows.settings.x-rows.store.x-rows.store.w<=8&&
        rows.store.y==rows.settings.y&&rows.store.w==rows.settings.w&&rows.store.h==rows.settings.h,
        "the store button stands left of the settings button");
    const auto& next=store?rows.store:rows.settings;
    if(rows.showBattery){
        check(rows.battery.x+rows.battery.w<next.x&&next.x-rows.battery.x-rows.battery.w<=8&&
            2*rows.battery.y+rows.battery.h==2*next.y+next.h&&rows.battery.w>dx::batteryBody,
            "the battery stands beside the first button of the header, at its middle");
        if(rows.all)check(apart(rows.battery,rows.pluginAll),"the battery keeps clear of the button for every action");
    }
    if(store&&rows.all)check(apart(rows.store,rows.pluginAll),"the store button keeps clear of the button for every action");
}
void layout() {
    for(const bool store:{false,true})
    for(const bool brightness:{false,true})for(const bool battery:{false,true})for(const size_t plugins:{0,1,2,3,4,9}){
        const auto rows=dx::controlLayout(brightness,battery,plugins,INT_MAX,false,store);
        if(store)check(rows==dx::controlLayout(brightness,battery,plugins),"the store button is there by default");
        check(rows.height==dx::controlLayout(brightness,battery,plugins).height,"the store button makes the panel no higher");
        header(rows,store);
        std::vector<dx::ControlBox> shown{rows.settings,rows.network,rows.bluetooth,rows.quick,rows.volume,rows.mute};
        if(store)shown.push_back(rows.store);
        if(brightness)shown.push_back(rows.brightness);
        if(battery)shown.push_back(rows.battery);
        if(plugins)shown.push_back(rows.pluginTitle);
        check(rows.all==(plugins>4)&&rows.showBattery==battery&&rows.cards==std::min<size_t>(plugins,4)&&!rows.allOnTop,"by default nothing gives way");
        if(plugins>4)shown.push_back(rows.pluginAll);
        for(size_t i=0;i<std::min<size_t>(plugins,4);++i)shown.push_back(rows.plugins[i]);
        int bottom=0;
        for(size_t i=0;i<shown.size();++i){
            check(shown[i].x>=rows.side&&shown[i].x+shown[i].w<=rows.width-rows.side,"every part keeps the margin");
            bottom=std::max(bottom,shown[i].y+shown[i].h);
            for(size_t j=0;j<i;++j)check(apart(shown[i],shown[j]),"no part covers another");
        }
        check(rows.height==bottom+rows.side,"the panel ends below its last part");
        for(size_t i=0;i<rows.actions.size();++i){
            const auto& action=rows.actions[i];
            check(action.x>=rows.quick.x&&action.x+action.w<=rows.quick.x+rows.quick.w&&
                action.y>=rows.quick.y&&action.y+action.h<=rows.quick.y+rows.quick.h,"the five circles lie in their group");
            for(size_t j=0;j<i;++j)check(apart(action,rows.actions[j]),"no circle covers another");
        }
        check(rows.mute.y==rows.volume.y&&rows.mute.h==rows.volume.h&&rows.mute.w==rows.mute.h&&
            rows.mute.x>rows.volume.x+rows.volume.w,"the round mute button stands beside the volume");
        if(brightness)check(rows.brightness.x==rows.volume.x&&rows.brightness.h==rows.volume.h&&
            rows.brightness.y>=rows.volume.y+rows.volume.h,"the brightness is a capsule below the volume");
        if(plugins)check(rows.plugins[0].w==rows.network.w&&rows.plugins[0].h==rows.network.h&&
            rows.plugins[0].x==rows.network.x&&rows.plugins[1].x==rows.bluetooth.x,"plugin actions are cards in the columns of the connections");
    }
    const auto height=[](bool brightness,bool battery,size_t plugins){return dx::controlLayout(brightness,battery,plugins).height;};
    check(height(false,false,0)<height(true,false,0),"nothing is kept free for a missing brightness");
    check(height(false,false,0)==height(false,true,0)&&height(true,false,9)==height(true,true,9),"the battery makes the panel no higher");
    check(height(false,false,0)<height(false,false,1),"nor for missing plugins");
    check(height(false,false,1)==height(false,false,2)&&height(false,false,2)<height(false,false,3),"a row of cards at a time");
    check(height(false,false,4)==height(false,false,9),"four cards at most");
    const RECT level{0,0,300,40};
    check(dx::controlLevelAt(level,20)==0&&dx::controlLevelAt(level,150)==50&&dx::controlLevelAt(level,280)==100,"the ends of the range are half a height inside");
    check(dx::controlLevelAt(level,-50)==0&&dx::controlLevelAt(level,900)==100&&dx::controlLevelAt(RECT{0,0,0,40},0)==0,"and hold beyond it");
}
// A low screen: whatever the room below the bar, every part that is shown lies inside the panel, and an
// action without a card can still be reached.
void rooms() {
    constexpr int enough=INT_MAX;
    for(const bool store:{false,true})
    for(const int room:{336,366,398,429,475,506,554,enough})
    for(const bool brightness:{false,true})for(const bool battery:{false,true})for(const size_t plugins:{0,1,2,3,4,5,9}){
        const auto rows=dx::controlLayout(brightness,battery,plugins,room,false,store);
        const auto usual=dx::controlLayout(brightness,battery,plugins,room);
        check(rows.height==usual.height&&rows.cards==usual.cards&&rows.all==usual.all&&rows.allOnTop==usual.allOnTop,
            "low: nothing gives way to the store button");
        header(rows,store);
        auto same=usual;same.showStore=store;if(!store)same.battery.x=287;
        check(rows==same,"low: the store button moves only the battery");
        std::vector<dx::ControlBox> shown{rows.settings,rows.network,rows.bluetooth,rows.quick,rows.volume,rows.mute};
        if(store)shown.push_back(rows.store);
        if(brightness)shown.push_back(rows.brightness);
        if(rows.showBattery)shown.push_back(rows.battery);
        if(plugins&&!rows.allOnTop)shown.push_back(rows.pluginTitle);
        if(rows.all)shown.push_back(rows.pluginAll);
        for(size_t i=0;i<rows.cards&&i<rows.plugins.size();++i)shown.push_back(rows.plugins[i]);
        for(size_t i=0;i<shown.size();++i){
            check(shown[i].x>=rows.side&&shown[i].y>=0&&shown[i].x+shown[i].w<=rows.width-rows.side&&
                shown[i].y+shown[i].h<=rows.height-(shown[i].y<rows.network.y?0:rows.side),"low: every part lies inside the panel");
            for(size_t j=0;j<i;++j)check(apart(shown[i],shown[j]),"low: no part covers another");
        }
        check(rows.height<=room,"low: the panel fits in the room");
        check(rows.cards<=std::min<size_t>(plugins,rows.plugins.size()),"low: no card without an action");
        check(rows.all==(rows.cards<plugins),"low: an action without a card has a way to it, and only then");
        check(!rows.allOnTop||(rows.all&&!rows.cards),"low: the button moves up only where no card is left");
        check(battery==rows.showBattery,"low: no mark for a missing battery");
        if(room==enough)check(rows.showBattery==battery&&rows.cards==std::min<size_t>(plugins,4)&&!rows.allOnTop,
            "with room enough nothing gives way");
    }
    // With the brightness and the battery: what gives way first.
    const auto at=[](int room,size_t plugins=9){return dx::controlLayout(true,true,plugins,room);};
    check(at(554).cards==4&&at(554).height==510,"554 keeps two rows of cards");
    check(at(506).cards==2&&at(475).cards==2&&at(475).height==442,"506 and 475 keep one row");
    check(!at(429).cards&&at(429).all&&!at(429).allOnTop&&at(429).showBattery,"429 keeps the heading and the button");
    check(!at(398).cards&&at(398).all&&!at(398).allOnTop&&at(398).height==374,"so does 398");
    check(at(366).allOnTop&&at(366).height==336&&at(336).allOnTop&&at(336).height==336,"below that the button moves to the top");
    check(at(366,1).allOnTop&&at(366,1).all,"also for a single action");
    check(at(336).showBattery&&dx::controlLayout(true,true,0,336).height==336,"the battery and the levels stay");
}
// The row of scenes stands between the quick actions and the volume, and takes only room that is left over.
void scenes() {
    for(const bool store:{false,true})
    for(const int room:{336,398,475,506,554,INT_MAX})for(const bool brightness:{false,true})for(const size_t plugins:{0,1,4,9}){
        const auto without=dx::controlLayout(brightness,true,plugins,room,false,store),
            rows=dx::controlLayout(brightness,true,plugins,room,true,store);
        header(rows,store);
        check(!without.showScenes,"only where it is asked for");
        check(rows.height<=room&&rows.cards==without.cards&&rows.all==without.all&&rows.allOnTop==without.allOnTop,"scenes: nothing gives way to them");
        if(!rows.showScenes){check(rows==without,"scenes: without the row nothing moves");continue;}
        const int step=rows.height-without.height;
        check(step>=rows.sceneRow.h&&rows.volume.y==without.volume.y+step&&rows.mute.y==rows.volume.y&&
            rows.brightness.y==without.brightness.y+step,"scenes: what is below moves down by the row");
        std::vector<dx::ControlBox> shown{rows.settings,rows.battery,rows.network,rows.bluetooth,rows.quick,rows.sceneRow,rows.volume,rows.mute};
        if(store)shown.push_back(rows.store);
        if(brightness)shown.push_back(rows.brightness);
        if(plugins)shown.push_back(rows.pluginTitle);
        if(rows.all)shown.push_back(rows.pluginAll);
        for(size_t i=0;i<rows.cards;++i)shown.push_back(rows.plugins[i]);
        for(size_t i=0;i<shown.size();++i){
            check(shown[i].y+shown[i].h<=rows.height-rows.side,"scenes: every part lies inside the panel");
            for(size_t j=0;j<i;++j)check(apart(shown[i],shown[j]),"scenes: no part covers another");
        }
        int right=rows.sceneRow.x;
        for(const auto& pill:rows.scenes){
            check(pill.x==right&&pill.y==rows.sceneRow.y&&pill.h==rows.sceneRow.h&&pill.w>=56,"scenes: side by side and wide enough");
            right=pill.x+pill.w;
        }
        check(right==rows.sceneRow.x+rows.sceneRow.w,"scenes: they fill the row");
    }
    {
        const auto plain=dx::controlLayout(true,true,0,INT_MAX,true),own=dx::controlLayout(true,true,0,INT_MAX,true,true,2);
        check(plain.ownCount==0&&own.ownCount==2&&own.height==plain.height+44&&own.volume.y==plain.volume.y+44&&own.ownRow.y==own.sceneRow.y+44&&
            own.own[0].w+own.own[1].w==own.ownRow.w,"the scenes of the user have a row of their own");
        check(dx::controlLayout(true,true,0,plain.height,true,true,2)==plain,"without room for it that row is left out");
        check(dx::controlLayout(true,true,0,INT_MAX,true,true,99).ownCount==dx::ownSceneMost,"no more than can be saved");
    }
    check(dx::controlLayout(true,true,9,INT_MAX,true).showScenes&&dx::controlLayout(true,true,0,398,true).showScenes&&
        !dx::controlLayout(true,true,0,336,true).showScenes,"scenes: shown wherever there is room");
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
// The wheel asks for more values than a display can take.
void brightnessWrites() {
    dx::WriteTurns writes;
    check(writes.ask(40),"the first value starts the writing");
    check(!writes.ask(41),"none starts beside it");
    check(writes.take()==41,"only the newest is written");
    check(!writes.waiting(),"nothing waits then");
    check(!writes.ask(50)&&!writes.ask(55)&&writes.waiting(),"values during a write wait for it");
    check(writes.take()==55,"and the last one wins");
    check(!writes.take(),"then the writing ends");
    check(writes.ask(60),"the next value starts it anew");
    writes.fail();
    check(!writes.waiting()&&writes.ask(70)&&writes.take()==70,"a failed writing does not block the next");
}
// Displays count their brightness in levels of their own.
void brightnessLevels() {
    for(const auto [least,most]:std::initializer_list<std::pair<DWORD,DWORD>>{{0,100},{0,255},{10,110},{0,1023},{0,63},{0,50},{0,1},{5,9}}){
        check(dx::brightnessLevel(0,least,most)==least&&dx::brightnessLevel(100,least,most)==most,"the ends are the ends");
        if(most-least>=100)for(int percent=0;percent<=100;++percent)
            check(dx::brightnessPercent(dx::brightnessLevel(percent,least,most),least,most)==percent,"a percent comes back as it was");
        else for(DWORD level=least;level<=most;++level)
            check(dx::brightnessLevel(dx::brightnessPercent(level,least,most),least,most)==level,"a level comes back as it was");
    }
    check(dx::brightnessPercent(3,10,110)==0&&dx::brightnessPercent(200,10,110)==100,"a value outside its range is kept in it");
    check(dx::brightnessLevel(-5,0,255)==0&&dx::brightnessLevel(130,0,255)==255,"and so is what is asked for");
    check(dx::brightnessLevel(100,0,0xffffffff)==0xffffffff,"nothing overflows");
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

void battery() {
    const auto of=[](int line,int flag,int percent){
        SYSTEM_POWER_STATUS power{};
        power.ACLineStatus=static_cast<BYTE>(line);power.BatteryFlag=static_cast<BYTE>(flag);
        power.BatteryLifePercent=static_cast<BYTE>(percent);
        return dx::batteryStatus(power);
    };
    check(!of(1,128,255).present()&&!of(1,128,100).present(),"a computer without a battery shows none");
    check(!of(1,255,80).present()&&!of(0,0,255).present(),"nor one that Windows does not know");
    check(of(0,0,47)==dx::BatteryStatus{47,false,false},"on battery");
    check(of(1,8,47)==dx::BatteryStatus{47,true,true}&&of(1,9,82).charging,"charging, whatever else the flags tell");
    check(of(1,1,80)==dx::BatteryStatus{80,true,false},"plugged in at a limit is not charging");
    check(!of(0,8,47).charging&&!of(255,8,47).plugged,"no charging without the mains");
    check(of(0,4,0).present()&&of(0,1,100).percent==100,"both ends of the charge are shown");
    for(const int wide:{1,2,42,63,84}){
        check(dx::batteryFill(0,wide)==0&&dx::batteryFill(-1,wide)==0&&dx::batteryFill(100,wide)==wide,"empty and full");
        for(int percent=1;percent<=100;++percent){
            const int now=dx::batteryFill(percent,wide);
            check(now>0&&now<=wide&&now>=dx::batteryFill(percent-1,wide),"the fill follows the charge inside the mark");
        }
    }
    check(dx::batteryFill(50,84)==42,"half is half");
}

int main() {
    layout();
    battery();
    rooms();
    scenes();
    connections();
    radioReads();
    brightnessWrites();
    brightnessLevels();
    actions();
    if(!failures)std::puts("ok");
    return failures?1:0;
}
