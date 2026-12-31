// What the authors of plugins build on: the values and event names of the SDK against what the application
// sends, the schemas and the documents, scripts that fit and scripts that do not, and new plugins from the
// templates.
//   PluginAuthoringScenario <repository> <built top bar, widget, panel and search template> <PluginTestProcess.exe> <work folder>
#include "../sdk/cpp/luardex_data.h"
#include "plugins/plugin_reason.h"
#include "plugins/plugin_view.h"
#include "tools/plugin_drawing.h"
#include "tools/plugin_run.h"
#include "tools/plugin_scaffold.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

#define CHECK(condition) check((condition),#condition,__LINE__)

namespace {
using namespace dx;
using winrt::Windows::Data::Json::JsonObject;

void check(bool ok,const char* text,int line) {
    if(ok)return;
    std::fprintf(stderr,"line %d: %s\n",line,text);
    std::exit(1);
}
std::string get(const fs::path& file) {
    std::ifstream in(file,std::ios::binary);
    CHECK(in.good());
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
void put(const fs::path& file,const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out<<bytes;
    out.close();
    CHECK(out.good());
}
JsonObject json(const std::string& text) { return JsonObject::Parse(winrt::to_hstring(text)); }

// What arrives in a plugin: the event as the application writes it, through onEvents().
struct Heard {
    std::optional<luardex::Settings> settings;
    std::optional<luardex::Theme> theme;
    std::optional<luardex::Media> media;
    std::optional<luardex::Foreground> foreground;
    std::optional<luardex::Power> power;
    std::optional<luardex::Display> display;
    std::optional<luardex::Network> network;
    std::optional<luardex::Apps> apps;
    std::optional<luardex::Weather> weather;
    std::wstring other;
};
Heard hear(std::wstring_view name,const JsonObject& data) {
    Heard heard;
    const auto handler=luardex::onEvents({
        .settings=[&](const luardex::Settings& now){heard.settings=now;},
        .theme=[&](const luardex::Theme& now){heard.theme=now;},
        .media=[&](const luardex::Media& now){heard.media=now;},
        .foreground=[&](const luardex::Foreground& now){heard.foreground=now;},
        .power=[&](const luardex::Power& now){heard.power=now;},
        .display=[&](const luardex::Display& now){heard.display=now;},
        .network=[&](const luardex::Network& now){heard.network=now;},
        .apps=[&](const luardex::Apps& now){heard.apps=now;},
        .weather=[&](const luardex::Weather& now){heard.weather=now;},
        .other=[&](std::wstring_view unknown,const JsonObject&){heard.other=unknown;},
    });
    // As text and back, the way it travels.
    handler(name,JsonObject::Parse(data.Stringify()));
    return heard;
}
void values() {
    const auto theme=hear(L"theme.changed",pluginThemeEvent({true,true,RGB(1,103,192)})).theme;
    CHECK(theme&&theme->light&&theme->highContrast&&theme->accent==RGB(1,103,192));
    CHECK(!hear(L"theme.changed",pluginThemeEvent({false,false,0})).theme->light);

    const auto playing=hear(L"media.changed",pluginMediaEvent({true,L"曲",L"演者"})).media;
    CHECK(playing&&playing->state==luardex::Media::State::playing&&playing->title==L"曲"&&playing->artist==L"演者");
    CHECK(hear(L"media.changed",pluginMediaEvent({false,L"曲",L""})).media->state==luardex::Media::State::paused);
    CHECK(hear(L"media.changed",pluginMediaEvent({})).media->state==luardex::Media::State::none);

    CHECK(hear(L"window.foreground",pluginForegroundEvent(L"notepad.exe")).foreground->app==L"notepad.exe");

    const auto battery=hear(L"power.changed",pluginPowerEvent({L"battery",80,3})).power;
    CHECK(battery&&battery->source==luardex::Power::Source::battery&&battery->percent==80&&battery->resumes==3);
    const auto mains=hear(L"power.changed",pluginPowerEvent({L"ac",-1,0})).power;
    CHECK(mains->source==luardex::Power::Source::ac&&!mains->percent);
    CHECK(!hear(L"power.changed",json(R"({"percent":1e12})")).power->percent);

    const auto display=hear(L"display.changed",pluginDisplayEvent({2,2560,1600,150})).display;
    CHECK(display&&display->count==2&&display->width==2560&&display->height==1600&&display->scale==150);

    using Reach=luardex::Network::Reach;
    for(const auto& [name,reach]:std::initializer_list<std::pair<const wchar_t*,Reach>>{{L"none",Reach::none},{L"local",Reach::local},
        {L"constrained",Reach::constrained},{L"internet",Reach::internet},{L"unknown",Reach::unknown}}){
        const auto network=hear(L"network.changed",pluginNetworkEvent({name,true})).network;
        CHECK(network&&network->reach==reach&&network->metered);
    }
    const auto apps=hear(L"apps.changed",pluginAppsEvent({L"explorer.exe",L"notepad.exe"})).apps;
    CHECK(apps&&apps->names==(std::vector<std::wstring>{L"explorer.exe",L"notepad.exe"}));

    const auto weather=hear(L"weather.changed",pluginWeatherEvent({true,true,L"都市",L"2000-01-02 03:04",946782240,
        -5,71,{{L"2000-01-02",1,-7,71},{L"2000-01-03",{},{},{}}},{{L"04:00",-6,73}}})).weather;
    CHECK(weather&&weather->available&&weather->stale&&weather->city==L"都市"&&weather->updated==L"2000-01-02 03:04"&&
        weather->fetched==946782240&&weather->temperature==-5&&weather->code==71);
    CHECK(weather->days.size()==2&&weather->days[0].date==L"2000-01-02"&&weather->days[0].high==1&&
        weather->days[0].low==-7&&weather->days[0].code==71&&!weather->days[1].high&&!weather->days[1].low&&
        !weather->days[1].code&&weather->hours.size()==1&&weather->hours[0].time==L"04:00"&&
        weather->hours[0].temperature==-6&&weather->hours[0].code==73);
    const auto none=hear(L"weather.changed",pluginWeatherEvent({})).weather;
    CHECK(none&&!none->available&&none->city.empty()&&!none->temperature&&none->days.empty()&&none->hours.empty());
    CHECK(hear(L"weather.changed",json(R"({"days":[5,{"high":"x"}],"hours":{},"fetched":-1})")).weather->days.size()==1);

    // The settings, as the host sends them for a plugin and for a widget.
    const auto definition=parsePluginSettings(json(R"({"schemaVersion":1,"fields":[
        {"key":"on","label":"a","type":"boolean","default":true},{"key":"name","label":"b","type":"string","default":"x"},
        {"key":"share","label":"c","type":"number","default":0.5},{"key":"count","label":"d","type":"integer","default":3}]})"));
    CHECK(definition.has_value());
    const auto sent=hear(L"settings.changed",pluginSettingsData(*definition,pluginValuesFrom(*definition,json(R"({"count":7,"name":"日本"})")))).settings;
    CHECK(sent&&sent->flag(L"on")&&sent->text(L"name")==L"日本"&&sent->number(L"share")==.5&&sent->whole(L"count")==7);
    // What is not there, or is something else, is the default that the plugin names.
    CHECK(!sent->has(L"later")&&sent->whole(L"later",4)==4&&sent->flag(L"name",true)&&sent->text(L"on",L"-")==L"-");
    CHECK(luardex::Settings(JsonObject{}).text(L"name",L"y")==L"y"&&luardex::Settings{}.whole(L"count",2)==2);
    CHECK(luardex::Settings(json(R"({"values":5})")).number(L"count",1.5)==1.5);
    CHECK(luardex::Settings(json(R"({"values":{"big":1e300}})")).whole(L"big",9)==9);

    // An event that is not complete, and one of a newer host.
    CHECK(hear(L"power.changed",JsonObject{}).power->source==luardex::Power::Source::unknown);
    CHECK(hear(L"theme.changed",json(R"({"light":"yes","accent":"blue"})")).theme->accent==0);
    CHECK(hear(L"apps.changed",json(R"({"apps":["a.exe",5]})")).apps->names.size()==1);
    CHECK(hear(L"clock.changed",JsonObject{}).other==L"clock.changed");
    luardex::onEvents({})(L"theme.changed",JsonObject{}); // Nothing wanted, nothing called.
}

// One list of events: the manifest, the example of the tool, the SDK, the schema and the document agree.
void names(const fs::path& repository) {
    const auto schema=json(get(repository/L"sdk/schemas/manifest.schema.json"));
    std::vector<std::wstring> listed;
    for(const auto& value:schema.GetNamedObject(L"properties").GetNamedObject(L"permissions").GetNamedObject(L"items").GetNamedArray(L"enum"))
        listed.emplace_back(value.GetString());
    std::vector<std::wstring> known;
    std::istringstream lines(get(repository/L"docs/plugin-protocol.md"));
    std::vector<std::string> document;
    for(std::string line;std::getline(lines,line);)document.push_back(line);
    for(const auto& kind:pluginEventKinds()){
        known.emplace_back(kind.permission);
        CHECK(kind.permission.starts_with(L"events:")&&!kind.told.empty());
        const auto sample=tools::samplePluginEvent(kind.event);
        CHECK(sample!=nullptr);
        CHECK(hear(kind.event,sample).other.empty()); // The SDK has a function for it.
        CHECK(std::any_of(document.begin(),document.end(),[&](const std::string& line){
            return line.starts_with("|")&&line.find(winrt::to_string(kind.permission))!=std::string::npos&&
                line.find(winrt::to_string(kind.event))!=std::string::npos;}));
        const auto manifest="{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"test.events\",\"name\":\"n\",\"version\":\"1.0.0\","
            "\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\"],\"permissions\":[\""+winrt::to_string(kind.permission)+"\"]}";
        const auto folder=fs::temp_directory_path()/(L"luardex-authoring-"+std::to_wstring(GetCurrentProcessId()));
        put(folder/L"plugin.exe","x");
        const auto parsed=parsePluginManifest(manifest,folder);
        CHECK(parsed.manifest&&describePluginDeclaration(*parsed.manifest).find(kind.told)!=std::wstring::npos);
        fs::remove(folder/L"plugin.exe");
        fs::remove(folder);
    }
    known.emplace_back(L"launcher:query");
    CHECK(std::is_permutation(known.begin(),known.end(),listed.begin(),listed.end()));
    CHECK(!tools::samplePluginEvent(L"clock.changed"));

    const auto script=json(get(repository/L"sdk/schemas/script.schema.json"));
    std::vector<std::wstring> steps;
    for(const auto& value:script.GetNamedObject(L"properties").GetNamedObject(L"steps").GetNamedObject(L"items")
        .GetNamedObject(L"properties").GetNamedObject(L"do").GetNamedArray(L"enum"))steps.emplace_back(value.GetString());
    const auto wanted=tools::scriptStepNames();
    CHECK(std::equal(wanted.begin(),wanted.end(),steps.begin(),steps.end()));
    const auto stepProperties=script.GetNamedObject(L"properties").GetNamedObject(L"steps").GetNamedObject(L"items")
        .GetNamedObject(L"properties");
    CHECK(stepProperties.GetNamedObject(L"query").GetNamedNumber(L"maxLength")==luardex::wire::searchQueryUnits);
    // The sizes a script may name are those a manifest may declare.
    const auto size=stepProperties.GetNamedObject(L"size").GetNamedObject(L"properties");
    CHECK(size.GetNamedObject(L"width").GetNamedNumber(L"minimum")==widgetMinWidth&&
        size.GetNamedObject(L"width").GetNamedNumber(L"maximum")==widgetMaxWidth&&
        size.GetNamedObject(L"height").GetNamedNumber(L"minimum")==widgetMinHeight&&
        size.GetNamedObject(L"height").GetNamedNumber(L"maximum")==widgetMaxHeight);

    // And the choices of a widget are read by the limits that the schema gives.
    const auto choices=json(get(repository/L"sdk/schemas/manifest.schema.json")).GetNamedObject(L"properties").GetNamedObject(L"widgets")
        .GetNamedObject(L"items").GetNamedObject(L"properties");
    for(const auto* key:{L"sizes",L"styles"})CHECK(choices.GetNamedObject(key).GetNamedNumber(L"maxItems")==pluginWidgetChoices);

    // The page of the published list says what every permission gives, before a plugin is downloaded.
    const auto site=get(repository/L"registry/site/app.js");
    for(const auto& permission:known)CHECK(site.find("\""+winrt::to_string(permission)+"\": ")!=std::string::npos);
}

void drawings() {
    std::vector<PluginItem> items(2);
    items[0].type=PluginItemType::number;items[0].value=12.5;items[0].text=L"%";items[0].color=RGB(1,2,255);
    items[1].type=PluginItemType::button;items[1].id=L"open";items[1].text=L"開く";items[1].panel=L"main";
    CHECK(tools::describeDrawing(items)==L"number 12.5 \"%\" #0102FF\nbutton open \"開く\" opens main\n");
    // A glyph on a button is named, so that a script can ask for it.
    items[1].glyph=0xE99A;items[1].color=RGB(0xE0,0x5A,0x5A);
    CHECK(tools::describeDrawing(items)==L"number 12.5 \"%\" #0102FF\nbutton open \"開く\" glyph U+E99A opens main #E05A5A\n");
    // Every part of a view, through the builder of the SDK and the reader of the host.
    luardex::View view;
    auto row=view.group(L"組").row();
    row.icon(L'\uE950',{},L"絵").text(L"題",L"title").spacer().badge(L"新",L"warning");
    view.toggle(L"auto",L"自動",true).slider(L"size",L"大きさ",2,1,10,1,true)
        .list(L"unit",L"単位",{{L"gb",L"ギガ",L"GB"},{L"mb",L"メガ"}},L"mb").separator().progress(.25,L"残り").label(L"終");
    std::wstring error;
    const auto read=parsePluginView(view.result(),error);
    CHECK(read.has_value());
    const std::wstring text=tools::describeDrawing(*read);
    for(const wchar_t* line:{L"  group \"組\"\n    row\n      icon U+E950 \"絵\"\n      text \"題\" title\n      spacer\n      badge \"新\" warning\n",
        L"  toggle auto \"自動\" on\n",L"  slider size \"大きさ\" 2 (1 to 10) disabled\n",
        L"  list unit \"単位\"\n    entry gb \"ギガ\" \"GB\"\n    entry mb \"メガ\" chosen\n",L"  separator\n",
        L"  progress 0.25 \"残り\"\n",L"  label \"終\"\n"})CHECK(text.find(line)!=std::wstring::npos);
    luardex::View later;
    later.image(L"media.artwork",96,L"絵").field(L"entry",L"項目",L"牛乳",L"入力",true).field(L"note",L"メモ",{},{},false,true)
        .grid(2,{{L""},{L"1",L"accent",true},{L"2",L"danger"}}).chart({0,.5,1},L"CPU",L"#20C060");
    const auto parts=parsePluginView(later.result(),error);
    CHECK(parts.has_value());
    CHECK(tools::describeDrawing(*parts)==L"column\n  image media.artwork 96 \"絵\"\n  field entry \"項目\" \"牛乳\" hint \"入力\" live\n"
        L"  field note \"メモ\" \"\" disabled\n  grid 2\n    cells \"\" \"1\" accent strong\n    cells \"2\" danger\n"
        L"  chart 48 \"CPU\" 0 0.5 1 #20C060\n");
}

struct Outcome {
    int code{};
    std::wstring phase,last,message,drawn; // Of the last step, which is that of the result as a whole.
    std::wstring text;
};
Outcome play(const PluginManifest& manifest,const std::string& steps,bool show=false,const fs::path& data={}) {
    std::wstring error;
    const auto script=tools::parsePluginScript("{\"steps\":["+steps+"]}",manifest,error);
    if(!script)std::fprintf(stderr,"%s\n",winrt::to_string(error).c_str());
    CHECK(script.has_value());
    tools::Report report;
    Outcome outcome;
    outcome.code=tools::runPluginScript(manifest,*script,show,report,data);
    const auto all=report.result(outcome.code);
    CHECK(all.GetNamedBoolean(L"ok")==(outcome.code==0));
    const auto list=all.GetNamedArray(L"steps");
    CHECK(list.Size()>0);
    const auto last=list.GetObjectAt(list.Size()-1);
    outcome.phase=last.GetNamedString(L"phase");
    CHECK(all.GetNamedString(L"phase")==outcome.phase);
    outcome.last=last.GetNamedString(L"code");
    CHECK(all.GetNamedString(L"code")==outcome.last&&(outcome.last==L"ok")==(outcome.code==0));
    outcome.message=last.GetNamedString(L"message");
    outcome.drawn=last.GetNamedString(L"drawn",L"");
    outcome.text=report.text();
    return outcome;
}
// Whether every step held. What did not is written out: beside other tests it can be the time.
bool holds(const Outcome& outcome) {
    if(outcome.code||outcome.last!=L"ok")std::fprintf(stderr,"%s\n",winrt::to_string(outcome.text).c_str());
    return outcome.code==0&&outcome.last==L"ok";
}
// Why the reader refuses a script; empty where it does not.
std::wstring refused(const PluginManifest& manifest,const std::string& script) {
    std::wstring error;
    return tools::parsePluginScript(script,manifest,error)?std::wstring{}:error;
}
void scripts(const fs::path& topbar,const fs::path& widgets,const fs::path& panels,const fs::path& finders) {
    const auto bar=loadPluginManifest(topbar),desk=loadPluginManifest(widgets);
    const auto board=loadPluginManifest(panels),finder=loadPluginManifest(finders);
    CHECK(bar.manifest&&desk.manifest&&board.manifest&&finder.manifest);

    CHECK(!refused(*finder.manifest,R"({"steps":[{"do":"search"}]})").empty());
    const auto search=[&](const std::string& query){
        return refused(*finder.manifest,R"({"steps":[{"do":"search","query":")"+query+R"("}]})");
    };
    CHECK(search(std::string(256,'a')).empty());
    CHECK(!search(std::string(257,'a')).empty());
    std::string supplementary;
    for(int i=0;i<128;++i)supplementary+=R"(\uD83D\uDE00)";
    CHECK(search(supplementary).empty());
    CHECK(!search(supplementary+"a").empty());

    // What the user could not choose is not chosen: a panel that no button opens, a result that is not there.
    CHECK(play(*board.manifest,R"({"do":"panel","id":"typo"})").last==L"panel_missing");
    CHECK(play(*board.manifest,R"({"do":"use","panel":"typo","id":"plus"})").last==L"panel_missing");
    CHECK(holds(play(*board.manifest,R"({"do":"use","panel":"status","id":"plus","redraw":true,"within":5000})")));
    CHECK(play(*finder.manifest,R"({"do":"search","query":"1+1"},{"do":"activate","id":"typo"})").last==L"result_missing");

    // Scripts that hold. They get more time than the usual 500 ms: a busy computer is not a fault of the plugin.
    const auto held=play(*bar.manifest,R"x({"do":"topbar","contains":["text \"Hello\"","(light)"],"lacks":"dark"},
        {"do":"press","id":"greet","redraw":true,"within":5000},{"do":"topbar","changes":true})x",true);
    CHECK(holds(held));
    CHECK(held.text.find(L"    text \"Hello\"\n")!=std::wstring::npos); // --show has the drawings.
    CHECK(play(*bar.manifest,R"({"do":"topbar"})").text.find(L"Hello")==std::wstring::npos);

    // Each way not to hold has its own code, exit code 4, and says what was drawn.
    const auto missing=play(*bar.manifest,R"({"do":"topbar","contains":"Good bye"})");
    CHECK(missing.code==4&&missing.last==L"mismatch"&&missing.message.find(L"Good bye")!=std::wstring::npos);
    CHECK(missing.drawn.find(L"text \"Hello\"")!=std::wstring::npos);
    CHECK(play(*bar.manifest,R"({"do":"topbar","lacks":"Hello"})").last==L"mismatch");
    CHECK(play(*bar.manifest,R"({"do":"topbar"},{"do":"topbar","changes":true})").last==L"unchanged");
    CHECK(play(*bar.manifest,R"({"do":"topbar","changes":true})").last==L"mismatch"); // Nothing to compare with.
    CHECK(play(*bar.manifest,R"({"do":"press","id":"gone"})").last==L"button_missing");
    // The template does not ask to be drawn after its settings change: the host does that by itself.
    const auto quiet=play(*bar.manifest,R"({"do":"topbar"},{"do":"settings","values":{"greeting":"Hi"},"redraw":true,"within":200})");
    CHECK(quiet.code==4&&quiet.last==L"no_redraw");
    CHECK(play(*bar.manifest,R"({"do":"wait","redraw":true,"within":100})").last==L"no_redraw");
    // A request of the step before does not count for it, however late it comes. Told apart by every run.
    for(int run=0;run<5;++run)
        CHECK(play(*bar.manifest,R"({"do":"topbar"},{"do":"press","id":"greet"},
            {"do":"settings","values":{"greeting":"Hi"},"redraw":true,"within":100})").last==L"no_redraw");
    CHECK(holds(play(*bar.manifest,R"({"do":"topbar"},{"do":"press","id":"greet"},{"do":"wait","redraw":true,"within":5000})")));
    // Nor does one that a drawing of the script already shows.
    for(int run=0;run<5;++run)
        CHECK(play(*desk.manifest,R"({"do":"use","widget":"counter","id":"plus"},{"do":"widget","id":"counter","contains":"1"},
            {"do":"wait","redraw":true,"within":100})").last==L"no_redraw");
    // Between two inputs the panel is as the application would show it: this button is enabled by the first.
    const auto turns=play(*desk.manifest,R"({"do":"widget","id":"counter"},{"do":"use","widget":"counter","id":"plus","redraw":true},
        {"do":"use","widget":"counter","id":"minus","redraw":true},{"do":"use","widget":"counter","id":"minus"})");
    CHECK(turns.code==4&&turns.last==L"part_disabled"&&turns.message.starts_with(L"use minus")&&
        turns.text.find(L"step 3 ok")!=std::wstring::npos);

    // A widget step may place the widget at another size, within what a manifest may declare. It stays at that size,
    // as it keeps its settings, so that what a later step operates is what was looked at.
    CHECK(holds(play(*desk.manifest,R"x({"do":"widget","id":"system","contains":"起動してから"},
        {"do":"widget","id":"system","size":{"width":260,"height":80},"contains":"progress","lacks":"起動してから","changes":true},
        {"do":"widget","id":"system","lacks":"起動してから"},{"do":"hide-widget","id":"system"},
        {"do":"widget","id":"system","lacks":"起動してから"},
        {"do":"widget","id":"system","size":{"width":260,"height":150},"contains":"起動してから","changes":true})x")));
    for(const char* size:{R"({"width":120,"height":48})",R"({"width":480,"height":480})"})
        CHECK(refused(*desk.manifest,R"({"steps":[{"do":"widget","id":"system","size":)"+std::string(size)+"}]}").empty());
    for(const char* size:{R"({"width":119,"height":48})",R"({"width":481,"height":48})",R"({"width":120,"height":47})",
        R"({"width":120,"height":481})",R"({"width":200.5,"height":100})",R"({"width":"200","height":100})",R"({"width":200})",
        R"({"height":100})",R"({})",R"({"width":200,"height":100,"depth":1})",R"([200,100])",R"("200x100")"}){
        const auto why=refused(*desk.manifest,R"({"steps":[{"do":"widget","id":"system","size":)"+std::string(size)+"}]}");
        if(!why.starts_with(L"Step 1: \"size\""))std::fprintf(stderr,"%s: %s\n",size,winrt::to_string(why).c_str());
        CHECK(why.starts_with(L"Step 1: \"size\""));
    }
    CHECK(refused(*desk.manifest,R"({"steps":[{"do":"widget","id":"system","style":"bold"}]})").starts_with(L"Step 1: no style \"bold\""));
    CHECK(refused(*desk.manifest,R"({"steps":[{"do":"hide-widget","id":"system","size":{"width":200,"height":100}}]})").size());

    CHECK(play(*desk.manifest,R"({"do":"widget","id":"counter"},{"do":"use","widget":"counter","id":"minus"})").last==L"part_disabled");
    CHECK(play(*desk.manifest,R"({"do":"use","widget":"counter","id":"other"})").last==L"part_missing");
    CHECK(play(*desk.manifest,R"({"do":"use","widget":"counter","id":"plus","value":true})").last==L"value");
    CHECK(play(*desk.manifest,R"({"do":"hide-widget","id":"clock"})").last==L"not_shown");

    // What a script may not say is refused before the plugin is started, with the number of the step.
    CHECK(refused(*bar.manifest,"steps").size());
    CHECK(refused(*bar.manifest,R"({"steps":[]})").size());
    CHECK(refused(*bar.manifest,R"({"steps":[{"do":"topbar"}],"note":1})").size());
    for(const char* step:{R"({"do":"look"})",R"({"contains":"x"})",R"({"do":"topbar","contain":"x"})",R"({"do":"topbar","contains":[]})",
        R"({"do":"topbar","contains":""})",R"({"do":"press"})",R"({"do":"press","id":"No Id"})",R"({"do":"panel","id":"p"})",
        R"({"do":"widget","id":"clock"})",R"({"do":"search","query":"x"})",R"({"do":"quick-action","id":"x"})",
        R"({"do":"event","name":"media.changed"})",R"({"do":"event","name":"clock.changed"})",R"({"do":"settings"})",
        R"({"do":"settings","values":{"greting":"x"}})",R"({"do":"settings","values":{"greeting":5}})",
        R"({"do":"press","id":"greet","within":100})",R"({"do":"wait"})",R"({"do":"wait","ms":100000})",R"({"do":"wait","ms":5,"redraw":true})"}){
        const auto why=refused(*bar.manifest,R"({"steps":[{"do":"topbar"},)"+std::string(step)+"]}");
        if(!why.starts_with(L"Step 2: "))std::fprintf(stderr,"%s: %s\n",step,winrt::to_string(why).c_str());
        CHECK(why.starts_with(L"Step 2: "));
    }
    CHECK(refused(*desk.manifest,R"({"steps":[{"do":"use","widget":"clock","panel":"p","id":"x"}]})").size());
    CHECK(refused(*desk.manifest,R"({"steps":[{"do":"widget","id":"counter","settings":{"a":1}}]})").size());
    for(const std::string& rest:{std::string(R"("text":1)"),std::string(R"("text":"a\nb")"),"\"text\":\""+std::string(129,'a')+"\"",
        std::string(R"("text":"a","value":1)"),std::string(R"("text":"a","item":"b")"),std::string(R"("committed":true)"),
        std::string(R"("text":"a","committed":1)")})
        CHECK(refused(*desk.manifest,R"({"steps":[{"do":"use","widget":"counter","id":"x",)"+rest+"}]}").size());
    CHECK(refused(*desk.manifest,R"({"steps":[{"do":"use","widget":"counter","id":"x","text":"","committed":false}]})").empty());
    CHECK(play(*desk.manifest,R"({"do":"use","widget":"counter","id":"plus","text":"a"})").last==L"value");
    CHECK(refused(*desk.manifest,R"({"steps":[{"do":"widget","id":"clock","settings":{"seconds":true}}]})").empty());
}

// A plugin that stops answering, ends or talks nonsense: each is told apart from a drawing that does not fit.
// One that ends by itself, or whose last words are nonsense, fails too. What it logged does not hide that.
void broken(const fs::path& program,const fs::path& work) {
    const char *draw=R"({"do":"topbar","contains":"nowhere"})",*idle=R"({"do":"wait","ms":300})";
    // The one that behaves has its result chosen, which the template cannot show without writing to the clipboard.
    const char* choose=R"({"do":"search","query":"abc","contains":"result length \"3\""},{"do":"activate","id":"length"})";
    // Text goes to a field, before Enter only to a live one, and nothing else does. A cleared field sends an empty text.
    const char* type=R"x({"do":"use","widget":"board","id":"entry","text":"牛","committed":false,"redraw":true,"within":5000},
        {"do":"widget","id":"board","contains":["text \"entry typed [牛]\"","field entry \"Entry\" \"\" hint \"Type here\" live"]},
        {"do":"use","widget":"board","id":"note","text":"","redraw":true,"within":5000},
        {"do":"widget","id":"board","contains":"text \"note done []\""})x";
    const char* pause=R"({"do":"use","widget":"board","id":"note","text":"a","committed":false})";
    const char* press=R"({"do":"use","widget":"board","id":"entry"})";
    const char* closed=R"({"do":"use","widget":"board","id":"shut","text":"a"})";
    // A size is of the widget it was given to: another one is still drawn as large as it asks to be.
    const char* sized=R"x({"do":"widget","id":"board","size":{"width":200,"height":150},"contains":"text \"172 x 122\""},
        {"do":"widget","id":"other","contains":"text \"272 x 172\""},{"do":"widget","id":"board","contains":"text \"172 x 122\""})x";
    const char* slow=R"({"do":"search","query":"slow"})";
    // says: what the message tells the author to do. Nothing of the kind where the reason is enough.
    struct Case { const char* mode; const char* steps; const wchar_t* code; const wchar_t* says{}; };
    const wchar_t* quiet=L"Standard output is for the protocol only";
    for(const auto& [mode,steps,code,says]:std::initializer_list<Case>{
        {"hang",draw,L"timeout",L"A drawing has to be answered within 500 ms, with the handling of the inputs and events"},
        {"exit-mid",draw,L"exited"},{"garbage",draw,L"protocol",L"in UTF-8 without a BOM, with \"jsonrpc\":\"2.0\""},{"long-line",draw,L"protocol",L"one line of at most"},{"logs",draw,L"mismatch"},
        {"orphan",idle,L"exited"},{"last-words",idle,L"protocol",quiet},{"search-slow",slow,L"timeout",L"search() has to return at once"},
        {"ignore-shutdown",idle,L"timeout",L"within 500 ms of being told to shut down: cancel the waits"},
        {"search",choose,L"ok"},{"parts",type,L"ok"},{"parts",sized,L"ok"},{"parts",pause,L"value"},{"parts",press,L"value"},{"parts",closed,L"part_disabled"}}){
        const auto folder=work/L"broken"/mode;
        // The work tree starts empty. Reuse the same executable for all five parts scripts,
        // but still start and shut down a separate process for each one.
        if(fs::create_directories(folder)){
            fs::copy_file(program,folder/L"plugin.exe");
            put(folder/L"mode.txt",mode);
        }
        put(folder/L"plugin.json","{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"test.broken\",\"name\":\"n\",\"version\":\"1.0.0\","
            "\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\",\"search\",\"widget\"],\"permissions\":[\"launcher:query\"],"
            "\"widgets\":[{\"id\":\"board\",\"name\":\"n\"},{\"id\":\"other\",\"name\":\"n\",\"width\":300,\"height\":200}]}");
        const auto loaded=loadPluginManifest(folder);
        CHECK(loaded.manifest.has_value());
        auto outcome=play(*loaded.manifest,steps);
        // Each mode is a new copy of the program, whose first start can take seconds while it is checked for viruses.
        // That says nothing about what is looked at here, so it is tried again.
        for(int again=0;again<3&&outcome.phase==L"initialize"&&outcome.last==L"timeout";++again){
            std::fprintf(stderr,"%s: the program was slow to start; trying again\n",mode);
            outcome=play(*loaded.manifest,steps);
        }
        // Timing out at initialization cannot verify that a hanging render is detected.
        const bool rightPhase=outcome.phase!=L"initialize"&&
            (std::string_view(mode)!="hang"||outcome.phase==L"step 1 topbar");
        if(!rightPhase||outcome.last!=code||outcome.code!=(std::wstring_view(code)==L"ok"?0:4)){
            const char* which=steps==type?"/type":steps==sized?"/size":steps==pause?"/uncommitted":
                steps==press?"/press":steps==closed?"/disabled":"";
            std::fprintf(stderr,"%s%s: expected %ls, got exit %d\n%s",mode,which,code,outcome.code,
                winrt::to_string(outcome.text).c_str());
        }
        CHECK(rightPhase);
        CHECK(outcome.code==(std::wstring_view(code)==L"ok"?0:4)&&outcome.last==code);
        if(says&&outcome.message.find(says)==std::wstring::npos)std::fprintf(stderr,"%s: %s\n",mode,winrt::to_string(outcome.message).c_str());
        CHECK(says?outcome.message.find(says)!=std::wstring::npos:outcome.message.find(quiet)==std::wstring::npos);
    }
    // smoke waits for the invalidate() that --expect-change asks for.
    const auto parts=loadPluginManifest(work/L"broken"/L"parts");
    CHECK(parts.manifest.has_value());
    tools::Report report;
    CHECK(tools::smokePlugin(*parts.manifest,{L"open",{},{},true},report)==4);
    CHECK(std::wstring(report.result(4).Stringify()).find(L"Call luardex::invalidate()")!=std::wstring::npos);
}

// What a wrong plugin.json is told: the key and what it takes, without what was written.
void manifests(const fs::path& work) {
    const auto folder=work/L"manifests";
    put(folder/L"plugin.exe","");
    const auto reason=[&](const std::string& rest) {
        return parsePluginManifest("{\"manifestVersion\":1,\"apiVersion\":0,"+rest+"}",folder).error;
    };
    const std::string named="\"id\":\"test.reason\",\"name\":\"n\",\"version\":\"1.0.0\",\"entry\":\"plugin.exe\"";
    const auto widgets=[&](const std::string& list){return reason(named+",\"contributes\":[\"widget\"],\"widgets\":["+list+"]");};
    const auto fields=[&](const std::string& list){return reason(named+",\"settings\":{\"schemaVersion\":1,\"fields\":["+list+"]}");};
    struct Case { std::wstring told; const wchar_t* expected; };
    for(const auto& [told,expected]:std::initializer_list<Case>{
        {reason("\"id\":\"test.reason\""),L"missing text field: name takes 1 to 64 characters"},
        {reason("\"name\":\"n\""),L"missing text field: id takes 3 to 64 characters"},
        {reason("\"id\":\"test.reason\",\"name\":\"n\",\"version\":1"),L"missing text field: version takes 5 to 20 characters"},
        {reason(named+",\"quickActions\":[{\"id\":\"a\",\"label\":\"l\",\"glyph\":\"SecretValue\"}]"),
            L"invalid value: quickActions[0].glyph takes 1 character, without"},
        {widgets("{\"id\":\"a\",\"name\":\"n\"},\"SecretValue\""),L"not a list of objects: widgets[1] takes an object"},
        {reason("\"id\":\"SecretValue\",\"name\":\"n\""),L"invalid id: id takes 3 to 64 characters"},
        {reason("\"id\":\"test.reason\",\"name\":\"a\\tb\""),L"invalid value: name takes 1 to 64 characters, without control characters"},
        {reason(named+",\"contributes\":[\"SecretValue\"]"),L"unknown value in contributes (a newer Luardex may be needed); contributes takes topbar, widget, panel, search"},
        {reason(named+",\"permissions\":\"SecretValue\""),L"not a list: permissions takes launcher:query, events:theme"},
        {reason(named+",\"requires\":[\"SecretValue\"]"),L"invalid value: requires takes names of 1 to 32 characters"},
        {widgets("{\"id\":\"a\",\"name\":\"n\"},{\"id\":\"b\",\"name\":\"n\",\"width\":10}"),L"invalid widget width: widgets[1].width takes a whole number from 120 to 480"},
        {widgets("{\"id\":\"a\",\"name\":\"n\",\"height\":481}"),L"invalid widget height: widgets[0].height takes a whole number from 48 to 480"},
        {widgets("{\"id\":\"a\",\"name\":\"n\",\"sizes\":[]}"),L"invalid widget sizes: widgets[0].sizes takes a list of 1 to 4 objects"},
        {widgets("{\"id\":\"a\",\"name\":\"n\",\"sizes\":[{\"name\":\"s\"},{\"name\":\"l\",\"width\":481}]}"),
            L"invalid widget width: widgets[0].sizes[1].width takes a whole number from 120 to 480"},
        {widgets("{\"id\":\"a\",\"name\":\"n\",\"styles\":\"SecretValue\"}"),L"invalid widget styles: widgets[0].styles takes a list of 1 to 4 objects"},
        {widgets("{\"id\":\"a\",\"name\":\"n\",\"styles\":[{\"id\":\"x\",\"name\":\"s\"},{\"id\":\"x\",\"name\":\"t\"}]}"),
            L"repeated widget style id: widgets[0].styles[1].id is that of an earlier one"},
        {widgets("{\"id\":\"a\"}"),L"missing text field: widgets[0].name takes 1 to 32 characters"},
        {widgets("{\"id\":\"SecretValue\",\"name\":\"n\"}"),L"invalid widget id: widgets[0].id takes 1 to 32 characters of a-z"},
        {widgets("{\"id\":\"a\",\"name\":\"n\",\"settings\":{\"schemaVersion\":1,\"fields\":[{\"key\":\"k\",\"label\":\"l\",\"type\":\"string\",\"maxLength\":500,\"default\":\"\"}]}}"),
            L"invalid widget settings definition: widgets[0].settings.fields[0].maxLength takes a whole number from 1 to 128"},
        {fields("{\"key\":\"a\",\"label\":\"l\",\"type\":\"boolean\",\"default\":true},{\"key\":\"b\",\"label\":\"l\",\"type\":\"SecretValue\"}"),
            L"invalid plugin settings definition: settings.fields[1].type takes \"boolean\""},
        {fields("{\"key\":\"a\",\"label\":\"l\",\"type\":\"boolean\"}"),L"settings.fields[0].default is missing or of another type"},
        {fields("{\"key\":\"a\",\"label\":\"l\",\"type\":\"enum\",\"choices\":[\"x\",\"x\"],\"default\":\"x\"}"),L"settings.fields[0].choices[1] takes 1 to 32 characters, without control characters"},
        {reason(named+",\"settings\":[]"),L"invalid plugin settings definition: settings takes an object"}}){
        const bool fits=told.starts_with(expected)||told.find(expected)!=std::wstring::npos;
        if(!fits||told.find(L"SecretValue")!=std::wstring::npos)std::fprintf(stderr,"%s\n",winrt::to_string(told).c_str());
        CHECK(fits&&told.find(L"SecretValue")==std::wstring::npos);
        // The application still says that it is the author's matter, and shows no English as if it were its own.
        CHECK(describePluginReason(told).starts_with(told.starts_with(L"unknown value in ")?L"新しい版の":L"プラグインに誤りがあります（"));
    }
    // The application shows these in its dialogs: what a plugin wrote as its program is not part of them.
    CHECK(reason("\"id\":\"test.reason\",\"name\":\"n\",\"version\":\"1.0.0\",\"entry\":\"SecretValue.exe\"")==L"entry not found");
    // The reasons that the application has words of its own for are as they were.
    fs::create_directories(folder/L"empty");
    CHECK(loadPluginManifest(folder/L"empty").error==L"plugin.json not found");
    CHECK(parsePluginManifest("{\"manifestVersion\":2}",folder).error==L"unsupported manifestVersion");
    CHECK(parsePluginManifest("{\"manifestVersion\":1,\"apiVersion\":9}",folder).error==L"unsupported apiVersion");
    CHECK(parsePluginManifest("{\"manifestVersion\":\"1\",\"apiVersion\":0}",folder).error==L"unsupported manifestVersion");
    CHECK(parsePluginManifest("{\"manifestVersion\":1,\"apiVersion\":\"0\"}",folder).error==L"unsupported apiVersion");
}

// The cases that the schema is checked against on Linux (tests/portable/test_plugin_script_schema.py), read by the
// application: a manifest that an editor accepts is one that runs, but for what the file gives a reason for.
void sameCases(const fs::path& repository,const fs::path& work) {
    const auto folder=work/L"cases";
    put(folder/L"plugin.exe","");
    put(folder/L"bin"/L"plugin.exe","");
    const auto document=json(get(repository/L"tests/plugins/fixtures/manifest-cases.json"));
    unsigned accepted=0,refused=0,wrong=0;
    for(const auto& value:document.GetNamedArray(L"cases")){
        const auto each=value.GetObject();
        auto manifest=JsonObject::Parse(document.GetNamedObject(L"base").Stringify());
        for(const auto& pair:each.GetNamedObject(L"with"))manifest.SetNamedValue(pair.Key(),pair.Value());
        const auto read=parsePluginManifest(winrt::to_string(manifest.Stringify()),folder);
        // As validate judges it: also what the application would only leave out of a name, and the picture.
        std::wstring why=read.manifest?read.manifest->textProblem:read.error;
        if(read.manifest&&why.empty()&&!read.manifest->preview.empty())parsePluginPreview(read.manifest->preview,why);
        const bool ok=read.manifest&&why.empty(),expected=each.GetNamedBoolean(L"host");
        ++(ok?accepted:refused);
        if(ok==expected)continue;
        ++wrong;
        std::fprintf(stderr,"%s: %s\n",winrt::to_string(each.GetNamedString(L"name")).c_str(),ok?"accepted":winrt::to_string(why).c_str());
    }
    CHECK(accepted&&refused&&!wrong);
}

// The templates show how a plugin looks before it has run, and the widgets how it keeps something.
void examples(const fs::path& topbar,const fs::path& widgets,const fs::path& panels,const fs::path& finders,const fs::path& work) {
    for(const auto* folder:{&topbar,&widgets,&panels,&finders}){
        const auto loaded=loadPluginManifest(*folder);
        std::wstring error;
        CHECK(loaded.manifest&&!loaded.manifest->preview.empty()&&parsePluginPreview(loaded.manifest->preview,error));
    }
    const auto desk=loadPluginManifest(widgets);
    CHECK(desk.manifest.has_value());
    const auto data=work/L"data"/L"widgets"; // Not there yet: the plugin makes it.
    CHECK(holds(play(*desk.manifest,R"({"do":"widget","id":"counter","contains":"number 0"},
        {"do":"use","widget":"counter","id":"plus","redraw":true,"within":5000},
        {"do":"use","widget":"counter","id":"plus","redraw":true,"within":5000})",false,data)));
    CHECK(holds(play(*desk.manifest,R"({"do":"widget","id":"counter","contains":"number 2"},
        {"do":"use","widget":"counter","id":"reset","redraw":true,"within":5000})",false,data)));
    CHECK(holds(play(*desk.manifest,R"({"do":"widget","id":"counter","contains":"number 0"})",false,data)));
    // What the file says beyond what the counter counts to, or instead of a number, is not taken over.
    for(const auto* saved:{"2000000000","2147483647","1000001","99999999999999","-1","many"}){
        put(data/L"count.txt",saved);
        CHECK(holds(play(*desk.manifest,R"({"do":"widget","id":"counter","contains":"number 0 "})",false,data)));
    }
    put(data/L"count.txt","999999");
    // Outside CHECK: its text of a raw string with a quoted quote does not compile.
    const char* full=R"x({"do":"widget","id":"counter","contains":"number 999999 "},
        {"do":"use","widget":"counter","id":"plus","redraw":true,"within":5000},
        {"do":"widget","id":"counter","contains":["number 1000000 ","button plus \"増やす\" disabled"]})x";
    CHECK(holds(play(*desk.manifest,full,false,data)));
    // Without a folder it still counts, and keeps nothing.
    CHECK(holds(play(*desk.manifest,R"({"do":"use","widget":"counter","id":"plus","redraw":true,"within":5000},
        {"do":"widget","id":"counter","contains":"number 1"})")));
    CHECK(holds(play(*desk.manifest,R"({"do":"widget","id":"counter","contains":"number 0"})")));
}

void scaffolds(const fs::path& repository,const fs::path& work) {
    CHECK(tools::programName(L"io.github.someone.my-clock")==L"MyClock");
    CHECK(tools::programName(L"someone.3d-view")==L"Plugin3dView");
    // A package cannot carry a file that is named as a device, so the program gets another name.
    CHECK(tools::programName(L"someone.con")==L"PluginCon"&&tools::programName(L"someone.c-on")==L"PluginCOn");
    CHECK(tools::programName(L"someone.com1")==L"PluginCom1"&&tools::programName(L"someone.console")==L"Console");
    const auto templates=repository/L"sdk/templates";
    const auto kinds=tools::pluginTemplates(templates);
    CHECK(kinds==(std::vector<std::wstring>{L"cpp-panel",L"cpp-search",L"cpp-topbar",L"cpp-widgets"}));
    std::wstring error;
    for(const auto& kind:kinds){
        const auto out=work/L"新しい プラグイン"/kind;
        const auto made=tools::createPlugin({templates,kind,out,L"io.github.someone.my-clock",L"時計 \"新\""},error);
        CHECK(made&&made->program==L"MyClock"&&made->files>=5);
        // Everything that names the template names the plugin instead, and the manifest fits its program.
        const auto manifest=json(get(out/L"plugin.json"));
        CHECK(manifest.GetNamedString(L"id")==L"io.github.someone.my-clock"&&manifest.GetNamedString(L"name")==L"時計 \"新\"");
        CHECK(manifest.GetNamedString(L"entry")==L"MyClock.exe");
        const auto build=get(out/L"CMakeLists.txt");
        CHECK(build.find("luardex_add_plugin(MyClock ")!=std::string::npos&&build.find("project(MyClock ")!=std::string::npos);
        const auto before=json(get(templates/kind/L"plugin.json"));
        const auto oldId=winrt::to_string(before.GetNamedString(L"id")),oldEntry=winrt::to_string(before.GetNamedString(L"entry"));
        for(const auto& file:fs::recursive_directory_iterator(out)){
            if(!file.is_regular_file())continue;
            const auto bytes=get(file.path());
            CHECK(bytes.find(oldId)==std::string::npos&&bytes.find(oldEntry.substr(0,oldEntry.size()-4))==std::string::npos);
        }
        put(out/L"MyClock.exe","x");
        const auto loaded=loadPluginManifest(out);
        CHECK(loaded.manifest&&pluginRunnable(*loaded.manifest));
        // Its script fits its manifest.
        CHECK(refused(*loaded.manifest,get(out/L"test.json")).empty());
    }
    // Nothing is written over, and nothing half made stays.
    const auto taken=work/L"新しい プラグイン"/L"cpp-topbar";
    const auto kept=get(taken/L"main.cpp");
    const auto count=[&]{return std::distance(fs::directory_iterator(work),fs::directory_iterator{});};
    const auto entries=count();
    CHECK(!tools::createPlugin({templates,L"cpp-panel",taken,L"a.b",L""},error)&&error.size()&&get(taken/L"main.cpp")==kept);
    for(const auto& bad:std::initializer_list<tools::ScaffoldRequest>{{templates,L"cpp-none",work/L"n",L"a.b",L""},
        {templates,L"..",work/L"n",L"a.b",L""},{templates,L"cpp-topbar",work/L"n",L"single",L""},
        {templates,L"cpp-topbar",work/L"n",L"A.b",L""},{templates,L"cpp-topbar",work/L"n",L"a.b",std::wstring(65,L'x')},
        {work/L"none",L"cpp-topbar",work/L"n",L"a.b",L""},
        // No package could have these: a device name first, and a program with too long a name.
        {templates,L"cpp-topbar",work/L"n",L"con.sample",L""},{templates,L"cpp-topbar",work/L"n",L"a."+std::wstring(61,L'b'),L"b"}}){
        error.clear();
        CHECK(!tools::createPlugin(bad,error)&&!error.empty());
    }
    CHECK(count()==entries&&!fs::exists(work/L"n"));
    // An empty folder is used, and the name comes from the id where none is given.
    fs::create_directories(work/L"empty");
    const auto plain=tools::createPlugin({templates,L"cpp-topbar",work/L"empty",L"a.my-bar",L""},error);
    CHECK(plain&&plain->name==L"my-bar"&&fs::exists(work/L"empty/main.cpp"));
    // The folder one is in, which cannot be replaced, and one with a separator at the end.
    fs::create_directories(work/L"here");
    const auto before=fs::current_path();
    fs::current_path(work/L"here");
    const auto here=tools::createPlugin({templates,L"cpp-widgets",L".",L"a.my-bar",L""},error);
    fs::current_path(before);
    if(!here)std::fprintf(stderr,"%s\n",winrt::to_string(error).c_str());
    const auto entriesOf=[](const fs::path& folder){return std::distance(fs::directory_iterator(folder),fs::directory_iterator{});};
    CHECK(here&&fs::exists(work/L"here/main.cpp")&&entriesOf(work/L"here")==entriesOf(templates/L"cpp-widgets"));
    CHECK(tools::createPlugin({templates,L"cpp-topbar",(work/L"deep/er/").wstring(),L"a.my-bar",L""},error)&&fs::exists(work/L"deep/er/main.cpp"));
    // A folder that has the name of the one it works in, and is not its own, stays.
    const auto other=work/(L"mine.new-"+std::to_wstring(GetCurrentProcessId()));
    put(other/L"kept.txt","kept");
    CHECK(!tools::createPlugin({templates,L"cpp-topbar",work/L"mine",L"a.my-bar",L""},error)&&get(other/L"kept.txt")=="kept");
    // Where it cannot be written, the folders on the way go again.
    put(work/L"file","x");
    CHECK(!tools::createPlugin({templates,L"cpp-topbar",work/L"file/sub/dir",L"a.my-bar",L""},error)&&get(work/L"file")=="x");
}
}

int wmain(int argc,wchar_t** argv) {
    if(argc!=8)return 2;
    winrt::init_apartment();
    const fs::path repository=argv[1],work=argv[7];
    CHECK(work.filename()!=L"."&&work.parent_path().filename()==L"PluginAuthoring"); // It is emptied below.
    fs::remove_all(work);
    fs::create_directories(work);
    values();
    names(repository);
    drawings();
    manifests(work);
    sameCases(repository,work);
    examples(argv[2],argv[3],argv[4],argv[5],work);
    scripts(argv[2],argv[3],argv[4],argv[5]);
    broken(argv[6],work);
    scaffolds(repository,work);
    std::puts("Plugin authoring: SDK values, event names, drawings, scripts and new plugins hold.");
}
