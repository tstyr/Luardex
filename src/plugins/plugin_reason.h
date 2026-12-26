#pragma once
#include "plugins/plugin_recovery.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

// Why a plugin stopped, for the person who uses it. The host, the logs and the plugin tool keep the English
// reasons, which authors search for; only what the app shows goes through here.
namespace dx {
inline std::wstring describePluginReason(std::wstring_view reason) {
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
// What a widget says instead of its view while its plugin is not running: the state and the reason on lines of
// their own.
inline std::wstring widgetStopMessage(bool recovering,bool manifest,std::wstring_view reason) {
    (void)manifest;
    return (recovering?L"まもなく再開します\n":L"停止しました\n")+describePluginReason(reason);
}
struct WidgetNotice { std::wstring title,body; };
// The line at the top of such a widget and what goes under it. width and height: the room for the body. wide(text)
// is the width of the line at the top, high(text) the height of the body when wrapped to that width.
template<class Wide,class High>
WidgetNotice widgetNotice(std::wstring_view name,std::wstring_view message,int width,int height,const Wide& wide,
    const High& high) {
    (void)width;(void)height;(void)wide;(void)high;
    return {std::wstring(name),std::wstring(message)};
}
// The line under a plugin's figures on the settings page: how often it failed since the app started and the last
// reason. Empty while it has not failed.
inline std::wstring describePluginFailures(uint64_t count,std::wstring_view last,bool limited) {
    if(last.empty())return {};
    auto line=L"異常 "+std::to_wstring(count)+L" 回 · 直近: "+describePluginReason(last);
    if(limited)line+=L"\n10 分の間に "+std::to_wstring(pluginRestartDelaysMs.size())+
        L" 回まで再開しました。「再起動」を押すまで止めたままにします。";
    return line;
}
}
