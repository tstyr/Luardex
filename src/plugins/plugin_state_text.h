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
    bool placed,bool english=false) {
    PluginRowState row;
    const auto say=[english](const wchar_t* japanese,const wchar_t* other){return std::wstring(english?other:japanese);};
    row.line=say(L"無効",L"Off");
    if(!unmet.empty())row.line+=L": "+(english?describePluginReasonEnglish(unmet):std::wstring(unmet));
    if(!on)return row;
    row.line=say(L"起動中",L"Starting");
    if(!status)return row;
    if(status->state==PluginState::running)row.line=say(L"実行中",L"Running");
    if(status->state==PluginState::idle)row.line=
        status->hold==PluginHold::budget?say(L"待機中 (空き待ち): ",L"Waiting: ")+describePluginWait(status->hold,english):
        status->hold==PluginHold::scene?say(L"休止中: ",L"Paused: ")+describePluginWait(status->hold,english):
        say(L"待機中 (オンデマンド)",L"Idle until needed"); // Nothing needs it now; no failure.
    row.stopped=status->state==PluginState::failed&&status->phase==pluginStoppedPhase;
    if(status->state==PluginState::failed)
        row.line=row.stopped?say(L"停止中（再起動で再開します）",L"Stopped (Restart starts it again)"):
            say(L"停止しました: ",L"Stopped: ")+describePluginReason(status->error,english);
    if(status->state==PluginState::recovering)
        row.line=say(L"まもなく再開します: ",L"Restarting soon: ")+describePluginReason(status->error,english);
    row.limited=status->restartLimited;
    // Nothing to start: the switch still turns it off.
    row.gone=!listed&&status->state==PluginState::failed&&status->hold==PluginHold::missing;
    if(row.gone)row.line=say(L"見つかりません: 使えるプラグインのフォルダーがありません。オフにできます。",
        L"Not found: there is no usable folder for this plugin. You can turn it off.")+
        (placed?say(L"ウィジェットの配置は残ります。",L" The places of its widgets are kept."):std::wstring{});
    return row;
}
}
