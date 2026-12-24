#pragma once
#include "plugins/plugin_protocol.h"

// What LuardexPluginTool did, step by step, as text or as one JSON object.
namespace dx::tools {
class Report {
public:
    // code is "ok" or the reason of a failure. drawn is what the plugin showed, one part a line.
    void step(std::wstring_view phase,std::wstring_view code,std::wstring_view message={},std::wstring_view drawn={}) {
        using winrt::Windows::Data::Json::JsonValue;
        winrt::Windows::Data::Json::JsonObject record;
        record.SetNamedValue(L"phase",JsonValue::CreateStringValue(winrt::hstring(phase)));
        record.SetNamedValue(L"code",JsonValue::CreateStringValue(winrt::hstring(code)));
        record.SetNamedValue(L"ok",JsonValue::CreateBooleanValue(code==L"ok"));
        record.SetNamedValue(L"message",JsonValue::CreateStringValue(winrt::hstring(message)));
        if(!drawn.empty())record.SetNamedValue(L"drawn",JsonValue::CreateStringValue(winrt::hstring(drawn)));
        steps_.Append(record);
    }
    winrt::Windows::Data::Json::JsonObject result(int exitCode) const {
        using winrt::Windows::Data::Json::JsonValue;
        winrt::Windows::Data::Json::JsonObject all;
        all.SetNamedValue(L"ok",JsonValue::CreateBooleanValue(exitCode==0));
        all.SetNamedValue(L"exitCode",JsonValue::CreateNumberValue(exitCode));
        if(steps_.Size()){
            const auto last=steps_.GetObjectAt(steps_.Size()-1);
            all.SetNamedValue(L"phase",last.GetNamedValue(L"phase"));
            all.SetNamedValue(L"code",last.GetNamedValue(L"code"));
        }
        all.SetNamedValue(L"steps",steps_);
        return all;
    }
    std::wstring text() const {
        std::wstring lines;
        for(const auto& step:steps_){
            const auto record=step.GetObject();
            lines+=record.GetNamedString(L"phase")+L" "+record.GetNamedString(L"code")+L" "+record.GetNamedString(L"message")+L"\n";
            const std::wstring kept(record.GetNamedString(L"drawn",L""));
            for(size_t at=0;at<kept.size();){
                const auto end=std::min(kept.find(L'\n',at),kept.size());
                lines+=L"    "+kept.substr(at,end-at)+L"\n";
                at=end+1;
            }
        }
        return lines;
    }
private:
    winrt::Windows::Data::Json::JsonArray steps_;
};
}
