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
    return !value.empty()&&value.size()<=limit&&
        std::none_of(value.begin(),value.end(),[](wchar_t c){return c<32||c==127;});
}
std::optional<COLORREF> colorValue(std::wstring_view text) {
    if(text.size()!=7||text[0]!=L'#')return std::nullopt;
    unsigned value=0;
    for(const wchar_t c:text.substr(1)){
        if(!iswxdigit(c))return std::nullopt;
        value=value*16+(c<=L'9'?c-L'0':(c|32)-L'a'+10);
    }
    return RGB((value>>16)&255,(value>>8)&255,value&255);
}
bool buttonId(std::wstring_view id) {
    return std::all_of(id.begin(),id.end(),[](wchar_t c){
        return (c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')||c==L'.'||c==L'-'||c==L'_';
    });
}
}

std::optional<std::wstring> pluginWide(std::string_view utf8) {
    if(utf8.empty())return std::wstring{};
    const int size=static_cast<int>(utf8.size());
    const int needed=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),size,nullptr,0);
    if(needed<=0)return std::nullopt;
    std::wstring result(static_cast<size_t>(needed),L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),size,result.data(),needed);
    return result;
}
std::string pluginUtf8(std::wstring_view text) {
    if(text.empty())return {};
    const int size=static_cast<int>(text.size());
    const int needed=WideCharToMultiByte(CP_UTF8,0,text.data(),size,nullptr,0,nullptr,nullptr);
    std::string result(static_cast<size_t>(std::max(0,needed)),'\0');
    WideCharToMultiByte(CP_UTF8,0,text.data(),size,result.data(),needed,nullptr,nullptr);
    return result;
}

bool pluginJsonTooDeep(std::string_view json) {
    int depth=0;
    bool quoted=false,escaped=false;
    for(const char c:json){
        if(quoted){
            if(escaped)escaped=false;
            else if(c=='\\')escaped=true;
            else if(c=='"')quoted=false;
        }else if(c=='"')quoted=true;
        else if(c=='{'||c=='['){if(++depth>pluginJsonDepth)return true;}
        else if(c=='}'||c==']')--depth;
    }
    return false;
}

std::string pluginRequest(int id,std::wstring_view method,const JsonObject& params) {
    auto message=envelope(method,params);
    message.SetNamedValue(L"id",JsonValue::CreateNumberValue(id));
    return line(message);
}
std::string pluginNotification(std::wstring_view method,const JsonObject& params) {
    return line(envelope(method,params));
}

std::optional<PluginMessage> parsePluginMessage(std::string_view bytes) {
    if(bytes.size()>pluginLineBytes||pluginJsonTooDeep(bytes))return std::nullopt;
    const auto wide=pluginWide(bytes);
    if(!wide)return std::nullopt;
    try{
        // TryParse can throw too, for a number that does not fit for one.
        JsonObject object{nullptr};
        if(!JsonObject::TryParse(*wide,object))return std::nullopt;
        if(object.GetNamedString(L"jsonrpc",L"")!=L"2.0")return std::nullopt;
        const bool hasId=object.HasKey(L"id")&&object.GetNamedValue(L"id").ValueType()==JsonValueType::Number;
        PluginMessage message;
        if(hasId)message.id=object.GetNamedNumber(L"id");
        const auto member=[&](const wchar_t* key)->JsonObject{
            if(!object.HasKey(key))return JsonObject{};
            return object.GetNamedObject(key); // Throws for anything but an object.
        };
        if(object.HasKey(L"method")){
            message.method=std::wstring{object.GetNamedString(L"method")};
            if(message.method.empty())return std::nullopt;
            message.kind=hasId?PluginMessage::Kind::request:PluginMessage::Kind::notification;
            message.body=member(L"params");
        }else if(hasId&&object.HasKey(L"result")){
            message.kind=PluginMessage::Kind::response;
            message.body=member(L"result");
        }else if(hasId&&object.HasKey(L"error")){
            message.kind=PluginMessage::Kind::failure;
            message.body=member(L"error");
        }else return std::nullopt;
        return message;
    }catch(const winrt::hresult_error&){return std::nullopt;}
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
                if(!stringField(object,L"text",128,item.text))return refuse(L"invalid text");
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
                if(object.HasKey(L"unit")&&!stringField(object,L"unit",8,item.text))return refuse(L"invalid unit");
            }else if(type==L"button"){
                item.type=PluginItemType::button;
                if(!stringField(object,L"id",32,item.id)||!buttonId(item.id))return refuse(L"invalid button id");
                if(!stringField(object,L"label",32,item.text))return refuse(L"invalid button label");
            }else return refuse(L"unknown item type");
            if(object.HasKey(L"color")){
                std::wstring color;
                if(!stringField(object,L"color",7,color)||!(item.color=colorValue(color)))return refuse(L"invalid color");
            }
            items.push_back(std::move(item));
        }
        return items;
    }catch(const winrt::hresult_error&){return refuse(L"items could not be read");}
}
}
