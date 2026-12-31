#include "tools/plugin_scaffold.h"
#include "plugins/plugin_manifest.h"
#include "plugins/plugin_text.h"
#include "update/package_path.h"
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
    // A CMake target and a C++ project may not begin with a digit everywhere, and no package carries a file named
    // as a device, such as Con.exe.
    const auto fits=[](const std::wstring& program){return update::safePackagePath(program+L".exe");};
    const auto longer=L"Plugin"+name;
    return name.empty()||(name.front()>=L'0'&&name.front()<=L'9')||(!fits(name)&&fits(longer))?longer:name;
}

std::optional<Scaffold> createPlugin(const ScaffoldRequest& request,std::wstring& error) {
    const auto fail=[&](std::wstring why){error=std::move(why);return std::nullopt;};
    if(!validPluginId(request.id))
        return fail(L"The id has to be two or more parts of a-z, 0-9 and inner hyphens with dots between them, such as io.github.someone.my-plugin.");
    if(!update::safePackagePath(request.id))
        return fail(L"The id must not begin with a name that Windows keeps for a device, such as con or nul: no package can have it.");
    Scaffold made{programName(request.id),request.name};
    if(!update::safePackagePath(made.program+L".exe"))
        return fail(L"The last part of the id is too long to name a program that a package can carry.");
    if(made.name.empty())made.name=request.id.substr(request.id.rfind(L'.')+1);
    if(made.name.size()>64)
        return fail(L"The name has to have 1 to 64 characters.");
    if(!pluginShownText(made.name).plain())
        return fail(L"The name must not have symbols that cannot be seen or that change the order of text, and needs one that can be seen.");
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

    // Written to a folder of its own first, so that nothing half made stays. An empty folder that is already
    // there is kept and filled: as "." it is in use and could not be replaced.
    auto target=fs::absolute(request.out,status).lexically_normal();
    if(status)return fail(L"The folder to create has no valid path.");
    if(!target.has_filename())target=target.parent_path(); // "folder\"
    const bool there=fs::exists(target,status);
    const auto mark=L".new-"+std::to_wstring(GetCurrentProcessId());
    const auto staging=there?target/mark:target.parent_path()/(target.filename().wstring()+mark);
    std::vector<fs::path> parents; // That are created with it, the innermost first.
    for(auto at=target.parent_path();!there&&!fs::exists(at,status)&&at.has_relative_path();at=at.parent_path())parents.push_back(at);
    std::vector<fs::path> moved;
    bool staged=false; // A folder of that name that was there before is not touched.
    const auto undo=[&](std::wstring why){
        std::error_code ignored;
        for(const auto& each:moved)fs::remove_all(each,ignored);
        if(staged)fs::remove_all(staging,ignored);
        for(const auto& each:parents)fs::remove(each,ignored); // Only where it is empty.
        return fail(std::move(why));
    };
    fs::create_directories(target.parent_path(),status);
    if(!status)staged=fs::create_directory(staging,status);
    if(!staged)return undo(L"The folder could not be created.");
    for(const auto& [name,bytes]:files){
        fs::create_directories((staging/name).parent_path(),status);
        std::ofstream output(staging/name,std::ios::binary);
        output.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        output.close();
        if(!output)return undo(L"A file could not be written: "+name.wstring());
    }
    if(there){
        std::vector<fs::path> entries;
        for(fs::directory_iterator at(staging,status),end;!status&&at!=end;at.increment(status))entries.push_back(at->path().filename());
        for(const auto& name:entries){
            if(status)break;
            fs::rename(staging/name,target/name,status);
            if(!status)moved.push_back(target/name);
        }
        if(!status)fs::remove(staging,status);
    }else fs::rename(staging,target,status);
    if(status)return undo(L"The files could not be moved to their place. Another program may have one of them open.");
    made.files=files.size();
    return made;
}
}
