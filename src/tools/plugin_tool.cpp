#include "plugins/plugin_host.h"
#include "plugins/plugin_package.h"
#include "plugins/plugin_text.h"
#include "tools/plugin_run.h"
#include "tools/plugin_scaffold.h"

#include <objbase.h>

#include <fstream>
#include <iostream>
#include <optional>

namespace {
using namespace dx;
using tools::Report;

struct Options {
    std::wstring mode;
    fs::path folder,out,package,script,sdk,data;
    std::wstring action,query,quickAction,kind,id,name;
    bool json{},expectChange{},show{};
};
struct Argument {
    std::wstring_view name,modes; // The modes that take it, each followed by a space.
    fs::path Options::* path{};
    std::wstring Options::* text{};
    bool Options::* flag{};
};
constexpr std::wstring_view modes=L"validate smoke test new pack inspect ";
constexpr Argument arguments[]{
    {L"--plugin-dir",L"validate smoke test pack ",&Options::folder},
    {L"--out",L"new pack ",&Options::out},
    {L"--package",L"inspect ",&Options::package},
    {L"--script",L"test ",&Options::script},
    {L"--sdk",L"new ",&Options::sdk},
    {L"--data-dir",L"smoke test ",&Options::data},
    {L"--action",L"smoke ",nullptr,&Options::action},
    {L"--quick-action",L"smoke ",nullptr,&Options::quickAction},
    {L"--search",L"smoke ",nullptr,&Options::query},
    {L"--template",L"new ",nullptr,&Options::kind},
    {L"--id",L"new ",nullptr,&Options::id},
    {L"--name",L"new ",nullptr,&Options::name},
    {L"--expect-change",L"smoke ",nullptr,nullptr,&Options::expectChange},
    {L"--show",L"smoke test ",nullptr,nullptr,&Options::show},
    {L"--json",modes,nullptr,nullptr,&Options::json},
};
constexpr const wchar_t* usage=
    L"LuardexPluginTool\n"
    L"  new --template NAME --id ID --out FOLDER [--name NAME] [--sdk FOLDER]\n"
    L"  validate --plugin-dir FOLDER\n"
    L"  smoke --plugin-dir FOLDER [--show] [--action ID [--expect-change]] [--quick-action ID] [--search TEXT]\n"
    L"        [--data-dir FOLDER]\n"
    L"  test --plugin-dir FOLDER --script FILE [--show] [--data-dir FOLDER]\n"
    L"smoke and test give the plugin a data folder of their own, removed afterwards, unless --data-dir names one.\n"
    L"  pack --plugin-dir FOLDER --out FILE\n"
    L"  inspect --package FILE\n"
    L"Each takes --json.";
bool takes(std::wstring_view list,std::wstring_view mode) {
    const auto word=std::wstring(mode)+L" ";
    return !mode.empty()&&mode.find(L' ')==std::wstring_view::npos&&(list.starts_with(word)||list.find(L" "+word)!=std::wstring_view::npos);
}
// Nothing where the arguments are not understood; `error` then says which.
std::optional<Options> parse(int argc,wchar_t** argv,std::wstring& error) {
    const auto refuse=[&](std::wstring why){error=std::move(why);return std::nullopt;};
    Options options;
    if(argc<2)return refuse(L"Nothing was asked for.");
    options.mode=argv[1];
    if(!takes(modes,options.mode))return refuse(L"Not known: "+std::wstring(argv[1]));
    for(int index=2;index<argc;++index){
        const std::wstring_view given=argv[index];
        const auto argument=std::find_if(std::begin(arguments),std::end(arguments),[&](const Argument& each){return each.name==given;});
        if(argument==std::end(arguments)||!takes(argument->modes,options.mode))return refuse(L"Not an argument of "+options.mode+L": "+std::wstring(given));
        const auto repeated=[&]{return refuse(L"Given twice: "+std::wstring(given));};
        if(argument->flag){
            if(std::exchange(options.*argument->flag,true))return repeated();
            continue;
        }
        if(index+1>=argc||!*argv[index+1])return refuse(L"Without its value: "+std::wstring(given));
        const std::wstring value=argv[++index];
        if(argument->path){
            if(!(options.*argument->path).empty())return repeated();
            options.*argument->path=value;
        }else{
            if(!(options.*argument->text).empty())return repeated();
            options.*argument->text=value;
        }
    }
    const auto needs=[&](const auto& value,const wchar_t* name){
        if(value.empty()&&error.empty())error=options.mode+L" needs "+name;
    };
    if(takes(L"validate smoke test pack ",options.mode))needs(options.folder,L"--plugin-dir");
    if(options.mode==L"pack"||options.mode==L"new")needs(options.out,L"--out");
    if(options.mode==L"new"){needs(options.kind,L"--template");needs(options.id,L"--id");}
    if(options.mode==L"inspect")needs(options.package,L"--package");
    if(options.mode==L"test")needs(options.script,L"--script");
    if(options.expectChange)needs(options.action,L"--action for --expect-change");
    for(const auto* id:{&options.action,&options.quickAction})
        if(!id->empty()&&!luardex::wire::buttonId(*id)&&error.empty())error=L"Not an id: "+*id;
    if(options.query.size()>luardex::wire::searchQueryUnits&&error.empty())error=L"The text to search for is too long.";
    if(!error.empty())return std::nullopt;
    return options;
}

// The program that "entry not found" looked for, read again from plugin.json: the application shows the reader's reason
// in its dialogs, so it does not repeat what a plugin wrote. Empty where the name would not be read as it is written.
std::wstring soughtProgram(const fs::path& folder) {
    std::ifstream file(folder/L"plugin.json",std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
    if(bytes.starts_with("\xEF\xBB\xBF"))bytes.erase(0,3);
    const auto wide=pluginWide(bytes);
    winrt::Windows::Data::Json::JsonObject object{nullptr};
    if(!wide||!winrt::Windows::Data::Json::JsonObject::TryParse(*wide,object))return {};
    const std::wstring entry{object.GetNamedString(L"entry",L"")};
    return pluginShownText(entry).plain()?entry:std::wstring{};
}
// What the reader's words leave out for the author. The application puts its own words for some of these, so the reader
// keeps them as they are. folder is as --plugin-dir names it, or empty where there is none to name.
std::wstring explained(std::wstring reason,const fs::path& folder={}) {
    if(reason==L"plugin.json not found"&&!folder.empty())reason+=L": looked for "+(folder/L"plugin.json").wstring();
    else if(reason==L"unsupported manifestVersion")reason+=L": this version reads manifestVersion 1, written as a number";
    else if(reason==L"unsupported apiVersion")
        reason+=L": this version reads apiVersion "+std::to_wstring(pluginApiVersion)+L", written as a number";
    else if(reason==L"entry not found"&&!folder.empty()){
        const auto program=soughtProgram(folder);
        reason+=L": the plugin folder has no "+(program.empty()?std::wstring(L"such file"):L"file \""+program+L"\"");
    }
    return reason;
}
int pack(const Options& options,Report& report) {
    std::wstring error;
    if(!packPlugin(options.folder,options.out,error)){
        report.step(L"pack",L"package",explained(error,options.folder));
        return 3;
    }
    report.step(L"pack",L"ok",options.out.filename().wstring());
    return 0;
}
// A new folder's path under the temporary folder, with a name that nobody can guess, or nothing. GetTempPath2W: a
// process of the system gets a place that other users cannot write to.
fs::path newTemporaryFolder(const wchar_t* prefix) {
    wchar_t base[MAX_PATH+2]{},id[39]{};
    GUID guid{};
    const DWORD length=GetTempPath2W(static_cast<DWORD>(std::size(base)),base);
    if(!length||length>=std::size(base)||FAILED(CoCreateGuid(&guid))||!StringFromGUID2(guid,id,static_cast<int>(std::size(id))))
        return {};
    return fs::path(base)/(std::wstring(prefix)+id);
}
// Unpacks into a temporary folder, reports what is inside and removes it. Nothing is run or installed.
int inspect(const Options& options,Report& report) {
    std::error_code status;
    const auto staging=newTemporaryFolder(L"LuardexPluginTool-");
    const bool made=!staging.empty()&&fs::create_directory(staging,status); // Never one that was there.
    std::wstring error=L"No temporary folder is available.";
    const auto package=made?openPluginPackage(options.package,{},staging,error):std::nullopt;
    if(!package){
        if(made)fs::remove(staging,status);
        report.step(L"inspect",L"package",explained(error));
        return 3;
    }
    const auto& manifest=package->manifest;
    report.step(L"inspect",L"ok",manifest.id+L" "+manifest.version+L" ("+manifest.name+L")");
    report.step(L"sha256",L"ok",package->sha256);
    report.step(L"declaration",L"ok",describePluginDeclaration(manifest));
    discardPluginPackage(*package);
    fs::remove(staging,status);
    return 0;
}
// The templates of --sdk, or of the SDK that this program was unpacked with (bin\ beside sdk\).
fs::path sdkFolder(const Options& options) {
    if(!options.sdk.empty())return options.sdk;
    wchar_t own[32768]{};
    const auto length=GetModuleFileNameW(nullptr,own,static_cast<DWORD>(std::size(own)));
    return length&&length<std::size(own)?fs::path(own).parent_path().parent_path()/L"sdk":fs::path{};
}
int create(const Options& options,Report& report) {
    const auto sdk=sdkFolder(options);
    std::wstring error;
    const auto made=tools::createPlugin({sdk/L"templates",options.kind,options.out,options.id,options.name},error);
    if(!made){
        report.step(L"new",L"template",error);
        return 3;
    }
    std::error_code status;
    const auto folder=fs::weakly_canonical(options.out,status).wstring(),home=fs::weakly_canonical(sdk,status).wstring();
    report.step(L"new",L"ok",made->name+L" ("+options.id+L"): "+std::to_wstring(made->files)+L" files. To build it:\n"
        L"cd \""+folder+L"\"\n"
        L"cmake -S . -B build -G \"Visual Studio 17 2022\" -A x64 \"-DLUARDEX_SDK="+home+L"\"\n"
        L"cmake --build build --config Release\n"
        L"ctest --test-dir build -C Release --output-on-failure\n"
        L"cmake --install build --config Release --prefix dist\n");
    return 0;
}
// Where a plugin that is tried out keeps its files: never in a profile of the application. The folder named, or one of
// this run, removed with it. It is there before the plugin starts, so that a sample does not copy into it what it kept
// beside its program.
class DataFolder {
public:
    explicit DataFolder(const fs::path& named) {
        std::error_code status;
        if(!named.empty()){
            path_=fs::absolute(named,status);
            if(!status)fs::create_directories(path_,status);
        }else{
            path_=newTemporaryFolder(L"LuardexPluginTool-data-");
            temporary_=!path_.empty()&&fs::create_directory(path_,status); // Never one that was there.
        }
        if(status||(named.empty()&&!temporary_))path_.clear();
    }
    ~DataFolder() {
        std::error_code ignored;
        if(temporary_)fs::remove_all(path_,ignored); // A junction or a link in it goes; what it points to stays.
    }
    DataFolder(const DataFolder&)=delete;
    DataFolder& operator=(const DataFolder&)=delete;
    const fs::path& path() const { return path_; } // Empty when there is none.
private:
    fs::path path_;
    bool temporary_{};
};
int run(const Options& options,Report& report) {
    if(options.mode==L"new")return create(options,report);
    if(options.mode==L"pack")return pack(options,report);
    if(options.mode==L"inspect")return inspect(options,report);
    const auto loaded=loadPluginManifest(options.folder);
    if(!loaded.manifest){
        report.step(L"validate",L"manifest",explained(loaded.error,options.folder));
        return 3;
    }
    if(!loaded.manifest->textProblem.empty()){
        report.step(L"validate",L"manifest",loaded.manifest->textProblem);
        return 3;
    }
    const auto host=luardexPluginHost();
    if(const auto unmet=pluginUnmetRequirement(*loaded.manifest,host);!unmet.empty()){
        report.step(L"validate",L"unsupported",unmet);
        return 3;
    }
    if(!pluginRunnable(*loaded.manifest,host)){
        report.step(L"validate",L"unsupported",L"The application has no use for this plugin: a topbar contribution, widgets, search or quick actions are needed.");
        return 3;
    }
    // The application leaves a wrong preview out without a word, so this is where its author hears of it.
    if(std::wstring error;!loaded.manifest->preview.empty()&&!parsePluginPreview(loaded.manifest->preview,error)){
        report.step(L"validate",L"preview",error);
        return 3;
    }
    report.step(L"validate",L"ok",L"Manifest, entry path, API and contribution checked.");
    if(options.mode==L"validate")return 0;
    const DataFolder data(options.data);
    if(data.path().empty()){
        report.step(L"data",L"data",L"The data folder could not be made.");
        return 3;
    }
    if(options.mode==L"smoke")
        return tools::smokePlugin(*loaded.manifest,
            {options.action,options.query,options.quickAction,options.expectChange,options.show,data.path()},report);
    std::ifstream input(options.script,std::ios::binary);
    std::string bytes(tools::scriptBytes+1,'\0');
    if(!input){
        report.step(L"script",L"script",L"The script could not be opened.");
        return 3;
    }
    input.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    bytes.resize(static_cast<size_t>(input.gcount()));
    std::wstring error;
    const auto steps=tools::parsePluginScript(bytes,*loaded.manifest,error);
    if(!steps){
        report.step(L"script",L"script",error);
        return 3;
    }
    report.step(L"script",L"ok",std::to_wstring(steps->size())+L" steps");
    return tools::runPluginScript(*loaded.manifest,*steps,options.show,report,data.path());
}
int print(const Report& report,int exitCode,bool json) {
    std::cout<<winrt::to_string(json?std::wstring(report.result(exitCode).Stringify())+L"\n":report.text());
    return exitCode;
}
}

int wmain(int argc,wchar_t** argv) {
    winrt::init_apartment();
    Report report;
    std::wstring error;
    const auto options=parse(argc,argv,error);
    if(!options){
        const bool json=std::any_of(argv+1,argv+argc,[](const wchar_t* arg){return std::wstring_view(arg)==L"--json";});
        report.step(L"arguments",L"usage",error+L"\n"+usage);
        return print(report,2,json);
    }
    const auto result=run(*options,report);
    return print(report,result,options->json);
}
