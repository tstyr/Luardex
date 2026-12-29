#include "tools/plugin_script.h"

namespace dx::tools {
using namespace winrt::Windows::Data::Json;
namespace {
struct Refused { std::wstring reason; };
[[noreturn]] void refuse(std::wstring reason) { throw Refused{std::move(reason)}; }

using Kind=ScriptStep::Kind;
struct Shape {
    std::wstring_view name;
    Kind kind;
    std::wstring_view keys; // Besides "do", each followed by a space.
};
constexpr Shape shapes[]{
    {L"topbar",Kind::topbar,L"contains lacks changes "},
    {L"press",Kind::press,L"id redraw within "},
    {L"panel",Kind::panel,L"id contains lacks changes "},
    {L"close-panel",Kind::closePanel,L"id "},
    {L"widget",Kind::widget,L"id settings size style contains lacks changes "},
    {L"hide-widget",Kind::hideWidget,L"id "},
    {L"use",Kind::use,L"panel widget id value item text committed redraw within "},
    {L"settings",Kind::settings,L"values redraw within "},
    {L"event",Kind::event,L"name data redraw within "},
    {L"search",Kind::search,L"query contains lacks "},
    {L"activate",Kind::activate,L"id redraw within "},
    {L"quick-action",Kind::quickAction,L"id ok contains redraw within "},
    {L"wait",Kind::wait,L"ms redraw within "},
};
bool allows(std::wstring_view keys,std::wstring_view key) {
    const std::wstring word=std::wstring(key)+L" ";
    return keys.starts_with(word)||keys.find(L" "+word)!=std::wstring_view::npos;
}
JsonValueType kindOf(const JsonObject& step,const wchar_t* key) { return step.GetNamedValue(key).ValueType(); }
std::wstring text(const JsonObject& step,const wchar_t* key) {
    if(!step.HasKey(key))refuse(std::wstring(L"\"")+key+L"\" is missing");
    if(kindOf(step,key)!=JsonValueType::String||step.GetNamedString(key).empty())refuse(std::wstring(L"\"")+key+L"\" is not a text");
    return std::wstring(step.GetNamedString(key));
}
bool flag(const JsonObject& step,const wchar_t* key,bool otherwise) {
    if(!step.HasKey(key))return otherwise;
    if(kindOf(step,key)!=JsonValueType::Boolean)refuse(std::wstring(L"\"")+key+L"\" is not true or false");
    return step.GetNamedBoolean(key);
}
DWORD milliseconds(const JsonObject& step,const wchar_t* key) {
    if(kindOf(step,key)!=JsonValueType::Number||!luardex::wire::integral(step.GetNamedNumber(key),1,scriptLongest))
        refuse(std::wstring(L"\"")+key+L"\" is not a number of milliseconds from 1 to "+std::to_wstring(scriptLongest));
    return static_cast<DWORD>(step.GetNamedNumber(key));
}
JsonObject object(const JsonObject& step,const wchar_t* key) {
    if(kindOf(step,key)!=JsonValueType::Object)refuse(std::wstring(L"\"")+key+L"\" is not an object");
    return step.GetNamedObject(key);
}
// One text, or a list of them.
std::vector<std::wstring> texts(const JsonObject& step,const wchar_t* key) {
    std::vector<std::wstring> result;
    if(!step.HasKey(key))return result;
    if(kindOf(step,key)==JsonValueType::String)result.push_back(text(step,key));
    else if(kindOf(step,key)==JsonValueType::Array){
        for(const auto& value:step.GetNamedArray(key)){
            if(value.ValueType()!=JsonValueType::String||value.GetString().empty())refuse(std::wstring(L"\"")+key+L"\" is not a list of texts");
            result.emplace_back(value.GetString());
        }
        if(result.empty())refuse(std::wstring(L"\"")+key+L"\" is empty and would check nothing");
    }else refuse(std::wstring(L"\"")+key+L"\" is not a text or a list of texts");
    return result;
}
// A widget placed at another size than it declares: both sides, within what a manifest may declare.
SIZE placedSize(const JsonObject& step) {
    const auto wrong=[]{
        refuse(L"\"size\" needs \"width\" from "+std::to_wstring(widgetMinWidth)+L" to "+std::to_wstring(widgetMaxWidth)+
            L" and \"height\" from "+std::to_wstring(widgetMinHeight)+L" to "+std::to_wstring(widgetMaxHeight)+L", and nothing else");
    };
    if(kindOf(step,L"size")!=JsonValueType::Object)wrong();
    const auto size=step.GetNamedObject(L"size");
    const auto side=[&](const wchar_t* key,int low,int high){
        if(!size.HasKey(key)||kindOf(size,key)!=JsonValueType::Number||!luardex::wire::integral(size.GetNamedNumber(key),low,high))wrong();
        return static_cast<LONG>(size.GetNamedNumber(key));
    };
    if(size.Size()!=2)wrong();
    return {side(L"width",widgetMinWidth,widgetMaxWidth),side(L"height",widgetMinHeight,widgetMaxHeight)};
}
// The names in the settings have to be declared. A value that does not fit is what the host replaces by the
// default, so a script that has one tests something else than it says.
void known(const JsonObject& values,const std::optional<PluginSettings>& declared,const wchar_t* whose) {
    if(!declared)refuse(std::wstring(whose)+L" declares no settings");
    const auto read=pluginValuesFrom(*declared,values);
    for(const auto& pair:values){
        const std::wstring key{pair.Key()};
        const auto field=std::find_if(declared->fields.begin(),declared->fields.end(),[&](const PluginField& each){return each.key==key;});
        if(field==declared->fields.end())refuse(L"no setting \""+key+L"\" is declared");
        const auto sent=pluginSettingsData(*declared,read).GetNamedObject(L"values").GetNamedValue(key);
        if(sent.Stringify()!=pair.Value().Stringify())refuse(L"the value of the setting \""+key+L"\" does not fit its declaration");
    }
}
ScriptStep readStep(const JsonObject& json,const PluginManifest& manifest) {
    ScriptStep step;
    step.name=text(json,L"do");
    const auto shape=std::find_if(std::begin(shapes),std::end(shapes),[&](const Shape& each){return each.name==step.name;});
    if(shape==std::end(shapes)){
        std::wstring names;
        for(const auto& each:shapes)names+=(names.empty()?L"":L", ")+std::wstring(each.name);
        refuse(L"\"do\" is \""+step.name+L"\" and has to be one of: "+names);
    }
    step.kind=shape->kind;
    for(const auto& pair:json){
        const std::wstring key{pair.Key()};
        if(key!=L"do"&&!allows(shape->keys,key))refuse(L"\""+key+L"\" means nothing here. Keys of \""+step.name+L"\": "+std::wstring(shape->keys));
    }
    step.contains=texts(json,L"contains");
    step.lacks=texts(json,L"lacks");
    step.changes=flag(json,L"changes",false);
    step.redraw=flag(json,L"redraw",false);
    step.within=scriptWait;
    if(json.HasKey(L"within")){
        if(!step.redraw)refuse(L"\"within\" needs \"redraw\": true");
        step.within=milliseconds(json,L"within");
    }
    const auto button=[&](const wchar_t* key){
        auto id=text(json,key);
        if(!luardex::wire::buttonId(id))refuse(std::wstring(L"\"")+key+L"\" is not an id: "+id);
        return id;
    };
    const auto declaredWidget=[&](const std::wstring& id){
        if(!manifest.widget(id))refuse(L"no widget \""+id+L"\" is declared");
    };
    switch(step.kind){
    case Kind::topbar:
        if(!manifest.offers(L"topbar"))refuse(L"the plugin does not contribute to the top bar");
        break;
    case Kind::press:
        if(!manifest.offers(L"topbar"))refuse(L"the plugin does not contribute to the top bar");
        step.id=button(L"id");
        break;
    case Kind::panel:case Kind::closePanel:
        if(!manifest.offers(L"panel"))refuse(L"the plugin does not contribute a panel");
        step.id=button(L"id");
        break;
    case Kind::widget:
        step.id=button(L"id");
        declaredWidget(step.id);
        if(json.HasKey(L"settings")){
            step.data=object(json,L"settings");
            known(step.data,manifest.widget(step.id)->settings,L"the widget");
        }
        if(json.HasKey(L"size"))step.size=placedSize(json);
        if(json.HasKey(L"style")){
            step.style=button(L"style");
            if(manifest.widget(step.id)->styled(step.style)!=step.style)refuse(L"no style \""+step.style+L"\" is declared");
        }
        break;
    case Kind::hideWidget:
        step.id=button(L"id");
        declaredWidget(step.id);
        break;
    case Kind::use:{
        step.id=button(L"id");
        step.onWidget=json.HasKey(L"widget");
        if(step.onWidget==json.HasKey(L"panel"))refuse(L"one of \"panel\" and \"widget\" says where the part is");
        step.surface=button(step.onWidget?L"widget":L"panel");
        if(step.onWidget)declaredWidget(step.surface);
        else if(!manifest.offers(L"panel"))refuse(L"the plugin does not contribute a panel");
        if(json.HasKey(L"item"))step.item=button(L"item");
        if(json.HasKey(L"value")){
            if(json.HasKey(L"item"))refuse(L"\"value\" and \"item\" do not go together");
            if(kindOf(json,L"value")==JsonValueType::Boolean)step.on=json.GetNamedBoolean(L"value");
            else if(kindOf(json,L"value")==JsonValueType::Number)step.number=json.GetNamedNumber(L"value");
            else refuse(L"\"value\" is a number for a slider, or true or false for a toggle");
        }
        if(json.HasKey(L"text")){
            if(json.HasKey(L"value")||json.HasKey(L"item"))refuse(L"\"text\" does not go together with \"value\" or \"item\"");
            if(kindOf(json,L"text")!=JsonValueType::String||
                !luardex::wire::plainText(json.GetNamedString(L"text"),luardex::wire::fieldUnits))
                refuse(L"\"text\" is not a line of up to "+std::to_wstring(luardex::wire::fieldUnits)+L" characters");
            step.text=json.GetNamedString(L"text");
        }else if(json.HasKey(L"committed"))refuse(L"\"committed\" needs \"text\"");
        step.committed=flag(json,L"committed",true);
        break;
    }
    case Kind::settings:
        if(!json.HasKey(L"values"))refuse(L"\"values\" is missing");
        step.data=object(json,L"values");
        known(step.data,manifest.settings,L"the plugin");
        break;
    case Kind::event:{
        step.id=text(json,L"name");
        const auto kinds=pluginEventKinds();
        const auto kind=std::find_if(kinds.begin(),kinds.end(),[&](const PluginEventKind& each){return each.event==step.id;});
        if(kind==kinds.end())refuse(L"there is no event \""+step.id+L"\"");
        if(!manifest.has(kind->permission))refuse(L"the event needs the permission "+std::wstring(kind->permission));
        if(json.HasKey(L"data"))step.data=object(json,L"data");
        break;
    }
    case Kind::search:
        if(!manifest.offers(L"search"))refuse(L"the plugin does not contribute to the launcher search");
        step.query=text(json,L"query");
        if(step.query.size()>luardex::wire::searchQueryUnits)refuse(L"\"query\" is longer than what the host sends");
        break;
    case Kind::activate:
        if(!manifest.offers(L"search"))refuse(L"the plugin does not contribute to the launcher search");
        step.id=button(L"id");
        break;
    case Kind::quickAction:
        step.id=button(L"id");
        if(std::none_of(manifest.quickActions.begin(),manifest.quickActions.end(),[&](const auto& each){return each.id==step.id;}))
            refuse(L"no quick action \""+step.id+L"\" is declared");
        step.succeeds=flag(json,L"ok",true);
        break;
    case Kind::wait:
        if(json.HasKey(L"ms")==step.redraw)refuse(L"either \"ms\", or \"redraw\": true to wait until the plugin asks to be drawn");
        if(!step.redraw)step.ms=milliseconds(json,L"ms");
        break;
    }
    return step;
}
}

std::vector<std::wstring_view> scriptStepNames() {
    std::vector<std::wstring_view> names;
    for(const auto& shape:shapes)names.push_back(shape.name);
    return names;
}
std::optional<std::vector<ScriptStep>> parsePluginScript(std::string_view bytes,const PluginManifest& manifest,std::wstring& error) {
    size_t number=0;
    try{
        if(bytes.size()>scriptBytes)refuse(L"The script is too large.");
        if(bytes.starts_with("\xEF\xBB\xBF"))bytes.remove_prefix(3);
        if(pluginJsonTooDeep(bytes))refuse(L"The script is nested too deeply.");
        const auto wide=pluginWide(bytes);
        JsonObject script{nullptr};
        if(!wide||!JsonObject::TryParse(*wide,script))refuse(L"The script is not a UTF-8 JSON object.");
        for(const auto& pair:script)if(pair.Key()!=L"steps"&&pair.Key()!=L"$schema")refuse(L"\""+std::wstring(pair.Key())+L"\" means nothing in a script.");
        if(!script.HasKey(L"steps")||kindOf(script,L"steps")!=JsonValueType::Array)refuse(L"The script has no list \"steps\".");
        const auto list=script.GetNamedArray(L"steps");
        if(!list.Size()||list.Size()>scriptSteps)refuse(L"\"steps\" has to have 1 to "+std::to_wstring(scriptSteps)+L" steps.");
        std::vector<ScriptStep> steps;
        for(const auto& value:list){
            ++number;
            if(value.ValueType()!=JsonValueType::Object)refuse(L"not an object");
            steps.push_back(readStep(value.GetObject(),manifest));
        }
        return steps;
    }catch(const Refused& refused){error=(number?L"Step "+std::to_wstring(number)+L": ":std::wstring{})+refused.reason;}
    catch(const winrt::hresult_error&){error=L"The script could not be read.";}
    return std::nullopt;
}
}
