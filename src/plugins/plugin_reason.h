#pragma once
#include "plugins/plugin_recovery.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

// Why a plugin stopped, for the person who uses it. The host, the logs and the plugin tool keep the English
// reasons, which authors search for; only what the app shows goes through here.
namespace dx {
// For the English interface: the host's own words, and in English the reasons that are for the user from the start.
inline std::wstring describePluginReasonEnglish(std::wstring_view reason) {
    constexpr struct {std::wstring_view reason;const wchar_t* text;} known[]{
        {L"再承認が必要です。オフにしてからオンにしてください。",L"It needs your approval again. Turn it off and on."},
        {L"停止中です。「再起動」で再開します。",L"Stopped. Restart starts it again."},
        {L"the manifest changed; verify the plugin and enable it again",
            L"Its contents changed. Check the plugin, then turn it off and on."},
    };
    for(const auto& each:known)if(each.reason==reason)return each.text;
    std::wstring words(reason);
    // As pluginUnmetRequirement() has them, with versions or names of features in between.
    constexpr std::wstring_view newer=L" 以降が必要です（この版は ",lacks=L"この版の Luardex にない機能が必要です: ";
    if(const auto at=reason.find(newer);reason.starts_with(L"Luardex ")&&at!=reason.npos&&reason.ends_with(L"）"))
        return L"Needs "+words.substr(0,at)+L" or later (this is "+
            words.substr(at+newer.size(),words.size()-at-newer.size()-1)+L")";
    if(reason.starts_with(lacks)){
        words=L"Needs features this Luardex does not have: ";
        for(const auto letter:reason.substr(lacks.size()))words+=letter==L'、'?std::wstring(L", "):std::wstring(1,letter);
        return words;
    }
    if(!words.empty()&&words[0]>=L'a'&&words[0]<=L'z'&&!reason.starts_with(L"plugin.json"))
        words[0]=static_cast<wchar_t>(words[0]-L'a'+L'A');
    return words;
}
inline std::wstring describePluginReason(std::wstring_view reason,bool english=false) {
    if(english)return describePluginReasonEnglish(reason);
    // Some reasons are for the user from the start. What follows a colon can come from the plugin itself.
    if(reason.empty()||std::ranges::any_of(reason.substr(0,reason.find(L": ")),
        [](wchar_t each){return each>=0x3040&&each<=0x9fff;}))return std::wstring(reason);
    constexpr struct {std::wstring_view reason;const wchar_t* text;} known[]{
        {L"the plugin exited",L"プラグインのプログラムが終了しました。"},
        {L"the plugin is not running",L"プラグインのプログラムが終了しました。"},
        {L"the plugin did not answer in time",L"時間内に応答がありませんでした。"},
        {L"the plugin was not found in the plugins folder",L"使えるプラグインのフォルダーが見つかりません。"},
        {L"the manifest changed; verify the plugin and enable it again",L"内容が変わりました。確かめてから、オンにし直してください。"},
        {L"too many plugins are turned on",L"同時に使える数を超えています。ほかのプラグインをオフにしてください。"},
        {L"this app has nowhere to show the plugin",L"この版の Luardex には表示する場所がありません。"},
        {L"the plugin speaks another API version",L"この版の Luardex に対応していません。"},
        {L"unsupported apiVersion",L"この版の Luardex に対応していません。"},
        {L"unsupported manifestVersion",L"この版の Luardex に対応していません。"},
        {L"the plugin exceeded its input queue budget",L"送る量が多すぎるため止めました。"},
        {L"the plugin exceeded its output queue budget",L"受け取りが追いつかないため止めました。"},
        {L"plugin.json not found",L"plugin.json がありません。"},
        {L"another folder already uses this id",L"同じ ID のプラグインが別のフォルダーにあります。"},
    };
    for(const auto& each:known)if(each.reason==reason)return each.text;
    // What is left concerns the author: the exact words are what helps.
    const std::wstring words(reason);
    if(reason.starts_with(L"unknown value in ")&&reason.find(L"newer Luardex")!=reason.npos)
        return L"新しい版の Luardex が必要な可能性があります（"+words+L"）";
    if(reason.starts_with(L"the plugin could not be started")||reason==L"pipes unavailable"||reason==L"job object unavailable"||
        reason==L"process attributes unavailable"||reason==L"the plugin worker could not be started"||
        reason==L"the plugin could not be watched"||reason==L"the plugins could not be run")return L"起動できませんでした（"+words+L"）";
    return L"プラグインに誤りがあります（"+words+L"）";
}
// Why a plugin that is enabled and needed waits, or empty while it does not.
inline std::wstring describePluginWait(PluginHold hold,bool english=false) {
    if(hold==PluginHold::budget)return english?L"As many plugins as can run at once are running.":
        L"同時に動かせる数に達しているため、空くまで待っています。";
    if(hold==PluginHold::scene)return english?L"It continues after the current layout profile.":
        L"いまの場面が終わるまで休止しています。";
    return {};
}
// The states a widget gives a plugin that is not running. Each fits the narrowest widget.
inline constexpr std::wstring_view widgetStopped=L"停止しました",widgetRecovering=L"まもなく再開",
    widgetAct=L"設定で確認", // For a fault of the folder, which only the user can put right.
    widgetLimited=L"再開の上限", // Not started again any more on its own: the user can.
    widgetWaiting=L"待機中",widgetPaused=L"休止中"; // No failure: it starts by itself.
// The few words for why a plugin is not running, where the whole reason does not fit. byUser: stopped with the
// button in the settings. limited: started again as often as is allowed.
inline std::wstring_view widgetShortReason(PluginError code,PluginHold hold,bool byUser,bool limited) {
    if(byUser)return L"停止中";
    switch(hold){
    case PluginHold::approval:return L"再承認が必要";
    case PluginHold::missing:return L"見つかりません"; // The folder, or a plugin.json that can be read.
    case PluginHold::changed:return L"内容が変更";
    case PluginHold::tooMany:return L"数の超過";
    case PluginHold::budget:return L"空き待ち";
    case PluginHold::scene:return widgetPaused;
    case PluginHold::none:break;
    }
    if(limited)return widgetLimited;
    switch(code){
    case PluginError::manifest:return L"内容に誤り";
    case PluginError::unsupported:return L"非対応";
    case PluginError::launch:return L"起動失敗";
    case PluginError::rpc: case PluginError::protocol:return L"応答が不正";
    case PluginError::timeout:return L"応答なし";
    case PluginError::exited:return L"異常終了";
    case PluginError::capacity:return L"送りすぎ";
    case PluginError::none:break;
    }
    return widgetStopped;
}
// What a widget says instead of its view while its plugin is not running: the state, the few words and then what
// goes under them, on lines of their own. The restart limit and reapproval also give shorter instructions,
// the longest first and a form feed between them.
inline std::wstring widgetStopMessage(bool recovering,PluginError code,PluginHold hold,bool byUser,bool limited,
    std::wstring_view reason) {
    const bool over=limited&&!recovering&&!byUser&&hold==PluginHold::none;
    const bool approval=!recovering&&!byUser&&hold==PluginHold::approval;
    const auto brief=widgetShortReason(code,hold,byUser,limited);
    std::wstring message(recovering?widgetRecovering:over?widgetLimited:
        hold==PluginHold::budget?widgetWaiting:hold==PluginHold::scene?widgetPaused:approval?brief:code==PluginError::manifest?widgetAct:widgetStopped);
    message+=L'\n';
    message+=brief;
    message+=L'\n';
    auto whole=describePluginReason(reason); // Can hold words of the plugin.
    std::ranges::replace(whole,L'\f',L' ');
    if(approval)return message+whole+L"\f設定でオフ→オン\fオフ→オン";
    if(!over)return message+whole;
    const std::wstring advice=L"もう自動では再開しません。設定で再起動できます。";
    return message+advice+L'\n'+whole+L'\f'+advice+L"\f設定で再起動できます\f設定で再起動";
}
struct WidgetNotice { std::wstring title,body; };
// The line at the top of such a widget, its name and state, and what goes under it. Under it goes the first of the
// message's texts that fits; where none does, the few words; where those do not either, nothing, and the line at
// the top says them in place of the state, except that one starting again by itself keeps saying so. Never a part
// of a sentence, as what to do ends it. width and height: the room for the body.
// A message of one line, as while a widget is loading, is shown as it is.
template<class Wide,class High>
WidgetNotice widgetNotice(std::wstring_view name,std::wstring_view message,int width,int height,const Wide& wide,
    const High& high) {
    const auto split=message.find(L'\n');
    if(split==message.npos)return {std::wstring(name),std::wstring(message)};
    const auto next=message.find(L'\n',split+1); // The few words, then the texts.
    std::wstring state(message.substr(0,split)),body;
    for(size_t at=next+1;;){
        const auto end=message.find(L'\f',at);
        body=message.substr(at,end==message.npos?end:end-at);
        if(end==message.npos||high(body)<=height)break;
        at=end+1;
    }
    if(high(body)>height){
        const auto brief=message.substr(split+1,next-split-1);
        body=brief!=state&&high(brief)<=height?std::wstring(brief):std::wstring{};
        if(body.empty()&&state!=widgetRecovering)state=brief;
    }
    auto title=std::wstring(name)+L" · "+state;
    // The name may be cut short, the state may not.
    if(wide(title)>width)title=state+L" · "+std::wstring(name);
    return {std::move(title),std::move(body)};
}
// The line under a plugin's figures on the settings page: how often it failed since the app started and the last
// reason. Empty while it has not failed.
inline std::wstring describePluginFailures(uint64_t count,std::wstring_view last,bool limited,bool english=false) {
    if(last.empty())return {};
    if(english){
        auto told=L"Failures: "+std::to_wstring(count)+L" · Latest: "+describePluginReasonEnglish(last);
        if(limited)told+=L"\nRestarted "+std::to_wstring(pluginRestartDelaysMs.size())+
            L" times within 10 minutes. It stays stopped until you press Restart.";
        return told;
    }
    auto line=L"異常 "+std::to_wstring(count)+L" 回 · 直近: "+describePluginReason(last);
    if(limited)line+=L"\n10 分の間に "+std::to_wstring(pluginRestartDelaysMs.size())+
        L" 回まで再開しました。「再起動」を押すまで止めたままにします。";
    return line;
}
}
