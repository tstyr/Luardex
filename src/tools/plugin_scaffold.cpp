#include "tools/plugin_scaffold.h"
#include "plugins/plugin_manifest.h"
#include <fstream>

namespace dx::tools {
using namespace winrt::Windows::Data::Json;
namespace {
std::optional<std::string> readFile(const fs::path& file) {
    std::ifstream input(file,std::ios::binary);
    if(!input)return std::nullopt;
    std::string bytes((std::istreambuf_iterator<char>(input)),{});
    return input.bad()?std::nullopt:std::optional{std::move(bytes)};
}
void replaceAll(std::string& text,std::string_view from,std::string_view to) {
    if(from.empty())return;
    for(size_t at=0;(at=text.find(from,at))!=std::string::npos;at+=to.size())text.replace(at,from.size(),to);
}
std::string asJson(std::wstring_view text) { return winrt::to_string(JsonValue::CreateStringValue(winrt::hstring(text)).Stringify()); }
}

std::vector<std::wstring> pluginTemplates(const fs::path& templates) {
    std::vector<std::wstring> names;
    std::error_code error;
    for(fs::directory_iterator at(templates,error),end;!error&&at!=end;at.increment(error))
        if(std::error_code status;fs::is_regular_file(at->path()/L"plugin.json",status))names.push_back(at->path().filename().wstring());
    std::sort(names.begin(),names.end());
    return names;
}

std::wstring programName(std::wstring_view id) {
    std::wstring name;
    bool upper=true;
    for(const wchar_t c:id.substr(id.rfind(L'.')+1)){
        if(c==L'-'){upper=true;continue;}
        name+=upper&&c>=L'a'&&c<=L'z'?static_cast<wchar_t>(c-L'a'+L'A'):c;
        upper=false;
    }
    // A CMake target and a C++ project may not begin with a digit everywhere.
    return name.empty()||(name.front()>=L'0'&&name.front()<=L'9')?L"Plugin"+name:name;
}

std::optional<Scaffold> createPlugin(const ScaffoldRequest& request,std::wstring& error) {
    const auto fail=[&](std::wstring why){error=std::move(why);return std::nullopt;};
    if(!validPluginId(request.id))
        return fail(L"The id has to be two or more parts of a-z, 0-9 and inner hyphens with dots between them, such as io.github.someone.my-plugin.");
    Scaffold made{programName(request.id),request.name};
    if(made.name.empty())made.name=request.id.substr(request.id.rfind(L'.')+1);
    if(made.name.size()>64||std::any_of(made.name.begin(),made.name.end(),[](wchar_t c){return c<32;}))
        return fail(L"The name has to have 1 to 64 characters.");
    const auto known=pluginTemplates(request.templates);
    if(std::find(known.begin(),known.end(),request.kind)==known.end()){
        std::wstring names;
        for(const auto& each:known)names+=(names.empty()?L"":L", ")+each;
        return fail(known.empty()?L"There are no templates here. --sdk names the sdk folder of the SDK.":
            L"There is no template \""+request.kind+L"\". Templates: "+names);
    }
    std::error_code status;
    if(fs::exists(request.out,status)&&(!fs::is_directory(request.out,status)||!fs::is_empty(request.out,status)||status))
        return fail(L"The folder to create is already there and not empty.");

    const auto source=request.templates/request.kind;
    const auto manifestBytes=readFile(source/L"plugin.json");
    JsonObject manifest{nullptr};
    if(!manifestBytes||!JsonObject::TryParse(winrt::to_hstring(*manifestBytes),manifest))return fail(L"The plugin.json of the template could not be read.");
    const std::wstring oldId{manifest.GetNamedString(L"id",L"")},oldName{manifest.GetNamedString(L"name",L"")};
    const std::wstring oldProgram=fs::path(std::wstring(manifest.GetNamedString(L"entry",L""))).stem().wstring();
    if(oldId.empty()||oldName.empty()||oldProgram.empty())return fail(L"The plugin.json of the template has no id, name or entry.");

    // Everything is read and changed before anything is written.
    std::vector<std::pair<fs::path,std::string>> files;
    for(fs::recursive_directory_iterator at(source,status),end;!status&&at!=end;at.increment(status)){
        if(!at->is_regular_file())continue;
        auto bytes=readFile(at->path());
        if(!bytes)return fail(L"A file of the template could not be read: "+at->path().filename().wstring());
        if(at->path().filename()==L"plugin.json"){
            // As JSON texts, so that a name with a quotation mark stays one.
            replaceAll(*bytes,asJson(oldId),asJson(request.id));
            replaceAll(*bytes,asJson(oldName),asJson(made.name));
        }else{
            replaceAll(*bytes,winrt::to_string(oldId),winrt::to_string(request.id));
            if(at->path().extension()==L".md")replaceAll(*bytes,winrt::to_string(oldName),winrt::to_string(made.name));
        }
        replaceAll(*bytes,winrt::to_string(oldProgram),winrt::to_string(made.program));
        files.emplace_back(at->path().lexically_relative(source),std::move(*bytes));
    }
    if(status)return fail(L"The template could not be read.");

    // Written beside the wanted place and moved there as a whole.
    auto target=fs::absolute(request.out,status);
    if(status)return fail(L"The folder to create has no valid path.");
    if(!target.has_filename())target=target.parent_path(); // "folder\"
    const auto staging=target.parent_path()/(target.filename().wstring()+L".new-"+std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(target.parent_path(),status);
    if(status||!fs::create_directory(staging,status))return fail(L"The folder could not be created.");
    const auto undo=[&](std::wstring why){std::error_code ignored;fs::remove_all(staging,ignored);return fail(std::move(why));};
    for(const auto& [name,bytes]:files){
        fs::create_directories((staging/name).parent_path(),status);
        std::ofstream output(staging/name,std::ios::binary);
        output.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        output.close();
        if(!output)return undo(L"A file could not be written: "+name.wstring());
    }
    fs::remove(target,status); // Only ever an empty folder.
    fs::rename(staging,target,status);
    if(status)return undo(L"The folder could not be moved to its place.");
    made.files=files.size();
    return made;
}
}
