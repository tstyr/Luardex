#pragma once
// What the overview of the control centre says of the connections and of the actions of plugins, and the list of
// all those actions. No windows here.
#include "app/panels/list_layout.h"
#include "plugins/plugin_manager.h"
#include "services/system_data.h"
#include "services/wifi.h"

namespace dx {
struct ConnectionCard {
    std::wstring caption,status;
    ui::Glyph glyph{};
    int bars{-1};
    bool active{};
    bool operator==(const ConnectionCard&) const=default;
};
inline ConnectionCard networkCard(const RadioStatus& radio,const WifiSnapshot& wifi) {
    if(radio.usesEthernet())return {radio.networkName(),radio.ethernet,ui::Glyph::ethernet,-1,radio.ethernet==L"接続済み"};
    ConnectionCard card{radio.networkName(),radio.wifi,ui::Glyph::wifi,-1,radio.wifi==L"接続済み"};
    if(wifi.state==WifiState::off){card.status=L"オフ";card.active=false;}
    if(wifi.state!=WifiState::ready)return card;
    bool connecting=false;
    for(const auto& network:wifi.networks){
        if(network.connected)return {card.caption,network.name,card.glyph,network.inRange?wifiBars(network.signal):-1,true};
        connecting|=network.connecting;
    }
    // Where Windows keeps the networks to itself, finding no joined one does not mean that there is none.
    if(!connecting&&wifi.denied)return card;
    card.active=false;
    card.status=connecting?L"接続しています…":L"未接続";
    return card;
}
inline ConnectionCard bluetoothCard(const RadioStatus& radio) {
    return {L"Bluetooth",radio.bluetooth,ui::Glyph::bluetooth,-1,radio.bluetooth==L"オン"};
}

inline std::wstring quickActionKey(const PluginQuickAction& action) {return action.plugin+L'\n'+action.id;}
// The small line below the label.
inline std::wstring quickActionLine(const PluginQuickAction& action) {
    if(action.state==PluginQuickActionState::running)return L"実行しています…";
    if(!action.message.empty())return action.message;
    return action.enabled?action.pluginName:L"使用できません";
}
// Whether the same tiles are shown, whatever they say.
inline bool sameQuickActions(const std::vector<PluginQuickAction>& a,const std::vector<PluginQuickAction>& b) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const PluginQuickAction& x,const PluginQuickAction& y){
        return x.plugin==y.plugin&&x.id==y.id&&x.label==y.label;
    });
}
inline std::vector<ListRow> quickActionRows(const std::vector<PluginQuickAction>& actions) {
    std::vector<ListRow> rows;
    const auto note=[&](std::wstring key,const std::wstring& text){
        ListRow row;
        row.kind=ListRow::Kind::note;row.key=std::move(key);row.name=text;row.below=true;
        rows.push_back(std::move(row));
    };
    for(size_t i=0;i<actions.size();++i){
        const auto& action=actions[i];
        if(!i||actions[i-1].plugin!=action.plugin){
            ListRow heading;
            heading.kind=ListRow::Kind::heading;heading.key=L"heading\n"+action.plugin;heading.name=action.pluginName;
            rows.push_back(std::move(heading));
        }
        ListRow row;
        row.key=quickActionKey(action);row.name=action.label;row.glyph=ui::Glyph::apps;row.symbol=action.glyph;
        const bool running=action.state==PluginQuickActionState::running;
        if(running)row.detail=L"実行しています…";
        else if(!action.enabled){row.detail=L"使用できません";row.quiet=true;}
        if(action.enabled)row.action=L"実行";
        rows.push_back(std::move(row));
        if(!running&&!action.message.empty())note(L"message\n"+quickActionKey(action),action.message);
        else if(!action.description.empty())note(L"description\n"+quickActionKey(action),action.description);
    }
    return rows;
}
} // namespace dx
