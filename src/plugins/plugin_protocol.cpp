#include "plugins/plugin_protocol.h"
#include <cwctype>

namespace dx {
using namespace winrt::Windows::Data::Json;
namespace {
std::string line(const JsonObject& message) { return pluginUtf8(std::wstring_view(message.Stringify()))+"\n"; }
JsonObject envelope(std::wstring_view method,const JsonObject& params) {
    JsonObject message;
    message.SetNamedValue(L"jsonrpc",JsonValue::CreateStringValue(L"2.0"));
    message.SetNamedValue(L"method",JsonValue::CreateStringValue(winrt::hstring(method)));
    message.SetNamedValue(L"params",params);
    return message;
}
bool stringField(const JsonObject& object,const wchar_t* key,size_t limit,std::wstring& value) {
    if(!object.HasKey(key)||object.GetNamedValue(key).ValueType()!=JsonValueType::String)return false;
    value=std::wstring{object.GetNamedString(key)};
    return luardex::wire::itemText(value,limit);
}

}

std::optional<std::wstring> pluginWide(std::string_view utf8) { return luardex::wire::wide(utf8); }
std::string pluginUtf8(std::wstring_view text) {
    if(text.empty())return {};
    const int size=static_cast<int>(text.size());
    const int needed=WideCharToMultiByte(CP_UTF8,0,text.data(),size,nullptr,0,nullptr,nullptr);
    std::string result(static_cast<size_t>(std::max(0,needed)),'\0');
    WideCharToMultiByte(CP_UTF8,0,text.data(),size,result.data(),needed,nullptr,nullptr);
    return result;
}

bool pluginJsonTooDeep(std::string_view json) { return luardex::wire::tooDeep(json); }

std::string pluginRequest(int id,std::wstring_view method,const JsonObject& params) {
    auto message=envelope(method,params);
    message.SetNamedValue(L"id",JsonValue::CreateNumberValue(id));
    return line(message);
}
std::string pluginNotification(std::wstring_view method,const JsonObject& params) {
    return line(envelope(method,params));
}

std::optional<PluginMessage> parsePluginMessage(std::string_view bytes) { return luardex::wire::parse(bytes); }

std::optional<std::vector<PluginSearchResult>> parsePluginSearch(const JsonObject& result,std::wstring& error) {
    const auto refuse=[&](const wchar_t* reason)->std::optional<std::vector<PluginSearchResult>>{
        error=reason;return std::nullopt;
    };
    try{
        if(!result.HasKey(L"results")||result.GetNamedValue(L"results").ValueType()!=JsonValueType::Array)
            return refuse(L"result has no results list");
        const auto list=result.GetNamedArray(L"results");
        if(list.Size()>luardex::wire::searchResults)return refuse(L"too many results");
        std::vector<PluginSearchResult> results;
        for(const auto& value:list){
            if(value.ValueType()!=JsonValueType::Object)return refuse(L"result is not an object");
            const auto object=value.GetObject();
            PluginSearchResult found;
            if(!stringField(object,L"id",luardex::wire::buttonUnits,found.id)||!luardex::wire::buttonId(found.id))
                return refuse(L"invalid result id");
            if(std::any_of(results.begin(),results.end(),
                [&](const PluginSearchResult& other){return other.id==found.id;}))return refuse(L"repeated result id");
            if(!stringField(object,L"title",luardex::wire::searchTitleUnits,found.title))return refuse(L"invalid title");
            if(object.HasKey(L"description")&&
                !stringField(object,L"description",luardex::wire::searchNoteUnits,found.note))
                return refuse(L"invalid description");
            if(object.HasKey(L"category")&&!stringField(object,L"category",luardex::wire::labelUnits,found.category))
                return refuse(L"invalid category");
            if(object.HasKey(L"glyph")){
                std::wstring glyph;
                if(!stringField(object,L"glyph",1,glyph)||glyph[0]<0xE000||glyph[0]>0xF8FF)
                    return refuse(L"invalid icon glyph");
                found.glyph=glyph[0];
            }
            results.push_back(std::move(found));
        }
        return results;
    }catch(const winrt::hresult_error&){return refuse(L"results could not be read");}
}
std::optional<std::vector<PluginItem>> parsePluginItems(const JsonObject& result,std::wstring& error) {
    const auto refuse=[&](const wchar_t* reason)->std::optional<std::vector<PluginItem>>{error=reason;return std::nullopt;};
    try{
        if(!result.HasKey(L"items")||result.GetNamedValue(L"items").ValueType()!=JsonValueType::Array)
            return refuse(L"result has no items list");
        const auto list=result.GetNamedArray(L"items");
        if(list.Size()>pluginMaxItems)return refuse(L"too many items");
        std::vector<PluginItem> items;
        for(const auto& value:list){
            if(value.ValueType()!=JsonValueType::Object)return refuse(L"item is not an object");
            const auto object=value.GetObject();
            std::wstring type;
            if(!stringField(object,L"type",16,type))return refuse(L"item has no type");
            PluginItem item;
            if(type==L"text"){
                if(!stringField(object,L"text",luardex::wire::textUnits,item.text))return refuse(L"invalid text");
            }else if(type==L"icon"){
                item.type=PluginItemType::icon;
                // One glyph from the private-use range of the Windows icon fonts.
                if(!stringField(object,L"glyph",1,item.text)||item.text[0]<0xE000||item.text[0]>0xF8FF)
                    return refuse(L"invalid icon glyph");
            }else if(type==L"number"){
                item.type=PluginItemType::number;
                if(!object.HasKey(L"value")||object.GetNamedValue(L"value").ValueType()!=JsonValueType::Number)
                    return refuse(L"number without value");
                item.value=object.GetNamedNumber(L"value");
                if(!std::isfinite(item.value))return refuse(L"number is not finite");
                if(object.HasKey(L"unit")&&!stringField(object,L"unit",luardex::wire::unitUnits,item.text))return refuse(L"invalid unit");
            }else if(type==L"button"){
                item.type=PluginItemType::button;
                if(!stringField(object,L"id",luardex::wire::buttonUnits,item.id)||!luardex::wire::buttonId(item.id))return refuse(L"invalid button id");
                if(!stringField(object,L"label",luardex::wire::labelUnits,item.text))return refuse(L"invalid button label");
                if(object.HasKey(L"panel")&&(!stringField(object,L"panel",luardex::wire::buttonUnits,item.panel)||
                    !luardex::wire::buttonId(item.panel)))return refuse(L"invalid panel id");
                // As for an icon: one glyph from the private-use range of the Windows icon fonts.
                if(object.HasKey(L"glyph")){
                    std::wstring glyph;
                    if(!stringField(object,L"glyph",1,glyph)||glyph[0]<0xE000||glyph[0]>0xF8FF)return refuse(L"invalid button glyph");
                    item.glyph=glyph[0];
                }
            }else return refuse(L"unknown item type");
            if(object.HasKey(L"color")){
                std::wstring color;
                if(!stringField(object,L"color",7,color))return refuse(L"invalid color");
                item.color=luardex::wire::color(color);
                if(!item.color)return refuse(L"invalid color");
            }
            items.push_back(std::move(item));
        }
        return items;
    }catch(const winrt::hresult_error&){return refuse(L"items could not be read");}
}
}
