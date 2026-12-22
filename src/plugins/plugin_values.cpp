#include "plugins/plugin_values.h"
#include "core/storage.h"
#include "plugins/plugin_manifest.h"

#include <charconv>
#include <fstream>

namespace dx {
using namespace winrt::Windows::Data::Json;
namespace {
constexpr size_t storeBytes=16*1024;

bool accepts(const PluginField& field,const PluginValue& value) {
    if(field.type==PluginField::Type::boolean)return std::holds_alternative<bool>(value);
    if(const auto number=std::get_if<double>(&value)){
        return (field.type==PluginField::Type::number||field.type==PluginField::Type::integer)&&
            std::isfinite(*number)&&*number>=field.low&&*number<=field.high&&
            (field.type!=PluginField::Type::integer||std::trunc(*number)==*number);
    }
    const auto text=std::get_if<std::wstring>(&value);
    if(!text)return false;
    if(field.type==PluginField::Type::choice)return std::find(field.choices.begin(),field.choices.end(),*text)!=field.choices.end();
    return field.type==PluginField::Type::text&&(text->empty()||luardex::wire::itemText(*text,field.maxLength));
}
std::optional<PluginValue> fromJson(const PluginField& field,const IJsonValue& value) {
    PluginValue result;
    switch(value.ValueType()){
    case JsonValueType::Boolean:result=value.GetBoolean();break;
    case JsonValueType::String:result=std::wstring{value.GetString()};break;
    case JsonValueType::Number:result=value.GetNumber();break;
    default:return std::nullopt;
    }
    return accepts(field,result)?std::optional{result}:std::nullopt;
}
IJsonValue toJson(const PluginValue& value) {
    if(const auto text=std::get_if<std::wstring>(&value))return JsonValue::CreateStringValue(*text);
    if(const auto number=std::get_if<double>(&value))return JsonValue::CreateNumberValue(*number);
    return JsonValue::CreateBooleanValue(std::get<bool>(value));
}

fs::path storePath(const fs::path& profile,std::wstring_view directory,const PluginManifest& manifest) {
    return profile.empty()?fs::path{}:profile/directory/(manifest.id+L".json");
}
std::optional<JsonObject> readObject(const fs::path& file) {
    if(file.empty())return std::nullopt;
    std::ifstream in(file,std::ios::binary);
    if(!in)return std::nullopt;
    std::string bytes(storeBytes+1,'\0');
    in.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<size_t>(in.gcount()));
    if(in.bad()||bytes.size()>storeBytes||pluginJsonTooDeep(bytes))return std::nullopt;
    const auto text=pluginWide(bytes);
    JsonObject json{nullptr};
    try{
        if(text&&JsonObject::TryParse(*text,json))return json;
    }catch(const winrt::hresult_error&){}
    return std::nullopt;
}
bool writeObject(const fs::path& file,const JsonObject& json,bool backup) {
    if(file.empty())return false;
    std::error_code error;
    fs::create_directories(file.parent_path(),error);
    const auto bytes=pluginUtf8(std::wstring_view(json.Stringify()));
    return !error&&bytes.size()<=storeBytes&&atomicWrite(file,bytes,backup);
}
JsonArray declaration(std::vector<std::wstring> names) {
    std::sort(names.begin(),names.end());
    JsonArray result;
    for(const auto& name:names)result.Append(JsonValue::CreateStringValue(name));
    return result;
}
JsonObject approval(const PluginManifest& manifest) {
    JsonObject json;
    json.SetNamedValue(L"version",JsonValue::CreateNumberValue(1));
    json.SetNamedValue(L"contributes",declaration(manifest.contributes));
    json.SetNamedValue(L"permissions",declaration(manifest.permissions));
    json.SetNamedValue(L"settings",JsonValue::CreateBooleanValue(manifest.settings.has_value()));
    return json;
}
}

std::optional<PluginSettings> parsePluginSettings(const JsonObject& object) {
    try{
        const auto version=object.GetNamedNumber(L"schemaVersion");
        if(!luardex::wire::integral(version,1,INT_MAX))return std::nullopt;
        PluginSettings result;
        result.version=static_cast<int>(version);
        const auto fields=object.GetNamedArray(L"fields");
        if(!fields.Size()||fields.Size()>pluginFieldLimit)return std::nullopt;
        for(const auto& entry:fields){
            const auto data=entry.GetObject();
            PluginField field;
            field.key=data.GetNamedString(L"key");
            field.label=data.GetNamedString(L"label");
            if(!luardex::wire::buttonId(field.key)||!luardex::wire::itemText(field.label,48)||
                std::any_of(result.fields.begin(),result.fields.end(),[&](const PluginField& other){return other.key==field.key;}))
                return std::nullopt;
            const auto type=data.GetNamedString(L"type");
            if(type==L"boolean")field.type=PluginField::Type::boolean;
            else if(type==L"string"){
                field.type=PluginField::Type::text;
                const auto maxLength=data.HasKey(L"maxLength")?data.GetNamedNumber(L"maxLength"):128;
                if(!luardex::wire::integral(maxLength,1,128))return std::nullopt;
                field.maxLength=static_cast<size_t>(maxLength);
            }else if(type==L"number"||type==L"integer"){
                field.type=type==L"number"?PluginField::Type::number:PluginField::Type::integer;
                if(data.HasKey(L"minimum"))field.low=data.GetNamedNumber(L"minimum");
                if(data.HasKey(L"maximum"))field.high=data.GetNamedNumber(L"maximum");
                if(!std::isfinite(field.low)||!std::isfinite(field.high)||field.low<-1e9||field.high>1e9||field.low>field.high)
                    return std::nullopt;
            }else if(type==L"enum"){
                field.type=PluginField::Type::choice;
                const auto choices=data.GetNamedArray(L"choices");
                if(!choices.Size()||choices.Size()>8)return std::nullopt;
                for(const auto& item:choices){
                    std::wstring choice{item.GetString()};
                    if(!luardex::wire::itemText(choice,32)||
                        std::find(field.choices.begin(),field.choices.end(),choice)!=field.choices.end())return std::nullopt;
                    field.choices.push_back(std::move(choice));
                }
            }else return std::nullopt;
            const auto initial=fromJson(field,data.GetNamedValue(L"default"));
            if(!initial)return std::nullopt;
            field.initial=*initial;
            result.fields.push_back(std::move(field));
        }
        return result;
    }catch(const winrt::hresult_error&){return std::nullopt;}
}

std::optional<PluginValue> readPluginValue(const PluginField& field,std::wstring_view text) {
    PluginValue value;
    if(field.type==PluginField::Type::boolean){
        if(text!=L"true"&&text!=L"false")return std::nullopt;
        value=text==L"true";
    }else if(field.type==PluginField::Type::number||field.type==PluginField::Type::integer){
        const auto bytes=pluginUtf8(text);
        double number{};
        const auto [at,code]=std::from_chars(bytes.data(),bytes.data()+bytes.size(),number);
        if(code!=std::errc{}||at!=bytes.data()+bytes.size())return std::nullopt;
        value=number;
    }else value=std::wstring(text);
    return accepts(field,value)?std::optional{value}:std::nullopt;
}

PluginValues loadPluginValues(const fs::path& profile,const PluginManifest& manifest) {
    if(!manifest.settings)return {};
    PluginValues result;
    for(const auto& field:manifest.settings->fields)result.values.push_back(field.initial);
    const auto file=storePath(profile,L"plugin-settings",manifest);
    if(file.empty())return result;
    const auto merge=[&](const fs::path& path){
        const auto json=readObject(path);
        if(!json)return false;
        try{
            const auto version=json->GetNamedNumber(L"schemaVersion");
            const auto stored=json->GetNamedObject(L"values");
            if(version!=manifest.settings->version)return true; // A new version starts at defaults.
            for(size_t index=0;index<result.values.size();++index){
                const auto& field=manifest.settings->fields[index];
                if(!stored.HasKey(field.key))continue;
                const auto value=fromJson(field,stored.GetNamedValue(field.key));
                if(value)result.values[index]=*value;
                else result.recovered=true;
            }
            return true;
        }catch(const winrt::hresult_error&){return false;}
    };
    if(!merge(file)){
        auto backup=file;
        backup+=L".bak";
        std::error_code error;
        const bool primaryExists=fs::exists(file,error);
        const bool backupUsed=merge(backup);
        result.recovered=result.recovered||primaryExists||backupUsed||static_cast<bool>(error);
    }
    return result;
}
JsonObject pluginValuesEvent(const PluginManifest& manifest,const PluginValues& values) {
    JsonObject event,settings;
    event.SetNamedValue(L"schemaVersion",JsonValue::CreateNumberValue(manifest.settings->version));
    for(size_t index=0;index<values.values.size();++index)
        settings.SetNamedValue(manifest.settings->fields[index].key,toJson(values.values[index]));
    event.SetNamedValue(L"values",settings);
    return event;
}
bool savePluginValues(const fs::path& profile,const PluginManifest& manifest,const std::vector<PluginValue>& values) {
    if(!manifest.settings||manifest.settings->fields.size()!=values.size())return false;
    for(size_t index=0;index<values.size();++index)
        if(!accepts(manifest.settings->fields[index],values[index]))return false;
    const auto file=storePath(profile,L"plugin-settings",manifest);
    const auto previous=readObject(file);
    const bool backup=previous&&previous->HasKey(L"schemaVersion")&&previous->HasKey(L"values")&&
        previous->GetNamedValue(L"schemaVersion").ValueType()==JsonValueType::Number&&
        previous->GetNamedValue(L"values").ValueType()==JsonValueType::Object;
    return writeObject(file,pluginValuesEvent(manifest,{values}),backup);
}

bool pluginApproved(const fs::path& profile,const PluginManifest& manifest) {
    if(profile.empty())return true; // Direct runtime tests and explicit standalone smoke.
    const auto file=storePath(profile,L"plugin-approvals",manifest);
    if(const auto json=readObject(file)){
        try{
            const auto expected=approval(manifest);
            return json->GetNamedNumber(L"version")==1&&
                json->GetNamedBoolean(L"settings")==manifest.settings.has_value()&&
                json->GetNamedArray(L"contributes").Stringify()==expected.GetNamedArray(L"contributes").Stringify()&&
                json->GetNamedArray(L"permissions").Stringify()==expected.GetNamedArray(L"permissions").Stringify();
        }catch(const winrt::hresult_error&){return false;}
    }
    std::error_code error;
    const bool exists=fs::exists(file,error);
    // Existing enabled v0 topbar plugins with the minimal declaration already have consent.
    return !error&&!exists&&!manifest.settings&&manifest.permissions.empty()&&
        manifest.contributes==std::vector<std::wstring>{L"topbar"};
}
bool approvePlugin(const fs::path& profile,const PluginManifest& manifest) {
    return writeObject(storePath(profile,L"plugin-approvals",manifest),approval(manifest),false);
}
JsonObject pluginThemeEvent(const PluginTheme& theme) {
    JsonObject event;
    event.SetNamedValue(L"light",JsonValue::CreateBooleanValue(theme.light));
    event.SetNamedValue(L"highContrast",JsonValue::CreateBooleanValue(theme.highContrast));
    wchar_t rgb[8]{};
    swprintf_s(rgb,L"#%02X%02X%02X",static_cast<unsigned>(GetRValue(theme.accent)),
        static_cast<unsigned>(GetGValue(theme.accent)),static_cast<unsigned>(GetBValue(theme.accent)));
    event.SetNamedValue(L"accent",JsonValue::CreateStringValue(rgb));
    return event;
}
}
