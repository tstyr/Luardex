#include "plugins/plugin_manifest.h"
#include "plugins/plugin_text.h"
#include "plugins/plugin_protocol.h"
#include "plugins/plugin_version.h"
#include <array>
#include <fstream>
#include <map>

namespace dx {
using namespace winrt::Windows::Data::Json;
namespace {
struct Invalid { std::wstring reason; };
[[noreturn]] void refuse(std::wstring reason) { throw Invalid{std::move(reason)}; }
// The reason names the key and what it takes, for the author. It starts with fixed words: the application judges by
// them, and shows a reason that is Japanese before its first ": " as it is.
std::wstring ranged(long long least,long long most) { return std::to_wstring(least)+L" to "+std::to_wstring(most); }
std::wstring indexed(const wchar_t* list,size_t index) { return std::wstring(list)+L"["+std::to_wstring(index)+L"]."; }
const std::wstring idTakes=L" takes "+ranged(1,static_cast<long long>(luardex::wire::buttonUnits))+
    L" characters of a-z, 0-9, \".\", \"_\" and \"-\"";

bool lowerOrDigit(wchar_t c) { return (c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9'); }
// Two or more dot-separated parts of a-z, 0-9 and inner hyphens: "io.github.someone.hello".
bool validId(std::wstring_view id) {
    if(id.size()<3||id.size()>64)return false;
    size_t parts=0,start=0;
    for(size_t at=0;at<=id.size();++at){
        if(at<id.size()&&id[at]!=L'.'){
            if(!lowerOrDigit(id[at])&&id[at]!=L'-')return false;
            continue;
        }
        if(at==start||id[start]==L'-'||id[at-1]==L'-')return false;
        ++parts;start=at+1;
    }
    return parts>=2;
}
bool deviceName(std::wstring_view name) {
    if(name==L"con"||name==L"prn"||name==L"aux"||name==L"nul")return true;
    return name.size()==4&&(name.starts_with(L"com")||name.starts_with(L"lpt"))&&name[3]>=L'0'&&name[3]<=L'9';
}
// Names of features the plugin needs. Unknown ones are kept: they are what a newer host would offer.
std::vector<std::wstring> featureNames(const JsonObject& json,const wchar_t* key) {
    std::vector<std::wstring> result;
    if(!json.HasKey(key))return result;
    if(json.GetNamedValue(key).ValueType()!=JsonValueType::Array)refuse(std::wstring(L"not a list: ")+key+L" takes a list of text");
    for(const auto& value:json.GetNamedArray(key)){
        if(value.ValueType()!=JsonValueType::String)refuse(std::wstring(L"not a list of text: ")+key);
        std::wstring item{value.GetString()};
        const auto allowed=[](wchar_t c){return lowerOrDigit(c)||c==L'-';};
        if(item.empty()||item.size()>32||!std::all_of(item.begin(),item.end(),allowed))
            refuse(std::wstring(L"invalid value: ")+key+L" takes names of 1 to 32 characters of a-z, 0-9 and \"-\"");
        if(std::find(result.begin(),result.end(),item)!=result.end())refuse(std::wstring(L"repeated value in ")+key);
        if(result.size()>=16)refuse(std::wstring(L"too many values: ")+key+L" takes at most 16");
        result.push_back(std::move(item));
    }
    return result;
}
// at: where the object is in plugin.json, such as L"widgets[0].".
// least: the shortest that a later rule accepts, so that both say the same range.
std::wstring text(const JsonObject& json,const wchar_t* key,size_t limit,const std::wstring& at={},size_t least=1) {
    const auto takes=[&]{
        return at+key+L" takes "+(limit==1?std::wstring(L"1 character"):
            ranged(static_cast<long long>(least),static_cast<long long>(limit))+L" characters");
    };
    if(!json.HasKey(key)||json.GetNamedValue(key).ValueType()!=JsonValueType::String)
        refuse(L"missing text field: "+takes());
    const std::wstring value{json.GetNamedString(key)};
    if(value.empty()||value.size()>limit||std::any_of(value.begin(),value.end(),[](wchar_t c){return c<32;}))
        refuse(L"invalid value: "+takes()+L", without control characters");
    return value;
}
std::vector<std::wstring> choices(const JsonObject& json,const wchar_t* key,const std::vector<std::wstring_view>& allowed) {
    std::vector<std::wstring> result;
    if(!json.HasKey(key))return result;
    const auto takes=[&]{
        std::wstring known;
        for(const auto name:allowed)known+=(known.empty()?L"":L", ")+std::wstring(name);
        return std::wstring(key)+L" takes "+known;
    };
    if(json.GetNamedValue(key).ValueType()!=JsonValueType::Array)refuse(L"not a list: "+takes());
    for(const auto& value:json.GetNamedArray(key)){
        if(value.ValueType()!=JsonValueType::String)refuse(L"not a list of text: "+takes());
        std::wstring item{value.GetString()};
        if(std::find(allowed.begin(),allowed.end(),std::wstring_view(item))==allowed.end())
            refuse(std::wstring(L"unknown value in ")+key+L" (a newer Luardex may be needed); "+takes());
        if(std::find(result.begin(),result.end(),item)!=result.end())refuse(std::wstring(L"repeated value in ")+key);
        result.push_back(std::move(item));
    }
    return result;
}
int dimension(const JsonObject& json,const wchar_t* key,int initial,int low,int high,const std::wstring& at) {
    if(!json.HasKey(key))return initial;
    if(json.GetNamedValue(key).ValueType()!=JsonValueType::Number||
        !luardex::wire::integral(json.GetNamedNumber(key),low,high))
        refuse(std::wstring(L"invalid widget ")+key+L": "+at+key+L" takes a whole number from "+ranged(low,high));
    return static_cast<int>(json.GetNamedNumber(key));
}
std::vector<PluginQuickActionDeclaration> quickActionList(const JsonObject& json,std::wstring& problem) {
    std::vector<PluginQuickActionDeclaration> result;
    if(!json.HasKey(L"quickActions"))return result;
    if(json.GetNamedValue(L"quickActions").ValueType()!=JsonValueType::Array)refuse(L"not a list: quickActions takes a list of objects");
    const auto list=json.GetNamedArray(L"quickActions");
    if(list.Size()>pluginQuickActionMax)refuse(L"too many quick actions: quickActions takes at most "+std::to_wstring(pluginQuickActionMax));
    for(const auto& value:list){
        const auto at=indexed(L"quickActions",result.size());
        if(value.ValueType()!=JsonValueType::Object)refuse(L"invalid quick action: quickActions["+std::to_wstring(result.size())+L"] takes an object");
        const auto item=value.GetObject();
        PluginQuickActionDeclaration action;
        action.id=text(item,L"id",luardex::wire::buttonUnits,at);
        if(!luardex::wire::buttonId(action.id))refuse(L"invalid quick action id: "+at+L"id"+idTakes);
        const auto written=text(item,L"label",luardex::wire::labelUnits,at);
        action.label=pluginFieldText(written,action.id,L"quickActions.label",problem);
        if(action.label!=written)action.written=written;
        if(item.HasKey(L"description"))
            action.description=pluginFieldText(text(item,L"description",128,at),L"",L"quickActions.description",problem);
        if(item.HasKey(L"glyph")){
            const auto glyph=text(item,L"glyph",1,at);
            if(glyph[0]<0xE000||glyph[0]>0xF8FF)
                refuse(L"invalid quick action glyph: "+at+L"glyph takes one character from U+E000 to U+F8FF");
            action.glyph=glyph[0];
        }
        for(const auto& other:result)if(other.id==action.id)
            refuse(L"repeated quick action id: "+at+L"id is that of an earlier one");
        result.push_back(std::move(action));
    }
    return result;
}
// The sizes or the looks of a widget: up to pluginWidgetChoices objects, each read by the function.
template<class Choice,class Read>
std::vector<Choice> widgetChoices(const JsonObject& widget,const wchar_t* key,const std::wstring& at,Read read) {
    std::vector<Choice> result;
    if(!widget.HasKey(key))return result;
    const auto wrong=[&]{refuse(std::wstring(L"invalid widget ")+key+L": "+at+key+L" takes a list of 1 to "+
        std::to_wstring(pluginWidgetChoices)+L" objects");};
    if(widget.GetNamedValue(key).ValueType()!=JsonValueType::Array)wrong();
    const auto list=widget.GetNamedArray(key);
    if(!list.Size()||list.Size()>pluginWidgetChoices)wrong();
    for(const auto& value:list){
        if(value.ValueType()!=JsonValueType::Object)wrong();
        result.push_back(read(value.GetObject(),at+indexed(key,result.size()),result));
    }
    return result;
}
std::vector<PluginWidget> widgetList(const JsonObject& json,std::wstring& problem) {
    std::vector<PluginWidget> result;
    if(!json.HasKey(L"widgets"))return result;
    if(json.GetNamedValue(L"widgets").ValueType()!=JsonValueType::Array)refuse(L"not a list: widgets takes a list of objects");
    for(const auto& value:json.GetNamedArray(L"widgets")){
        const auto at=indexed(L"widgets",result.size());
        if(value.ValueType()!=JsonValueType::Object)
            refuse(L"not a list of objects: widgets["+std::to_wstring(result.size())+L"] takes an object");
        const auto object=value.GetObject();
        PluginWidget widget;
        widget.id=text(object,L"id",luardex::wire::buttonUnits,at);
        if(!luardex::wire::buttonId(widget.id))refuse(L"invalid widget id: "+at+L"id"+idTakes);
        if(std::any_of(result.begin(),result.end(),[&](const PluginWidget& other){return other.id==widget.id;}))
            refuse(L"repeated widget id: "+at+L"id is that of an earlier one");
        widget.name=pluginFieldText(text(object,L"name",32,at),widget.id,L"widgets.name",problem);
        widget.width=dimension(object,L"width",240,widgetMinWidth,widgetMaxWidth,at);
        widget.height=dimension(object,L"height",120,widgetMinHeight,widgetMaxHeight,at);
        widget.sizes=widgetChoices<PluginWidgetSize>(object,L"sizes",at,[&](const JsonObject& each,const std::wstring& where,const auto&){
            return PluginWidgetSize{pluginFieldText(text(each,L"name",16,where),L"",L"widgets.sizes.name",problem),
                dimension(each,L"width",widget.width,widgetMinWidth,widgetMaxWidth,where),
                dimension(each,L"height",widget.height,widgetMinHeight,widgetMaxHeight,where)};
        });
        widget.styles=widgetChoices<PluginWidgetStyle>(object,L"styles",at,[&](const JsonObject& each,const std::wstring& where,const auto& before){
            PluginWidgetStyle style{text(each,L"id",luardex::wire::buttonUnits,where),{}};
            if(!luardex::wire::buttonId(style.id))refuse(L"invalid widget style id: "+where+L"id"+idTakes);
            for(const auto& other:before)if(other.id==style.id)refuse(L"repeated widget style id: "+where+L"id is that of an earlier one");
            style.name=pluginFieldText(text(each,L"name",16,where),style.id,L"widgets.styles.name",problem);
            return style;
        });
        if(object.HasKey(L"settings")){
            std::wstring why=L"takes an object";
            if(object.GetNamedValue(L"settings").ValueType()==JsonValueType::Object)
                widget.settings=parsePluginSettings(object.GetNamedObject(L"settings"),&why);
            else why=L" "+why;
            if(!widget.settings)refuse(L"invalid widget settings definition: "+at+L"settings"+why);
            if(problem.empty())problem=widget.settings->textProblem;
        }
        if(result.size()>=pluginWidgetLimit)refuse(L"too many widgets: widgets takes at most "+std::to_wstring(pluginWidgetLimit));
        result.push_back(std::move(widget));
    }
    if(result.empty())refuse(L"widgets must not be empty: leave it out, or declare 1 to "+std::to_wstring(pluginWidgetLimit));
    return result;
}
bool inside(const fs::path& folder,const fs::path& file) {
    auto at=file.begin();
    for(const auto& part:folder){
        if(part.empty())continue; // A trailing separator.
        if(at==file.end()||!equal(at->native(),part.native()))return false;
        ++at;
    }
    return at!=file.end();
}
// A relative .exe that is still inside the folder after links are resolved.
fs::path entryInside(const fs::path& folder,const std::wstring& entry) {
    const fs::path relative{entry};
    if(relative.has_root_path()||entry.find(L':')!=std::wstring::npos)refuse(L"entry must be relative");
    for(const auto& part:relative)if(part==L"..")refuse(L"entry must not leave the plugin folder");
    if(!equal(relative.extension().native(),L".exe"))refuse(L"entry must be an .exe file");
    std::error_code error;
    const auto resolved=fs::canonical(folder/relative,error);
    if(error||!fs::is_regular_file(resolved,error))refuse(L"entry not found"); // The tool adds the name.
    if(!inside(folder,resolved))refuse(L"entry resolves outside the plugin folder");
    return resolved;
}
std::wstring permissionTold(std::wstring_view permission) {
    if(permission==L"launcher:query")return L"ランチャー検索とアプリ一覧の入力欄に入力した語（このプラグインに渡ります）";
    for(const auto& kind:pluginEventKinds())if(permission==kind.permission)return std::wstring(kind.told);
    return std::wstring(permission);
}
}

std::span<const PluginEventKind> pluginEventKinds() {
    static constexpr PluginEventKind kinds[]{
        {L"events:theme",L"theme.changed",L"テーマの変更",{L"Theme changes",L""}},
        {L"events:media",L"media.changed",L"再生中のメディア（状態、曲名、演者がこのプラグインに渡ります）",
            {L"Playing media",L"This plugin is given the state, title, and artist."}},
        {L"events:window",L"window.foreground",L"前面のアプリ（実行ファイル名だけがこのプラグインに渡ります）",
            {L"App in front",L"This plugin is given only the name of its executable file."}},
        {L"events:power",L"power.changed",L"電源の状態（AC かバッテリーか、残量、復帰した回数がこのプラグインに渡ります）",
            {L"Power",L"This plugin is told whether the PC runs on AC or battery, the charge, and how often it resumed."}},
        {L"events:display",L"display.changed",L"画面の構成（画面の数と、主画面の大きさと拡大率がこのプラグインに渡ります）",
            {L"Displays",L"This plugin is given the number of displays and the size and scale of the main one."}},
        {L"events:network",L"network.changed",L"ネットワークの状態（つながり方と、従量制かどうかがこのプラグインに渡ります）",
            {L"Network",L"This plugin is told how the PC is connected and whether the connection is metered."}},
        {L"events:apps",L"apps.changed",L"開いているアプリの一覧（ウィンドウを持つアプリの実行ファイル名がすべてこのプラグインに渡ります）",
            {L"Open apps",L"This plugin is given the names of the executable files of all apps with windows."}},
        {L"events:weather",L"weather.changed",L"天気（本体に設定した都市の名前と予報がこのプラグインに渡ります。おおよその場所が分かります）",
            {L"Weather",L"This plugin is given the city set in Luardex and its forecast, which tells roughly where you are."}},
    };
    return kinds;
}

std::wstring pluginStopKey(std::wstring_view plugin,std::wstring_view permission) {
    return std::wstring(plugin)+L"/"+std::wstring(permission);
}
std::vector<std::wstring> pluginStoppedPermissions(const std::vector<std::wstring>& stops,std::wstring_view plugin) {
    std::vector<std::wstring> permissions;
    const auto prefix=pluginStopKey(plugin,{});
    for(const auto& stop:stops)if(stop.starts_with(prefix))permissions.push_back(stop.substr(prefix.size()));
    return permissions;
}
PluginPermissionText describePluginPermission(std::wstring_view permission,bool english) {
    if(english){
        if(permission==L"launcher:query")
            return {L"Launcher search",L"This plugin is given the words you type in launcher search or in the search box of the app list."};
        for(const auto& kind:pluginEventKinds())
            if(permission==kind.permission)return {std::wstring(kind.english.name),std::wstring(kind.english.detail)};
        return {std::wstring(permission),{}};
    }
    const auto told=permissionTold(permission);
    const auto open=told.find(L'（');
    if(open==std::wstring::npos||told.back()!=L'）')return {told,{}};
    return {told.substr(0,open),told.substr(open+1,told.size()-open-2)};
}
bool PluginManifest::has(std::wstring_view permission) const {
    return std::find(permissions.begin(),permissions.end(),permission)!=permissions.end();
}
const PluginWidget* PluginManifest::widget(std::wstring_view wanted) const {
    const auto found=std::find_if(widgets.begin(),widgets.end(),[&](const PluginWidget& each){return each.id==wanted;});
    return found==widgets.end()?nullptr:&*found;
}
bool PluginManifest::offers(std::wstring_view target) const {
    return std::find(contributes.begin(),contributes.end(),target)!=contributes.end();
}

std::wstring pluginUnmetRequirement(const PluginManifest& manifest,const PluginHostInfo& host) {
    if(!manifest.minHostVersion.empty()){
        const auto wanted=pluginVersionParts(manifest.minHostVersion,true),have=pluginVersionParts(host.version,true);
        if(!wanted||!have||*have<*wanted)
            return L"Luardex "+manifest.minHostVersion+L" 以降が必要です（この版は "+host.version+L"）";
    }
    std::wstring missing;
    for(const auto& name:manifest.needs)
        if(std::find(host.features.begin(),host.features.end(),name)==host.features.end())
            missing+=(missing.empty()?L"":L"、")+name;
    return missing.empty()?std::wstring{}:L"この版の Luardex にない機能が必要です: "+missing;
}

std::span<const std::wstring_view> pluginContributions() {
    static constexpr std::wstring_view names[]{L"topbar",L"widget",L"panel",L"search"};
    return names;
}

bool pluginRunnable(const PluginManifest& manifest,const PluginHostInfo& host) {
    const auto has=[&](const wchar_t* feature){
        return std::find(host.features.begin(),host.features.end(),feature)!=host.features.end();
    };
    return manifest.offers(L"topbar")||(!manifest.widgets.empty()&&has(L"widget"))||
        (manifest.offers(L"search")&&has(L"search"))||(!manifest.quickActions.empty()&&has(L"quick-actions"));
}

std::wstring describePluginDeclaration(const PluginManifest& manifest) {
    // Only the names this build knows reach here; anything it cannot deliver yet says so.
    const auto list=[](const std::vector<std::wstring>& values,auto name) {
        std::wstring text;
        for(const auto& value:values){
            if(!text.empty())text+=L"、";
            text+=name(value);
        }
        return text.empty()?std::wstring(L"なし"):text;
    };
    const bool declared=!manifest.widgets.empty();
    return L"表示先: "+list(manifest.contributes,[declared](const std::wstring& value)->std::wstring {
            if(value==L"topbar")return L"トップバー";
            if(value==L"panel")return L"展開パネル（トップバーのボタンから開きます）";
            if(value==L"widget")return declared?L"デスクトップウィジェット（設定で置いたものだけ表示）":
                L"ウィジェット（このバージョンでは表示しません）";
            if(value==L"search")return L"ランチャー検索の候補";
            return value;
        })+
        L"\n受け取る通知: "+list(manifest.permissions,[](const std::wstring& value){return permissionTold(value);})+
        L"\n個別設定: "+(manifest.settings?L"あり":
            std::any_of(manifest.widgets.begin(),manifest.widgets.end(),
                [](const PluginWidget& widget){return widget.settings.has_value();})?L"あり（ウィジェットごと）":L"なし")+
        [&]{
            std::wstring actions;
            for(const auto& action:manifest.quickActions)
                actions+=(actions.empty()?L"\nクイックアクション（ランチャーから実行）: ":L"、")+action.label;
            return actions;
        }();
}

bool validPluginId(std::wstring_view id) { return validId(id); }
fs::path pluginDataFolder(const fs::path& profile,std::wstring_view id) {
    if(profile.empty()||!validId(id))return {};
    const auto root=profile/L"plugin-data";
    // Windows keeps a few names for devices, whatever follows the first dot. No id has a "_".
    const auto folder=root/((deviceName(id.substr(0,id.find(L'.')))?L"_":L"")+std::wstring(id));
    for(const auto& part:{root,folder}){
        const DWORD attributes=GetFileAttributesW(part.c_str());
        if(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT))return {};
    }
    return folder;
}
PluginManifestResult parsePluginManifest(std::string_view json,const fs::path& folder) {
    PluginManifestResult result;
    result.folder=folder;
    try{
        if(json.size()>pluginManifestBytes)refuse(L"plugin.json is too large: at most "+std::to_wstring(pluginManifestBytes)+L" bytes");
        if(json.starts_with("\xEF\xBB\xBF"))json.remove_prefix(3);
        if(pluginJsonTooDeep(json))refuse(L"plugin.json is nested too deeply: at most "+std::to_wstring(luardex::wire::jsonDepth)+L" levels");
        const auto wide=pluginWide(json);
        JsonObject object{nullptr};
        if(!wide||!JsonObject::TryParse(*wide,object))refuse(L"plugin.json is not a UTF-8 JSON object");
        // Of another type it is as unsupported as another number, not unreadable.
        const auto says=[&](const wchar_t* key,double number){
            return object.HasKey(key)&&object.GetNamedValue(key).ValueType()==JsonValueType::Number&&
                object.GetNamedNumber(key)==number;
        };
        if(!says(L"manifestVersion",1))refuse(L"unsupported manifestVersion");
        if(!says(L"apiVersion",pluginApiVersion))refuse(L"unsupported apiVersion");
        PluginManifest manifest;
        manifest.id=text(object,L"id",64,{},3);
        if(!validId(manifest.id))refuse(L"invalid id: id takes 3 to 64 characters, two or more parts of a-z, 0-9 and inner "
            L"\"-\" joined by \".\", such as io.github.someone.hello");
        manifest.name=pluginFieldText(text(object,L"name",64),manifest.id,L"name",manifest.textProblem);
        manifest.version=text(object,L"version",20,{},5);
        if(!pluginVersionParts(manifest.version))refuse(L"version must be three numbers, such as 1.0.0, of up to 6 digits each");
        if(object.HasKey(L"minHostVersion")){
            manifest.minHostVersion=text(object,L"minHostVersion",27,{},5);
            if(!pluginVersionParts(manifest.minHostVersion,true))
                refuse(L"minHostVersion must be three or four numbers, such as 0.1.0.6");
        }
        manifest.needs=featureNames(object,L"requires");
        manifest.contributes=choices(object,L"contributes",
            {pluginContributions().begin(),pluginContributions().end()});
        // A panel is opened from a button of the plugin on the top bar.
        if(manifest.offers(L"panel")&&!manifest.offers(L"topbar"))refuse(L"a panel needs the topbar contribution");
        manifest.widgets=widgetList(object,manifest.textProblem);
        if(!manifest.widgets.empty()&&!manifest.offers(L"widget"))refuse(L"widgets need the widget contribution");
        manifest.quickActions=quickActionList(object,manifest.textProblem);
        std::vector<std::wstring_view> permitted{L"launcher:query"};
        for(const auto& kind:pluginEventKinds())permitted.push_back(kind.permission);
        manifest.permissions=choices(object,L"permissions",permitted);
        // What is typed goes only to a plugin that both offers candidates and declares that it receives it.
        if(manifest.offers(L"search")!=manifest.has(L"launcher:query"))
            refuse(L"the search contribution and the launcher:query permission go together");
        // A picture for the settings only. A wrong one is not shown; it does not keep the plugin from running.
        if(object.HasKey(L"preview"))manifest.preview=std::wstring(object.GetNamedValue(L"preview").Stringify());
        if(object.HasKey(L"settings")){
            std::wstring why=L" takes an object";
            if(object.GetNamedValue(L"settings").ValueType()==JsonValueType::Object)
                manifest.settings=parsePluginSettings(object.GetNamedObject(L"settings"),&why);
            if(!manifest.settings)refuse(L"invalid plugin settings definition: settings"+why);
            if(manifest.textProblem.empty())manifest.textProblem=manifest.settings->textProblem;
        }
        std::error_code error;
        manifest.folder=fs::canonical(folder,error);
        if(error)refuse(L"plugin folder not found");
        manifest.entry=entryInside(manifest.folder,text(object,L"entry",200));
        result.manifest=std::move(manifest);
    }catch(const Invalid& invalid){result.error=invalid.reason;}
    catch(const winrt::hresult_error&){result.error=L"plugin.json could not be read";}
    catch(const std::exception&){result.error=L"plugin.json could not be read";}
    return result;
}

PluginManifestResult loadPluginManifest(const fs::path& folder) {
    std::ifstream input(folder/L"plugin.json",std::ios::binary);
    if(!input)return {std::nullopt,L"plugin.json not found",folder};
    std::string bytes(pluginManifestBytes+1,'\0');
    input.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<size_t>(input.gcount()));
    return parsePluginManifest(bytes,folder);
}

std::vector<PluginManifestResult> discoverPlugins(const fs::path& root,std::stop_token stop) {
    std::vector<fs::path> folders;
    std::error_code error;
    for(fs::directory_iterator at(root,error),end;!error&&at!=end;at.increment(error)){
        if(stop.stop_requested())return {};
        if(at->is_directory(error))folders.push_back(at->path());
    }
    // A partial directory listing cannot rule out another folder claiming the same id.
    if(error||stop.stop_requested())return {};
    std::sort(folders.begin(),folders.end());
    std::vector<PluginManifestResult> results;
    results.reserve(folders.size());
    std::map<std::wstring,size_t> counts;
    for(const auto& folder:folders){
        if(stop.stop_requested())return {};
        results.push_back(loadPluginManifest(folder));
        if(const auto& manifest=results.back().manifest)++counts[manifest->id];
    }
    // Only the id is remembered as turned on, so two folders claiming it cannot be told apart. None of them
    // runs: taking the first would let a folder that was merely added run in place of the trusted one.
    for(size_t at=0;at<results.size();++at){
        const auto& manifest=results[at].manifest;
        if(manifest&&counts.at(manifest->id)>1)
            results[at]={std::nullopt,L"another folder already uses this id",folders[at]};
    }
    return results;
}
}
