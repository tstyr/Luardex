#pragma once
#include "plugins/plugin_manager.h"
#include "plugins/plugin_reason.h"

// The line under the switch of one plugin on the settings page. Apart from the page, so that it can also be written
// again in place while the page waits to be made again, such as under words being composed.
namespace dx {
struct PluginRowState {
    std::wstring line;
    bool stopped{}; // By the user, with the button on the page.
    bool limited{}; // No longer started again on its own.
    bool gone{};    // Turned on, and no folder holds it.
};
// listed: a folder gives its manifest. unmet: what that manifest needs and this Luardex lacks. status: of this
// plugin, or null before there is one. placed: a widget of it has a saved place.
inline PluginRowState describePluginRow(bool on,bool listed,std::wstring_view unmet,const PluginStatus* status,
    bool placed) {
    PluginRowState row;
    row.line=L"無効";
    if(!unmet.empty())row.line+=L": "+std::wstring(unmet);
    if(!on)return row;
    row.line=L"起動中";
    if(!status)return row;
    if(status->state==PluginState::running)row.line=L"実行中";
    if(status->state==PluginState::idle)row.line=
        status->hold==PluginHold::budget?L"待機中 (空き待ち): "+describePluginWait(status->hold):
        status->hold==PluginHold::scene?L"休止中: "+describePluginWait(status->hold):
        std::wstring(L"待機中 (オンデマンド)"); // Nothing needs it now; no failure.
    row.stopped=status->state==PluginState::failed&&status->phase==pluginStoppedPhase;
    if(status->state==PluginState::failed)
        row.line=row.stopped?L"停止中（再起動で再開します）":L"停止しました: "+describePluginReason(status->error);
    if(status->state==PluginState::recovering)row.line=L"まもなく再開します: "+describePluginReason(status->error);
    row.limited=status->restartLimited;
    // Nothing to start: the switch still turns it off.
    row.gone=!listed&&status->state==PluginState::failed&&status->hold==PluginHold::missing;
    if(row.gone)row.line=std::wstring(L"見つかりません: 使えるプラグインのフォルダーがありません。オフにできます。")+
        (placed?L"ウィジェットの配置は残ります。":L"");
    return row;
}
}
