#include "plugins/plugin_values.h"
#include "core/storage.h"
#include "plugins/plugin_manifest.h"
#include "plugins/plugin_text.h"
#include "services/weather.h"

#include <bcrypt.h>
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
JsonObject approval(const PluginManifest& manifest,std::wstring_view sha256) {
    JsonObject json;
    // Added to version 1: an older build ignores it, so its approvals keep working after going back.
    json.SetNamedValue(L"sha256",JsonValue::CreateStringValue(sha256));
    // 2: given while the confirmation said that media and window events are sent. One recorded as 1 for such a
    // plugin was given while it said they are not, so it is asked again. 3: likewise for what is typed into the
    // list of apps, which the confirmation left out before.
    const bool told=manifest.has(L"events:media")||manifest.has(L"events:window");
    json.SetNamedValue(L"version",JsonValue::CreateNumberValue(manifest.has(L"launcher:query")?3:told?2:1));
    json.SetNamedValue(L"contributes",declaration(manifest.contributes));
    json.SetNamedValue(L"permissions",declaration(manifest.permissions));
    json.SetNamedValue(L"settings",JsonValue::CreateBooleanValue(manifest.settings.has_value()));
    // Only when widgets are declared, so that other records stay as they were. An approval given before the
    // plugin had them, or by a build that did not record them, is asked for again.
    if(!manifest.widgets.empty()){
        std::vector<std::wstring> widgets;
        for(const auto& widget:manifest.widgets)widgets.push_back(widget.id);
        json.SetNamedValue(L"widgets",declaration(std::move(widgets)));
    }
    // Likewise for quick actions. The label is recorded with the id: it is what the user reads before pressing.
    if(!manifest.quickActions.empty()){
        std::vector<std::wstring> actions;
        for(const auto& action:manifest.quickActions)actions.push_back(action.id+L"="+(action.written.empty()?action.label:action.written));
        json.SetNamedValue(L"quickActions",declaration(std::move(actions)));
    }
    return json;
}
}

std::optional<PluginSettings> parsePluginSettings(const JsonObject& object,std::wstring* problem) {
    // For the author: the key that is read now and what it takes. Nothing that was written is repeated.
    std::wstring where=L".schemaVersion";
    const auto refuse=[&](std::wstring_view takes){
        if(problem)*problem=where+L" "+std::wstring(takes);
        return std::nullopt;
    };
    try{
        const auto version=object.GetNamedNumber(L"schemaVersion");
        if(!luardex::wire::integral(version,1,INT_MAX))return refuse(L"takes a whole number from 1");
        PluginSettings result;
        result.version=static_cast<int>(version);
        where=L".fields";
        const auto fields=object.GetNamedArray(L"fields");
        const auto count=L"takes 1 to "+std::to_wstring(pluginFieldLimit)+L" fields";
        if(!fields.Size()||fields.Size()>pluginFieldLimit)return refuse(count);
        for(const auto& entry:fields){
            const auto here=L".fields["+std::to_wstring(result.fields.size())+L"]";
            where=here;
            const auto data=entry.GetObject();
            PluginField field;
            where=here+L".key";
            field.key=data.GetNamedString(L"key");
            if(!luardex::wire::buttonId(field.key)||
                std::any_of(result.fields.begin(),result.fields.end(),[&](const PluginField& other){return other.key==field.key;}))
                return refuse(L"takes 1 to "+std::to_wstring(luardex::wire::buttonUnits)+
                    L" characters of a-z, 0-9, \".\", \"_\" and \"-\", not that of an earlier field");
            where=here+L".label";
            field.label=data.GetNamedString(L"label");
            if(!luardex::wire::itemText(field.label,48))return refuse(L"takes 1 to 48 characters, without control characters");
            field.label=pluginFieldText(field.label,field.key,L"settings.fields.label",result.textProblem);
            where=here+L".type";
            const auto type=data.GetNamedString(L"type");
            if(type==L"boolean")field.type=PluginField::Type::boolean;
            else if(type==L"string"){
                field.type=PluginField::Type::text;
                where=here+L".maxLength";
                const auto maxLength=data.HasKey(L"maxLength")?data.GetNamedNumber(L"maxLength"):128;
                if(!luardex::wire::integral(maxLength,1,128))return refuse(L"takes a whole number from 1 to 128");
                field.maxLength=static_cast<size_t>(maxLength);
            }else if(type==L"number"||type==L"integer"){
                field.type=type==L"number"?PluginField::Type::number:PluginField::Type::integer;
                where=here+L".minimum";
                if(data.HasKey(L"minimum"))field.low=data.GetNamedNumber(L"minimum");
                where=here+L".maximum";
                if(data.HasKey(L"maximum"))field.high=data.GetNamedNumber(L"maximum");
                if(!std::isfinite(field.low)||!std::isfinite(field.high)||field.low<-1e9||field.high>1e9||field.low>field.high){
                    where=here;
                    return refuse(L"takes \"minimum\" and \"maximum\" from -1000000000 to 1000000000, the smaller first");
                }
            }else if(type==L"enum"){
                field.type=PluginField::Type::choice;
                where=here+L".choices";
                const auto choices=data.GetNamedArray(L"choices");
                if(!choices.Size()||choices.Size()>8)return refuse(L"takes 1 to 8 texts");
                for(const auto& item:choices){
                    where=here+L".choices["+std::to_wstring(field.choices.size())+L"]";
                    std::wstring choice{item.GetString()};
                    if(!luardex::wire::itemText(choice,32)||
                        std::find(field.choices.begin(),field.choices.end(),choice)!=field.choices.end())
                        return refuse(L"takes 1 to 32 characters, without control characters and unlike an earlier choice");
                    field.shownChoices.push_back(pluginFieldText(choice,L"選択肢",L"settings.fields.choices",result.textProblem));
                    field.choices.push_back(std::move(choice));
                }
                // Two choices may read alike once shown. A choice with nothing to take out keeps its own words;
                // the others get a number where needed, so that each can be picked.
                std::vector<std::wstring> taken;
                for(size_t at=0;at<field.choices.size();++at)
                    if(field.shownChoices[at]==field.choices[at])taken.push_back(field.choices[at]);
                for(size_t at=0;at<field.choices.size();++at){
                    if(field.shownChoices[at]==field.choices[at])continue;
                    auto apart=field.shownChoices[at];
                    for(int number=2;std::find(taken.begin(),taken.end(),apart)!=taken.end();++number)
                        apart=field.shownChoices[at]+L" ("+std::to_wstring(number)+L")";
                    taken.push_back(apart);
                    field.shownChoices[at]=std::move(apart);
                }
            }else return refuse(L"takes \"boolean\", \"string\", \"number\", \"integer\" or \"enum\"");
            where=here+L".default";
            const auto initial=fromJson(field,data.GetNamedValue(L"default"));
            if(!initial)return refuse(L"takes a value of the field's type, within its limits");
            field.initial=*initial;
            result.fields.push_back(std::move(field));
        }
        return result;
    }catch(const winrt::hresult_error&){return refuse(L"is missing or of another type");} // What was read last.
}

std::wstring pluginChoiceShown(const PluginField& field,std::wstring_view choice) {
    const auto at=std::find(field.choices.begin(),field.choices.end(),choice);
    return at==field.choices.end()?std::wstring(choice):field.shownChoices[static_cast<size_t>(at-field.choices.begin())];
}
std::wstring pluginChoiceWritten(const PluginField& field,std::wstring_view shown) {
    const auto at=std::find(field.shownChoices.begin(),field.shownChoices.end(),shown);
    return at==field.shownChoices.end()?std::wstring(shown):field.choices[static_cast<size_t>(at-field.shownChoices.begin())];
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
JsonObject pluginSettingsData(const PluginSettings& definition,const std::vector<PluginValue>& values) {
    JsonObject data,settings;
    data.SetNamedValue(L"schemaVersion",JsonValue::CreateNumberValue(definition.version));
    for(size_t index=0;index<definition.fields.size();++index){
        const auto& field=definition.fields[index];
        const bool given=index<values.size()&&accepts(field,values[index]);
        settings.SetNamedValue(field.key,toJson(given?values[index]:field.initial));
    }
    data.SetNamedValue(L"values",settings);
    return data;
}
std::vector<PluginValue> pluginValuesFrom(const PluginSettings& definition,const JsonObject& values) {
    std::vector<PluginValue> result;
    for(const auto& field:definition.fields){
        const auto value=values.HasKey(field.key)?fromJson(field,values.GetNamedValue(field.key)):std::nullopt;
        result.push_back(value?*value:field.initial);
    }
    return result;
}
JsonObject pluginValuesEvent(const PluginManifest& manifest,const PluginValues& values) {
    return pluginSettingsData(*manifest.settings,values.values);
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

PluginEntryFile::PluginEntryFile(const fs::path& entry) {
    file_=CreateFileW(entry.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    BCRYPT_HASH_HANDLE hash{};
    if(file_==INVALID_HANDLE_VALUE||
        !BCRYPT_SUCCESS(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&hash,nullptr,0,nullptr,0,0)))return;
    std::vector<unsigned char> chunk(64*1024);
    unsigned char digest[32]{};
    DWORD read{};
    bool ok=true;
    while((ok=ReadFile(file_,chunk.data(),static_cast<DWORD>(chunk.size()),&read,nullptr)!=0)&&read)
        if(!(ok=BCRYPT_SUCCESS(BCryptHashData(hash,chunk.data(),read,0))))break;
    if(ok&&BCRYPT_SUCCESS(BCryptFinishHash(hash,digest,sizeof(digest),0))){
        for(const auto byte:digest){
            sha256_+=L"0123456789abcdef"[byte>>4];
            sha256_+=L"0123456789abcdef"[byte&15];
        }
    }
    BCryptDestroyHash(hash);
}
PluginEntryFile::~PluginEntryFile() {
    if(file_!=INVALID_HANDLE_VALUE)CloseHandle(file_);
}
bool pluginApproved(const fs::path& profile,const PluginManifest& manifest,std::wstring_view sha256) {
    if(profile.empty())return true; // Direct runtime tests and explicit standalone smoke.
    const auto json=readObject(storePath(profile,L"plugin-approvals",manifest));
    if(!json||sha256.empty())return false;
    try{
        const auto expected=approval(manifest,sha256);
        return json->GetNamedNumber(L"version")==expected.GetNamedNumber(L"version")&&
            json->GetNamedString(L"sha256")==expected.GetNamedString(L"sha256")&&
            json->GetNamedBoolean(L"settings")==manifest.settings.has_value()&&
            json->GetNamedArray(L"contributes").Stringify()==expected.GetNamedArray(L"contributes").Stringify()&&
            json->GetNamedArray(L"permissions").Stringify()==expected.GetNamedArray(L"permissions").Stringify()&&
            (manifest.widgets.empty()||
                json->GetNamedArray(L"widgets").Stringify()==expected.GetNamedArray(L"widgets").Stringify())&&
            (manifest.quickActions.empty()||
                json->GetNamedArray(L"quickActions").Stringify()==expected.GetNamedArray(L"quickActions").Stringify());
    }catch(const winrt::hresult_error&){return false;}
}
bool approvePlugin(const fs::path& profile,const PluginManifest& manifest,std::wstring_view sha256) {
    return !sha256.empty()&&writeObject(storePath(profile,L"plugin-approvals",manifest),approval(manifest,sha256),false);
}
bool revokePluginApproval(const fs::path& profile,std::wstring_view id) {
    if(profile.empty())return false;
    // A folder whose manifest does not load is removed by the id it states, whatever that is. Only a valid id was
    // ever approved, and another one could lead out of the approvals.
    if(!validPluginId(id))return true;
    std::error_code error;
    fs::remove(profile/L"plugin-approvals"/(std::wstring(id)+L".json"),error);
    return !error;
}
// Another program wrote these: cut to a length that fits a message, without control characters.
static std::wstring eventLabel(std::wstring_view value,size_t units) {
    std::wstring text(value.substr(0,units));
    if(!text.empty()&&text.back()>=0xD800&&text.back()<0xDC00)text.pop_back(); // Half of a pair.
    for(auto& c:text)if(c<32||c==127)c=L' ';
    return text;
}
static JsonValue eventText(std::wstring_view value,size_t units) {
    return JsonValue::CreateStringValue(winrt::hstring(eventLabel(value,units)));
}
JsonObject pluginMediaEvent(const PluginMedia& media) {
    const bool present=!media.title.empty();
    JsonObject event;
    event.SetNamedValue(L"state",JsonValue::CreateStringValue(!present?L"none":media.playing?L"playing":L"paused"));
    event.SetNamedValue(L"title",eventText(present?std::wstring_view(media.title):std::wstring_view{},200));
    event.SetNamedValue(L"artist",eventText(present?std::wstring_view(media.artist):std::wstring_view{},200));
    return event;
}
JsonObject pluginForegroundEvent(std::wstring_view app) {
    if(const auto at=app.find_last_of(L"\\/");at!=std::wstring_view::npos)app.remove_prefix(at+1);
    JsonObject event;
    event.SetNamedValue(L"app",eventText(app,128));
    return event;
}
JsonObject pluginPowerEvent(const PluginPower& power) {
    JsonObject event;
    event.SetNamedValue(L"source",JsonValue::CreateStringValue(winrt::hstring(power.source)));
    if(power.percent>=0)event.SetNamedValue(L"percent",JsonValue::CreateNumberValue(std::min(power.percent,100)));
    event.SetNamedValue(L"resumes",JsonValue::CreateNumberValue(static_cast<double>(power.resumes)));
    return event;
}
JsonObject pluginDisplayEvent(const PluginDisplay& display) {
    JsonObject event;
    event.SetNamedValue(L"count",JsonValue::CreateNumberValue(display.count));
    event.SetNamedValue(L"width",JsonValue::CreateNumberValue(display.width));
    event.SetNamedValue(L"height",JsonValue::CreateNumberValue(display.height));
    event.SetNamedValue(L"scale",JsonValue::CreateNumberValue(display.scale));
    return event;
}
JsonObject pluginNetworkEvent(const PluginNetwork& network) {
    JsonObject event;
    event.SetNamedValue(L"connectivity",JsonValue::CreateStringValue(winrt::hstring(network.connectivity)));
    event.SetNamedValue(L"metered",JsonValue::CreateBooleanValue(network.metered));
    return event;
}
namespace {
// Whether text has the shape of pattern, where 0 stands for any digit.
bool shaped(std::wstring_view text,std::wstring_view pattern) {
    return std::equal(text.begin(),text.end(),pattern.begin(),pattern.end(),
        [](wchar_t c,wchar_t wanted){return wanted==L'0'?c>=L'0'&&c<=L'9':c==wanted;});
}
std::optional<int> within(std::optional<int> value,int low,int high) {
    return value&&*value>=low&&*value<=high?value:std::nullopt;
}
std::optional<int> degrees(std::optional<int> value) { return within(value,-100,100); }
std::optional<int> weatherKind(std::optional<int> value) { return within(value,0,99); }
void setNumber(JsonObject& object,const wchar_t* key,std::optional<int> value) {
    if(value)object.SetNamedValue(key,JsonValue::CreateNumberValue(*value));
}
}
PluginWeather pluginWeather(bool inUse,const Forecast& forecast) {
    PluginWeather weather;
    if(!inUse)return weather;
    if(forecast.current.empty()){
        weather.notFound=forecast.notFound;
        return weather;
    }
    weather.available=true;
    weather.stale=forecast.stale;
    weather.city=forecast.place;
    if(shaped(forecast.updated,L"0000-00-00 00:00"))weather.updated=forecast.updated;
    weather.fetched=std::max(0LL,forecast.fetched);
    weather.temperature=degrees(forecast.observation.temperature);
    weather.code=weatherKind(forecast.observation.code);
    for(const auto& day:forecast.days){
        if(weather.days.size()==7)break;
        if(shaped(day.date,L"0000-00-00"))
            weather.days.push_back({day.date,degrees(day.high),degrees(day.low),weatherKind(day.code)});
    }
    for(const auto& hour:forecast.hours){
        if(weather.hours.size()==8)break;
        if(shaped(hour.time,L"00:00"))
            weather.hours.push_back({hour.time,degrees(hour.reading.temperature),weatherKind(hour.reading.code)});
    }
    return weather;
}
JsonObject pluginWeatherEvent(const PluginWeather& weather) {
    JsonObject event;
    event.SetNamedValue(L"available",JsonValue::CreateBooleanValue(weather.available));
    if(!weather.available){
        if(weather.notFound)event.SetNamedValue(L"notFound",JsonValue::CreateBooleanValue(true));
        return event;
    }
    event.SetNamedValue(L"city",eventText(weather.city,100));
    event.SetNamedValue(L"stale",JsonValue::CreateBooleanValue(weather.stale));
    if(!weather.updated.empty())event.SetNamedValue(L"updated",eventText(weather.updated,16));
    if(weather.fetched>0)event.SetNamedValue(L"fetched",JsonValue::CreateNumberValue(static_cast<double>(weather.fetched)));
    setNumber(event,L"temperature",weather.temperature);
    setNumber(event,L"code",weather.code);
    JsonArray days,hours;
    for(const auto& day:weather.days){
        JsonObject each;
        each.SetNamedValue(L"date",eventText(day.date,10));
        setNumber(each,L"high",day.high);
        setNumber(each,L"low",day.low);
        setNumber(each,L"code",day.code);
        days.Append(each);
    }
    for(const auto& hour:weather.hours){
        JsonObject each;
        each.SetNamedValue(L"time",eventText(hour.time,5));
        setNumber(each,L"temperature",hour.temperature);
        setNumber(each,L"code",hour.code);
        hours.Append(each);
    }
    event.SetNamedValue(L"days",days);
    event.SetNamedValue(L"hours",hours);
    return event;
}
std::vector<std::wstring> pluginAppNames(std::vector<std::wstring> paths) {
    // Apply the wire limit before comparing or counting the names.
    for(auto& path:paths){
        const auto at=path.find_last_of(L"\\/");
        path=eventLabel(std::wstring_view(path).substr(at==std::wstring::npos?0:at+1),128);
    }
    std::erase(paths,std::wstring{});
    std::sort(paths.begin(),paths.end());
    paths.erase(std::unique(paths.begin(),paths.end()),paths.end());
    if(paths.size()>pluginAppMax)paths.resize(pluginAppMax);
    return paths;
}
JsonObject pluginAppsEvent(const std::vector<std::wstring>& names) {
    winrt::Windows::Data::Json::JsonArray apps;
    for(const auto& name:pluginAppNames(names))apps.Append(JsonValue::CreateStringValue(winrt::hstring(name)));
    JsonObject event;
    event.SetNamedValue(L"apps",apps);
    return event;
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
