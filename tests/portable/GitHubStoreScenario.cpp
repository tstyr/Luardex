// What the store takes from GitHub, without a request: the names that are typed, the answer of the Releases API, the
// .sha256 file, the list of this repository and the hosts. The part that asks and opens packages is checked on
// Windows (tests/PluginGalleryScenario.cpp).
#include "plugins/github_store_rules.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>

using namespace dx;
namespace fs=std::filesystem;

namespace {
int failures=0,checks=0;
void check(bool ok,const std::string& what) {
    ++checks;
    if(ok)return;
    ++failures;
    std::cerr<<"FAILED: "<<what<<'\n';
}
std::string slurp(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    if(!in){check(false,"cannot read "+path.filename().string());return {};}
    return {std::istreambuf_iterator<char>(in),{}};
}
std::wstring wide(std::string_view ascii) { return {ascii.begin(),ascii.end()}; }
std::string narrow(std::wstring_view text) {
    std::string result;
    for(const wchar_t c:text)result+=c<0x80?static_cast<char>(c):'?';
    return result;
}
std::string replaced(std::string text,std::string_view from,std::string_view to) {
    const auto at=text.find(from);
    check(at!=std::string::npos,"the fixture has \""+std::string(from)+"\"");
    return at==std::string::npos?text:text.replace(at,from.size(),to);
}
const std::string digest(64,'a');

void checkTargets() {
    const auto is=[](const wchar_t* text,const wchar_t* name,const wchar_t* tag){
        const auto target=parseGitHubTarget(text);
        return target&&target->name()==name&&target->tag==tag;
    };
    check(is(L"tstyr/Luardex",L"tstyr/Luardex",L""),"owner/repo");
    check(is(L"  tstyr/Luardex\r\n",L"tstyr/Luardex",L""),"spaces around the name");
    check(is(L"\x3000tstyr/Luardex\x3000",L"tstyr/Luardex",L""),"full-width spaces around the name");
    check(is(L"https://github.com/tstyr/Luardex",L"tstyr/Luardex",L""),"the address of a repository");
    check(is(L"https://github.com/tstyr/Luardex/",L"tstyr/Luardex",L""),"the address with a slash at the end");
    check(is(L"https://github.com/tstyr/Luardex.git",L"tstyr/Luardex",L""),"the address for a clone");
    check(is(L"https://github.com/a-b/c.d_e/releases/tag/v1.0.0-beta+2",L"a-b/c.d_e",L"v1.0.0-beta+2"),
        "the address of a release");
    for(const auto* text:{L"",L" ",L"/",L"owner",L"owner/",L"/repo",L"owner/repo/more",L"owner//repo",
        L"HTTPS://github.com/owner/repo",L"https://GitHub.com/owner/repo",
        L"https://gitlab.com/owner/repo",L"https://github.com.example.com/owner/repo",
        L"https://github.com@example.com/owner/repo",L"https://user@github.com/owner/repo",
        L"https://github.com:443/owner/repo",L"https://www.github.com/owner/repo",L"github.com/owner/repo",
        L"git@github.com:owner/repo",L"file:///owner/repo",L"javascript:alert(1)",
        L"https://github.com/owner/repo?tab=readme",L"https://github.com/owner/repo#readme",
        L"https://github.com/owner/repo/releases",L"https://github.com/owner/repo/releases/latest",
        L"https://github.com/owner/repo/releases/tag/",L"https://github.com/owner/repo/releases/tag/v1/x",
        L"https://github.com/owner/repo/releases/tag/..",L"https://github.com/owner/repo/releases/tag/a%2fb",
        L"https://github.com/owner/repo/tree/main",L"owner/repo/releases/tag/v1",
        L"../repo",L"owner/..",L"owner/.",L"owner/a..b",L"..\\..\\x",L"owner\\repo",L"-owner/repo",L"owner-/repo",
        L"own_er/repo",L"owner/re po",L"owner/repo\nx",L"owner/r\x00e9po",L"owner/\x202erepo",L"owner/repo%20",
        L"owner/repo;calc",L"owner/repo&x",L"https://github.com/"})
        check(!parseGitHubTarget(text),"refused as a repository: "+narrow(text));
    const auto withScheme=[](std::wstring_view scheme,std::wstring_view rest){
        return std::wstring(scheme)+L"://"+std::wstring(rest);
    };
    for(const auto& text:{withScheme(L"http",L"github.com/owner/repo"),withScheme(L"ftp",L"github.com/owner/repo")})
        check(!parseGitHubTarget(text),"refused as a repository: "+narrow(text));
    check(parseGitHubTarget(std::wstring(39,L'a')+L"/r").has_value(),"the longest owner");
    check(!parseGitHubTarget(std::wstring(40,L'a')+L"/r"),"an owner that is too long");
    check(!parseGitHubTarget(L"o/"+std::wstring(101,L'a')),"a repository that is too long");
    check(!parseGitHubTarget(std::wstring(100000,L'a')),"a very long text");

    check(githubReleaseApiUrl({L"o",L"r",L""})==L"https://api.github.com/repos/o/r/releases/latest","the latest release");
    check(githubReleaseApiUrl({L"o",L"r",L"v1"})==L"https://api.github.com/repos/o/r/releases/tags/v1","a named release");
    check(storeUrlAllowed(githubReleaseApiUrl({L"o",L"r",L"v1"}),storeApiHosts)&&
        storeUrlAllowed(githubReleaseListApiUrl({L"o",L"r",L""}),storeApiHosts),"both go to the host of the API");
}

void checkHosts(const fs::path& source) {
    check(storeUrlAllowed(storeCatalogUrl,storeCatalogHosts),"the address of the list is allowed");
    check(storeUrlAllowed(L"https://tstyr.github.io/Luardex/catalog.json",storeCatalogHosts),"the page of the list");
    const std::set<std::wstring_view> api(storeApiHosts.begin(),storeApiHosts.end()),
        catalog(storeCatalogHosts.begin(),storeCatalogHosts.end()),
        packages(storePackageHosts.begin(),storePackageHosts.end());
    check(api==std::set<std::wstring_view>{L"api.github.com"},"the only host for releases");
    check(catalog==std::set<std::wstring_view>{L"raw.githubusercontent.com",L"tstyr.github.io"},"the hosts of the list");
    check(packages==std::set<std::wstring_view>{L"github.com",L"objects.githubusercontent.com",
        L"release-assets.githubusercontent.com"},"the hosts of packages");
    for(const auto* url:{L"https://github.com",L"https://github.com:443/a",
        L"https://github.com:8443/a",L"https://x@github.com/a",L"https://github.com@example.com/a",
        L"https://github.com.example.com/a",L"https://example.com/github.com/",L"https://GITHUB.com/a",
        L"https://github.com\\@example.com/a",L"https://github.com?/a",L"https://github.com#/a",L"//github.com/a",
        L"https://api.github.com/a",L"https://raw.githubusercontent.com/a",L"https://127.0.0.1/a",L"file:///c:/a",L""})
        check(!storeUrlAllowed(url,storePackageHosts),"not a host of packages: "+narrow(url));
    check(!storeUrlAllowed(std::wstring(L"http")+L"://github.com/a",storePackageHosts),
        "not a host of packages: insecure scheme");

    // The same examples as Build-Registry.ps1 and the signed list.
    const auto examples=[&](const char* file,auto allowed){
        std::ifstream in(source/"tests/registry"/file,std::ios::binary);
        int count=0;
        for(std::string line;std::getline(in,line);){
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            if(line.starts_with("ok ")){++count;check(allowed(wide(line.substr(3))),line);}
            else if(line.starts_with("no ")){++count;check(!allowed(wide(line.substr(3))),line);}
        }
        check(count>20,std::string("examples in ")+file);
    };
    examples("urls.txt",[](const std::wstring& url){return storePackageAddress(url).has_value();});
    examples("homepages.txt",[](const std::wstring& url){return storeHomepageUrl(url);});
}

std::string asset(const std::string& name,const std::string& size="100",const std::string& repository="owner/repo",
    const std::string& tag="v1.0.0",const std::string& state="uploaded") {
    return "{\"name\":\""+name+"\",\"size\":"+size+",\"state\":\""+state+
        "\",\"browser_download_url\":\"https://github.com/"+repository+"/releases/download/"+tag+"/"+name+"\"}";
}
std::string release(const std::string& assets,const std::string& more="") {
    return "{\"tag_name\":\"v1.0.0\",\"name\":\"First\",\"body\":\"line 1\\r\\n\\r\\nline 2\",\"draft\":false,"
        "\"prerelease\":false,\"published_at\":\"2026-12-01T00:00:00Z\","+more+"\"assets\":["+assets+"]}";
}
void checkReleases() {
    const GitHubTarget target{L"owner",L"repo",L""};
    using Problem=GitHubReleaseProblem;
    const auto problem=[&](const std::string& bytes){return parseGitHubRelease(bytes,target).problem;};

    auto read=parseGitHubRelease(release(asset("notes.txt")+","+asset("a.luardex-plugin","2048")+","+
        asset("a.luardex-plugin.sha256","80")),target);
    check(read.problem==Problem::none&&read.release&&read.release->packages.size()==1,"one package of a release");
    if(read.release&&!read.release->packages.empty()){
        const auto& found=*read.release;
        check(found.tag==L"v1.0.0"&&found.title==L"First"&&!found.prerelease&&found.notes==L"line 1\nline 2"&&
            found.publishedAt==L"2026-12-01T00:00:00Z"&&found.name()==L"owner/repo","what is told about the release");
        check(found.packages[0].size==2048&&found.packages[0].digestUrl==found.packages[0].url+L".sha256",
            "the package has its size and its .sha256 file");
    }
    read=parseGitHubRelease(release(asset("a.luardex-plugin")+","+asset("b.luardex-plugin.sha256")),target);
    check(read.release&&read.release->packages.size()==1&&read.release->packages[0].digestUrl.empty(),
        "the .sha256 file of another package is not taken");
    read=parseGitHubRelease(release(asset("a.luardex-plugin")+","+asset("b.luardex-plugin","7")+","+
        asset("b.luardex-plugin.sha256")),target);
    check(read.release&&read.release->packages.size()==2&&read.release->packages[0].digestUrl.empty()&&
        !read.release->packages[1].digestUrl.empty(),"each of several packages, in order");

    // GitHub names the file as it is and escapes the "+" of a version in the address alone.
    const auto escaped=[](const std::string& name,const std::string& code){
        return replaced(asset(name),"/"+name+"\"","/"+replaced(name,"+",code)+"\"");
    };
    for(const auto* code:{"%2B","%2b"}){
        read=parseGitHubRelease(release(escaped("a-1.0.0+2.luardex-plugin",code)+","+
            escaped("a-1.0.0+2.luardex-plugin.sha256",code)),target);
        check(read.release&&read.release->packages.size()==1&&!read.release->unusable&&read.release->packages[0].url==
            L"https://github.com/owner/repo/releases/download/v1.0.0/a-1.0.0+2.luardex-plugin"&&
            read.release->packages[0].digestUrl==read.release->packages[0].url+L".sha256","a version with a build number");
    }

    // As long as an answer may be. Undoing the escapes one by one would take minutes.
    std::string plusses;
    for(int i=0;i<300000;++i)plusses+="%2B";
    const auto began=std::chrono::steady_clock::now();
    read=parseGitHubRelease(release(replaced(asset("a.luardex-plugin"),"/a.luardex-plugin\"","/"+plusses+"\"")),target);
    check((!read.release||read.release->packages.empty())&&std::chrono::steady_clock::now()-began<std::chrono::seconds(5),
        "an address without end is refused at once");

    check(problem(release(""))==Problem::noPackage,"a release without files");
    check(problem(release(asset("a.zip")+","+asset(".luardex-plugin")+","+asset("a.luardex-plugin.zip")))==
        Problem::noPackage,"files that are not packages");
    read=parseGitHubRelease(release(asset("a.luardex-plugin"),"\"x\":{\"y\":[1,-2.5e3,true,null]},"),target);
    check(read.problem==Problem::none,"further values are passed over");
    const auto pre=replaced(release(asset("a.luardex-plugin")),"\"prerelease\":false","\"prerelease\":true");
    read=parseGitHubRelease(pre,target);
    check(read.release&&read.release->prerelease,"a pre-release is told as one");
    const auto draft=replaced(release(asset("a.luardex-plugin")),"\"draft\":false","\"draft\":true");
    check(problem(draft)==Problem::draft,"a draft");
    check(problem(release(asset("a.luardex-plugin","100","other/repo")))==Problem::moved,"a file of another repository");
    check(problem(release(asset("a.luardex-plugin","100","Owner/Repo")))==Problem::none,"GitHub's own spelling of the name");
    check(parseGitHubRelease(release(asset("a.luardex-plugin")),{L"owner",L"repo",L"v2"}).problem==Problem::malformed,
        "another tag than the one that was asked for");

    // Refused files are counted, and never lose their digest quietly.
    const auto unusable=[&](const std::string& assets,const char* what){
        const auto result=parseGitHubRelease(release(assets),target);
        check(result.problem==Problem::noPackage&&result.release&&result.release->unusable==1,what);
    };
    unusable(asset("a.luardex-plugin","0"),"an empty package");
    unusable(asset("a.luardex-plugin","67108865"),"a package over the limit");
    unusable(asset("a.luardex-plugin","1.5"),"a size that is not whole");
    unusable(asset("a.luardex-plugin","-1"),"a negative size");
    unusable(asset("a.luardex-plugin","99999999999999999999999"),"a size that does not fit");
    unusable(asset("a.luardex-plugin","\"100\""),"a size as text");
    unusable(asset("a b.luardex-plugin"),"a name that would be escaped");
    for(const auto* code:{"%2F","%2E","%252B","%2","%"})
        unusable(escaped("a+b.luardex-plugin",code),"an address with any other escape");
    unusable(asset("a.luardex-plugin","100","owner/repo","v2"),"a file of another tag");
    unusable(asset("a.luardex-plugin","100","owner/repo","v1.0.0","starter"),"a file that is still being sent");
    unusable(replaced(asset("a.luardex-plugin"),"https://github.com/","https://example.com/"),"a file on another host");
    unusable(asset("a.luardex-plugin")+","+asset("a.luardex-plugin.sha256","5000"),"a .sha256 file that is too large");
    unusable(asset("a.luardex-plugin")+","+replaced(asset("a.luardex-plugin.sha256"),"https:","http:"),
        "a .sha256 file with a refused address");
    std::string many;
    for(int at=0;at<30;++at)many+=(at?",":"")+asset("p"+std::to_string(at)+".luardex-plugin");
    read=parseGitHubRelease(release(many),target);
    check(read.release&&read.release->packages.size()==storeAssetLimit&&read.release->unusable==10,"not more than the limit");

    for(const auto* bytes:{"","null","[]","{}","{\"tag_name\":\"v1\"}","{\"tag_name\":\"../x\",\"assets\":[]}",
        "{\"tag_name\":\"v1\",\"assets\":{}}","{\"message\":\"Not Found\"}","<html></html>",
        "{\"tag_name\":\"v1\",\"assets\":[]","{\"tag_name\":\"v1\",\"assets\":[]}x",
        "{\"tag_name\":\"v1\",\"tag_name\":\"v1\",\"assets\":[]}","{\"tag_name\":\"v1\",\"assets\":[],}",
        "{\"tag_name\":\"v1\",\"assets\":[],\"x\":01}","{\"tag_name\":\"v1\",\"assets\":[],\"x\":\"\xff\"}",
        "{\"tag_name\":\"v1\",\"assets\":[],\"x\":\"\xc0\xaf\"}","{\"tag_name\":\"v1\",\"assets\":[],\"x\":\"\\u12\"}",
        "{\"tag_name\":\"v1\",\"assets\":[],\"x\":\"\\"})
        check(problem(bytes)==Problem::malformed,std::string("malformed: ")+bytes);
    check(problem("{\"tag_name\":\"v1\",\"assets\":[],\"x\":"+std::string(200000,'[')+"}")==Problem::malformed,"too deep");
    check(problem(release("")+std::string(storeApiBytes,' '))==Problem::malformed,"too large");
    for(const auto* odd:{"[1]","null","\"x\"","[[]]"})
        check(parseGitHubRelease(release(odd),target).problem!=Problem::none,"odd values among the files");

    auto list=parseGitHubReleaseList("["+draft+","+pre+","+release("")+"]",target);
    check(list.release&&list.release->prerelease&&list.problem==Problem::none,"the first published release of a list");
    check(parseGitHubReleaseList("[]",target).problem==Problem::noRelease&&
        parseGitHubReleaseList("["+draft+"]",target).problem==Problem::noRelease,"a list with nothing published");
    check(parseGitHubReleaseList("{}",target).problem==Problem::malformed&&
        parseGitHubReleaseList("[1]",target).problem==Problem::malformed,"a list that is none");

    // Text that would turn the line around, break it or fill the page.
    const auto odd=storeExcerpt(L"a\x202e" L"b\r\n \t\n<b>c</b>");
    check(odd.find(L'\x202e')==std::wstring::npos&&odd.find(L"<b>c</b>")!=std::wstring::npos,
        "notes stay text, without what turns it around");
    check(storeExcerpt(std::wstring(5000,L'x')).size()<=402&&storeExcerpt(L"1\n2\n3\n4\n5\n6\n7\n8")==L"1\n2\n3\n4\n5\n6\n…",
        "notes are cut");
}

void checkSidecars() {
    const auto name=L"a.luardex-plugin";
    const auto wanted=wide(digest);
    for(const auto& text:{digest,digest+"\n",digest+"\r\n",digest+"  a.luardex-plugin\n",digest+" *a.luardex-plugin\n"})
        check(parseSha256Sidecar(text,name)==wanted,"a .sha256 file");
    for(const auto& text:{std::string{},std::string(63,'a'),std::string(65,'a'),std::string(64,'A'),std::string(64,'g'),
        digest+"  b.luardex-plugin",digest+"  dir/a.luardex-plugin",digest+"\n"+digest,digest+"\t"+"a.luardex-plugin",
        "SHA256 (a.luardex-plugin) = "+digest,digest+" ",digest+std::string(5000,'\n'),"\xEF\xBB\xBF"+digest}){
        // A space at the end is taken off as a line end is.
        const bool good=text==digest+" ";
        check(parseSha256Sidecar(text,name).has_value()==good,"not a .sha256 file for this package");
    }
}

const std::string available=R"({"id":"example.one","name":"One","author":"A","summary":"S","description":"D",
"category":"ai","license":"MIT","repository":"owner/repo","version":"1.0.0","permissions":["events:theme"],
"contributes":["topbar"],"status":"available","publishedAt":"2026-12-01T00:00:00Z","size":100,
"packageUrl":"https://github.com/owner/repo/releases/download/v1/one.luardex-plugin","sha256":")"+digest+"\"}";
std::string catalogOf(const std::string& plugins) {
    return "{\"catalogVersion\":1,\"updatedAt\":\"2026-12-01T00:00:00Z\",\"plugins\":["+plugins+"]}";
}
void checkCatalog() {
    auto catalog=parseStoreCatalog(catalogOf(available));
    check(catalog&&catalog->plugins.size()==1&&catalog->skipped.empty()&&catalog->plugins[0].category==L"ai"&&
        catalog->plugins[0].sha256==wide(digest)&&catalog->plugins[0].size==100,"an entry with a package, under AI");
    catalog=parseStoreCatalog(catalogOf(replaced(available,",\"sha256\":\""+digest+"\"","")));
    check(catalog&&catalog->plugins.size()==1&&catalog->plugins[0].sha256.empty()&&
        !catalog->plugins[0].packageUrl.empty(),"an entry without a SHA-256 stays one without");

    const auto second=replaced(replaced(available,"example.one","example.two"),"\"One\"","\"Two\"");
    const auto left=[&](std::string_view from,std::string_view to,const std::string& what){
        const auto result=parseStoreCatalog(catalogOf(replaced(available,from,to)+","+second));
        check(result&&result->plugins.size()==1&&result->plugins[0].id==L"example.two"&&result->skipped.size()==1,
            "only the wrong entry is left out: "+what);
    };
    left("example.one","Example.One","id");
    left("\"One\"","\"\"","an empty name");
    left("\"One\"","\"O\\u202ene\"","a name that turns around");
    left("\"One\"","1","a name that is no text");
    left("\"category\":\"ai\"","\"category\":\"games\"","an unknown category");
    left("owner/repo\",\"version","https://github.com/owner/repo\",\"version","a repository that is an address");
    left("owner/repo\",\"version","other/repo\",\"version","a package of another repository");
    left("\"1.0.0\"","\"1.0\"","version");
    left("\"available\"","\"signed\"","a status that is not known");
    left("\"available\"","\"source\"","a package of one that has none");
    left("https://github.com/owner/repo/releases","https://example.com/owner/repo/releases","another host");
    left("https://github.com/owner/repo/releases",std::string("http")+"://github.com/owner/repo/releases","http");
    left("one.luardex-plugin","one.exe","another kind of file");
    left("\"size\":100","\"size\":67108865","size");
    left("\"size\":100,","","no size");
    left(digest,std::string(64,'A'),"SHA-256");
    left("2026-12-01T00:00:00Z","2026-13-01T00:00:00Z","time");
    left("[\"events:theme\"]","[\"events:theme\",\"events:theme\"]","a permission twice");
    left("[\"topbar\"]","\"topbar\"","contributes");
    left("\"license\":\"MIT\"","\"license\":\"MIT\",\"homepage\":\"http://example.com\"","homepage");
    catalog=parseStoreCatalog(catalogOf(available+","+available+","+second));
    check(catalog&&catalog->plugins.size()==1&&catalog->skipped.size()==1&&catalog->skipped[0].second==2,
        "an id that is there twice names neither");
    catalog=parseStoreCatalog(catalogOf("1,null,\"x\",[],"+second));
    check(catalog&&catalog->plugins.size()==1,"values that are no entries");

    check(!parseStoreCatalog("")&&!parseStoreCatalog("[]")&&!parseStoreCatalog("{\"plugins\":[]}"),"no list");
    check(!parseStoreCatalog(replaced(catalogOf(available),"\"catalogVersion\":1","\"catalogVersion\":2")),
        "a list of a later form");
    check(!parseStoreCatalog(replaced(catalogOf(available),"2026-12-01T00:00:00Z\",\"plugins","today\",\"plugins")),
        "a list without a time");
    check(!parseStoreCatalog(catalogOf(available)+std::string(storeCatalogBytes,' ')),"a list that is too large");
    std::string many;
    for(std::size_t at=0;at<=storeCatalogLimit;++at)many+=at?",0":"0";
    check(!parseStoreCatalog(catalogOf(many)),"too many entries");
}

void checkTiers() {
    const PluginTrustTier tiers[]{PluginTrustTier::officialSigned,PluginTrustTier::githubCatalog,PluginTrustTier::githubDirect};
    std::set<std::wstring> texts;
    for(const auto tier:tiers){
        const auto label=pluginTrustTierLabel(tier);
        texts.insert(label);
        const bool isSigned=tier==PluginTrustTier::officialSigned;
        check((label.find(L"未署名")==std::wstring::npos)==isSigned&&(label.find(L"公式")!=std::wstring::npos)==isSigned,
            "only the signed list is told as official and signed");
        check(isSigned||pluginTrustTierDetail(tier,true)!=pluginTrustTierDetail(tier,false),
            "with and without a SHA-256 are told apart");
    }
    check(texts.size()==3,"each tier has its own label");
    const auto categories=pluginStoreCategories();
    check(categories.size()==8&&std::set<std::wstring_view>(categories.begin(),categories.end()).size()==8&&
        std::find(categories.begin(),categories.end(),std::wstring_view(L"ai"))!=categories.end(),"the categories, with AI");
}

// The list of this repository says what is in it, and does not say that there is a package where there is none.
void checkPublished(const fs::path& source) {
    const auto catalog=parseStoreCatalog(slurp(source/"registry/catalog.json"));
    check(catalog.has_value(),"registry/catalog.json is a list");
    if(!catalog)return;
    for(const auto& [reason,count]:catalog->skipped)
        check(false,"registry/catalog.json: "+std::to_string(count)+" entries are left out");
    std::size_t samples=0;
    for(const auto& folder:fs::directory_iterator(source/"samples/plugins"))
        if(fs::exists(folder.path()/"plugin.json"))++samples;
    check(catalog->plugins.size()>=14&&samples>=14,"the plugins of this repository are listed");
    std::wstring_view before;
    for(const auto& entry:catalog->plugins){
        const auto id=narrow(entry.id);
        check(before<entry.id,"in the order of the ids: "+id);
        before=entry.id;
        constexpr std::wstring_view own=L"io.github.luardex.";
        if(!entry.id.starts_with(own))continue;
        const auto manifest=readStoreJson(slurp(source/"samples/plugins"/id.substr(own.size())/"plugin.json"),storeApiBytes);
        check(manifest.has_value(),"the manifest of "+id);
        if(!manifest)continue;
        using store_detail::names;
        check(store_detail::textOf(*manifest,L"id")==entry.id&&store_detail::textOf(*manifest,L"name")==entry.name&&
            names(*manifest,L"permissions",16,L":",true,L"")==entry.permissions&&
            names(*manifest,L"contributes",8,L"",true,L"")==entry.contributes&&
            names(*manifest,L"requires",16,L"",true,L"")==entry.needs,"the list says what the manifest does: "+id);
    }
}
}

int main() {
    const fs::path source(LUARDEX_SOURCE_DIR);
    checkTargets();
    checkHosts(source);
    checkReleases();
    checkSidecars();
    checkCatalog();
    checkTiers();
    checkPublished(source);
    std::cout<<checks<<" checks, "<<failures<<" failed\n";
    return failures?1:0;
}
