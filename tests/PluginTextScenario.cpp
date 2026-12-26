// Which symbols a name or a description of a plugin may carry (plugins/plugin_text.h): the application and
// LuardexPluginTool refuse the same ones when a plugin is added or made, and a plugin already there is shown
// without them. No plugin is started, so the "programs" are a few bytes of text.
#include "plugins/plugin_manifest.h"
#include "plugins/plugin_package.h"
#include "plugins/plugin_text.h"
#include "plugins/plugin_values.h"
#include "update/package.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

#define CHECK(condition) check((condition),#condition,__LINE__)

namespace {
using namespace dx;
using namespace winrt::Windows::Data::Json;

void check(bool ok,const char* text,int line) {
    if(ok)return;
    std::fprintf(stderr,"line %d: %s\n",line,text);
    std::exit(1);
}
void put(const fs::path& file,const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out<<bytes;
    CHECK(out.good());
}
std::string get(const fs::path& file) {
    std::ifstream in(file,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
// A JSON string in ASCII, so that any symbol can be written, also half of a pair.
std::string jsonText(std::wstring_view text) {
    std::string out="\"";
    for(const wchar_t c:text){
        if(c>=0x20&&c<0x7f&&c!=L'"'&&c!=L'\\')out+=static_cast<char>(c);
        else{
            char escape[8]{};
            std::snprintf(escape,sizeof(escape),"\\u%04x",static_cast<unsigned>(c));
            out+=escape;
        }
    }
    return out+"\"";
}
// Every text of a plugin.json that is shown.
struct Words {
    std::wstring name=L"Clock",widget=L"Face",label=L"Run",description=L"Does it",field=L"Pick",choice=L"one",
        other=L"two",widgetField=L"Size";
};
fs::path folderWith(const fs::path& folder,const Words& words) {
    put(folder/L"plugin.json","{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"test.text.sample\",\"name\":"+
        jsonText(words.name)+",\"version\":\"1.0.0\",\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\",\"widget\"],"
        "\"widgets\":[{\"id\":\"face\",\"name\":"+jsonText(words.widget)+",\"settings\":{\"schemaVersion\":1,\"fields\":["
        "{\"key\":\"size\",\"type\":\"boolean\",\"label\":"+jsonText(words.widgetField)+",\"default\":false}]}}],"
        "\"quickActions\":[{\"id\":\"run\",\"label\":"+jsonText(words.label)+",\"description\":"+jsonText(words.description)+
        "}],\"settings\":{\"schemaVersion\":1,\"fields\":[{\"key\":\"pick\",\"type\":\"enum\",\"label\":"+jsonText(words.field)+
        ",\"choices\":["+jsonText(words.choice)+","+jsonText(words.other)+"],\"default\":"+jsonText(words.choice)+"}]}}");
    put(folder/L"plugin.exe","MZ");
    return folder;
}
PluginManifest loaded(const fs::path& folder) {
    auto result=loadPluginManifest(folder);
    CHECK(result.manifest.has_value());
    return std::move(*result.manifest);
}

// The same file the script that builds the list is tested with (tests/registry/Test-Registry.ps1).
void checkCases(const fs::path& repository) {
    const auto cases=JsonObject::Parse(winrt::to_hstring(get(repository/L"tests/registry/text-cases.json")))
        .GetNamedArray(L"cases");
    CHECK(cases.Size()>150);
    for(const auto& value:cases){
        const auto each=value.GetObject();
        const std::wstring text{each.GetNamedString(L"text")};
        const bool printable=each.GetNamedBoolean(L"printable"),blank=each.GetNamedBoolean(L"blank");
        const auto shown=pluginShownText(text);
        const bool as=shown.altered!=printable&&(!printable||(shown.blank==blank&&shown.text==text));
        if(!as)std::fprintf(stderr,"case: %s\n",winrt::to_string(each.GetNamedString(L"why")).c_str());
        CHECK(as);
        CHECK(!pluginShownText(shown.text).altered); // What is shown is taken as it is.
    }
    CHECK(pluginShownText(L"a\u200B\u200Dあ").text==L"aあ");
    CHECK(pluginShownText(L"x\U000E0061y").text==L"xy"&&pluginShownText(L"x\U000E0061y").refused==0xE0061);
    CHECK(pluginShownText(L"a\u202Eb").refused==0x202E);
}

// A plugin that is already in its folder loads, and shows no refused symbol anywhere.
void checkShown(const fs::path& root) {
    Words words;
    words.name=L"Clo\u202Eck\u200B";
    words.widget=L"\u200B";
    words.label=L"Run\u00AD";
    words.description=L"Does\u2066 it";
    words.field=L"Pi\u200Bck";
    words.choice=L"one";
    words.other=L"one\u200B";
    words.widgetField=L"Si\u200Fze";
    const auto manifest=loaded(folderWith(root/L"plugin",words));
    CHECK(manifest.name==L"Clock");
    CHECK(manifest.widgets.size()==1&&manifest.widgets[0].name==L"face"); // Nothing to see: the id stands for it.
    CHECK(manifest.widgets[0].settings->fields[0].label==L"Size");
    CHECK(manifest.quickActions.size()==1&&manifest.quickActions[0].label==L"Run"&&
        manifest.quickActions[0].written==L"Run\u00AD");
    CHECK(manifest.quickActions[0].description==L"Does it");
    const auto& pick=manifest.settings->fields[0];
    CHECK(pick.label==L"Pick");
    // The values stay as declared; two that read alike are told apart.
    CHECK((pick.choices==std::vector<std::wstring>{L"one",L"one\u200B"}));
    CHECK((pick.shownChoices==std::vector<std::wstring>{L"one",L"one (2)"}));
    CHECK(pluginChoiceShown(pick,L"one\u200B")==L"one (2)"&&pluginChoiceWritten(pick,L"one (2)")==L"one\u200B");
    CHECK(pluginChoiceShown(pick,L"one")==L"one"&&pluginChoiceWritten(pick,L"one")==L"one");
    CHECK(pluginChoiceWritten(pick,L"gone")==L"gone");
    const auto chosen=readPluginValue(pick,pluginChoiceWritten(pick,L"one (2)"));
    CHECK(chosen&&std::get<std::wstring>(*chosen)==L"one\u200B");
    CHECK(manifest.textProblem.find(L"name")!=std::wstring::npos&&manifest.textProblem.find(L"U+202E")!=std::wstring::npos);
    CHECK(manifest.textProblem.find(L"Clo")==std::wstring::npos);
    const auto declared=describePluginDeclaration(manifest);
    CHECK(declared.find(L"Run")!=std::wstring::npos&&declared.find(L'\u00AD')==std::wstring::npos);

    // The record of an approval has the label as written, as it did before: nothing is asked again.
    const auto profile=root/L"profile";
    const std::wstring digest(64,L'a');
    CHECK(approvePlugin(profile,manifest,digest)&&pluginApproved(profile,manifest,digest));
    bool recorded=false;
    for(const auto& entry:fs::recursive_directory_iterator(profile))
        recorded=recorded||(entry.is_regular_file()&&get(entry.path()).find("run=Run\xc2\xad")!=std::string::npos);
    CHECK(recorded);
}

// Choices that read alike once shown: one with nothing to take out keeps its own words, whatever its place.
void checkNumbers() {
    const std::wstring written[]{L"one (2)",L"one\u200B",L"one",L"one\u2060",L"\u3000",L"\u9078\u629E\u80A2"};
    std::string choices;
    for(const auto& each:written)choices+=(choices.empty()?"":",")+jsonText(each);
    const auto settings=parsePluginSettings(JsonObject::Parse(winrt::to_hstring(
        "{\"schemaVersion\":1,\"fields\":[{\"key\":\"pick\",\"type\":\"enum\",\"label\":\"Pick\",\"choices\":["+choices+
        "],\"default\":\"one\"}]}")));
    CHECK(settings.has_value());
    const auto& pick=settings->fields[0];
    CHECK((pick.shownChoices==std::vector<std::wstring>{L"one (2)",L"one (3)",L"one",L"one (4)",
        L"\u9078\u629E\u80A2 (2)",L"\u9078\u629E\u80A2"}));
    for(size_t at=0;at<pick.choices.size();++at)
        CHECK(pick.choices[at]==written[at]&&pluginChoiceWritten(pick,pick.shownChoices[at])==written[at]&&
            pluginChoiceShown(pick,written[at])==pick.shownChoices[at]);
}

// The version of an installed copy that no longer loads is shown without the symbols too.
void checkInstalled(const fs::path& root) {
    std::wstring error;
    CHECK(packPlugin(folderWith(root/L"made",Words{}),root/L"made.luardex-plugin",error));
    put(root/L"plugins"/L"test.text.sample"/L"plugin.json",
        "{\"id\":\"test.text.sample\",\"version\":"+jsonText(L"9\u202E.0\u200B.0")+"}");
    const auto package=openPluginPackage(root/L"made.luardex-plugin",root/L"plugins",root/L"staging",error,luardexPluginHost());
    CHECK(package.has_value()&&package->installedVersion==L"9\u202E.0\u200B.0");
    const auto asked=describePluginPackage(*package);
    CHECK(asked.find(L"9.0.0")!=std::wstring::npos&&asked.find(L'\u202E')==std::wstring::npos&&
        asked.find(L'\u200B')==std::wstring::npos);
    discardPluginPackage(*package);
}

std::wstring refusedPackage(const fs::path& root,const fs::path& folder) {
    fs::create_directories(root);
    const auto archive=root/L"made.luardex-plugin";
    std::wstring error;
    CHECK(update::writePackage(archive,{{L"plugin.json",folder/L"plugin.json"},{L"plugin.exe",folder/L"plugin.exe"}},error));
    const auto opened=openPluginPackage(archive,{},root/L"staging",error,luardexPluginHost());
    if(opened){
        discardPluginPackage(*opened);
        return {};
    }
    return error;
}
// Each text by itself keeps a plugin from being packed or added.
void checkEachField(const fs::path& root) {
    const std::pair<std::wstring Words::*,const wchar_t*> fields[]{{&Words::name,L"name"},{&Words::widget,L"widgets.name"},
        {&Words::label,L"quickActions.label"},{&Words::description,L"quickActions.description"},
        {&Words::field,L"settings.fields.label"},{&Words::other,L"settings.fields.choices"},
        {&Words::widgetField,L"settings.fields.label"}};
    int number=0;
    for(const auto& [member,named]:fields){
        const auto at=root/std::to_wstring(number++);
        Words words;
        words.*member=L"a\u202Eb";
        const auto folder=folderWith(at/L"plugin",words);
        CHECK(loaded(folder).textProblem.find(named)!=std::wstring::npos);
        std::wstring error;
        CHECK(!packPlugin(folder,at/L"packed.luardex-plugin",error)&&error.find(L"U+202E")!=std::wstring::npos);
        CHECK(!fs::exists(at/L"packed.luardex-plugin"));
        CHECK(refusedPackage(at,folder).find(L"U+202E")!=std::wstring::npos);
    }
    Words words;
    words.name=L"\u3000 ";
    const auto folder=folderWith(root/L"blank"/L"plugin",words);
    CHECK(loaded(folder).name==L"test.text.sample");
    CHECK(refusedPackage(root/L"blank",folder).find(L"見える文字がありません")!=std::wstring::npos);
}

Words joined() {
    Words words;
    words.name=L"\U0001F468\u200D\U0001F469\u200D\U0001F467 時計";
    words.widget=L"\U0001F3F3\uFE0F\u200D\U0001F308";
    words.label=L"\u0645\u06CC\u200C\u062E\u0648\u0627\u0647\u0645"; // Persian, with a non-joiner.
    words.description=L"\U0001F3F4\U000E0067\U000E0062\U000E0073\U000E0063\U000E0074\U000E007F \u0915\u094D\u200D\u0937";
    words.choice=L"1\uFE0F\u20E3";
    words.other=L"\U0001F468\U0001F3FD\u200D\U0001F4BB";
    return words;
}
// Joined emoji and the joiners of other scripts are part of a name like any letter.
void checkJoined(const fs::path& root) {
    const auto words=joined();
    const auto folder=folderWith(root/L"plugin",words);
    const auto manifest=loaded(folder);
    CHECK(manifest.textProblem.empty()&&manifest.name==words.name&&manifest.widgets[0].name==words.widget);
    CHECK(manifest.quickActions[0].label==words.label&&manifest.quickActions[0].written.empty()&&
        manifest.quickActions[0].description==words.description);
    CHECK(manifest.settings->fields[0].shownChoices==manifest.settings->fields[0].choices);
    std::wstring error;
    CHECK(packPlugin(folder,root/L"packed.luardex-plugin",error));
    CHECK(refusedPackage(root,folder).empty());
}

DWORD runTool(const fs::path& tool,const std::wstring& arguments,std::string& output) {
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
    HANDLE read{},write{};
    CHECK(CreatePipe(&read,&write,&inherited,0)&&SetHandleInformation(read,HANDLE_FLAG_INHERIT,0));
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags=STARTF_USESTDHANDLES;
    startup.hStdOutput=startup.hStdError=write;
    std::wstring command=L"\""+tool.wstring()+L"\" "+arguments;
    PROCESS_INFORMATION process{};
    CHECK(CreateProcessW(tool.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process));
    CloseHandle(write);
    char chunk[4096];
    DWORD count=0;
    output.clear();
    while(ReadFile(read,chunk,sizeof(chunk),&count,nullptr)&&count)output.append(chunk,count);
    CloseHandle(read);
    CHECK(WaitForSingleObject(process.hProcess,30000)==WAIT_OBJECT_0);
    DWORD code=1;
    GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    return code;
}
std::wstring argument(const fs::path& path) { return L"\""+path.wstring()+L"\""; }
// The tool refuses what the application refuses, and takes what it takes.
void checkTool(const fs::path& root,const fs::path& tool,const fs::path& repository) {
    Words words;
    words.name=L"a\u202Eb";
    const auto bad=folderWith(root/L"bad",words),good=folderWith(root/L"good",joined());
    const auto archive=root/L"bad.luardex-plugin";
    std::wstring error;
    CHECK(update::writePackage(archive,{{L"plugin.json",bad/L"plugin.json"},{L"plugin.exe",bad/L"plugin.exe"}},error));
    std::string output;
    for(const auto& arguments:{L"validate --plugin-dir "+argument(bad),L"smoke --plugin-dir "+argument(bad),
            L"pack --plugin-dir "+argument(bad)+L" --out "+argument(root/L"refused.luardex-plugin"),
            L"test --plugin-dir "+argument(bad)+L" --script "+argument(root/L"none.json"),
            L"inspect --package "+argument(archive)}){
        CHECK(runTool(tool,arguments+L" --json",output)==3);
        CHECK(output.find("U+202E")!=std::string::npos);
    }
    CHECK(!fs::exists(root/L"refused.luardex-plugin"));
    CHECK(runTool(tool,L"validate --plugin-dir "+argument(good),output)==0);
    CHECK(runTool(tool,L"pack --plugin-dir "+argument(good)+L" --out "+argument(root/L"good.luardex-plugin"),output)==0);
    CHECK(runTool(tool,L"inspect --package "+argument(root/L"good.luardex-plugin"),output)==0);

    const auto make=L"new --sdk "+argument(repository/L"sdk")+L" --template cpp-topbar --id test.text.made --name ";
    CHECK(runTool(tool,make+L"\"a\u202Eb\" --out "+argument(root/L"refused"),output)==3);
    CHECK(!fs::exists(root/L"refused"));
    // A control character is one of these symbols, not a name that is too long or too short.
    CHECK(runTool(tool,make+L"\"a\tb\" --out "+argument(root/L"refused"),output)==3);
    CHECK(output.find("must not have symbols")!=std::string::npos);
    CHECK(!fs::exists(root/L"refused"));
    CHECK(runTool(tool,make+L"\""+joined().name+L"\" --out "+argument(root/L"made"),output)==0);
    const auto made=JsonObject::Parse(winrt::to_hstring(get(root/L"made"/L"plugin.json")));
    CHECK(std::wstring(made.GetNamedString(L"name"))==joined().name);
}

// Every plugin.json of the official samples and the templates passes.
void checkPublished(const fs::path& root,const fs::path& repository) {
    int count=0;
    for(const auto* place:{L"samples/plugins",L"sdk/templates"})
        for(const auto& entry:fs::directory_iterator(repository/place)){
            const auto source=entry.path()/L"plugin.json";
            if(!entry.is_directory()||!fs::exists(source))continue;
            const auto bytes=get(source);
            const auto folder=root/std::to_wstring(count++);
            put(folder/L"plugin.json",bytes);
            put(folder/std::wstring(JsonObject::Parse(winrt::to_hstring(bytes)).GetNamedString(L"entry")),"MZ");
            const auto manifest=loaded(folder);
            if(!manifest.textProblem.empty())std::fprintf(stderr,"%s\n",entry.path().filename().string().c_str());
            CHECK(manifest.textProblem.empty());
        }
    CHECK(count>=15);
}
}

int wmain(int argc,wchar_t** argv) {
    winrt::init_apartment();
    CHECK(argc==4);
    const fs::path work=argv[1],tool=argv[2],repository=argv[3];
    fs::remove_all(work);
    fs::create_directories(work);
    checkCases(repository);
    checkShown(work/L"shown");
    checkNumbers();
    checkInstalled(work/L"installed");
    checkEachField(work/L"fields");
    checkJoined(work/L"joined");
    checkTool(work/L"tool",tool,repository);
    checkPublished(work/L"published",repository);
    std::puts("passed");
    return 0;
}
