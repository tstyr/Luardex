#pragma once
#include "plugins/plugin_text.h"
#include "plugins/plugin_version.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// What the store accepts from GitHub: the names a user types, the answer of the Releases API and the list in
// registry/catalog.json (docs/plugin-registry.md). Only rules: no Windows header, no request, no file. The part that
// asks and downloads is github_store.cpp. tests/portable/GitHubStoreScenario.cpp checks this file.
//
// Nothing here is signed. What these rules let through is well formed, which says nothing about its author.
namespace dx {
// Where something to install comes from. It is told on every screen and before every installation, and it is set by
// the code that fetched it: nothing that is read can name its own tier.
enum class PluginTrustTier {
    officialSigned, // The list that a key compiled into this build signed (plugin_registry.h).
    githubCatalog,  // registry/catalog.json over https. Not signed.
    githubDirect,   // A release of a repository that the user named. Not signed, and not in a list.
};

inline constexpr std::size_t storeCatalogBytes=1024*1024,storeApiBytes=1024*1024,storeSidecarBytes=4096;
inline constexpr unsigned long long storePackageBytes=64ull*1024*1024;
inline constexpr std::size_t storeCatalogLimit=500,storeAssetLimit=20;
inline constexpr wchar_t storeCatalogUrl[]=L"https://raw.githubusercontent.com/tstyr/Luardex/main/registry/catalog.json";
inline constexpr std::wstring_view storePackageExtension=L".luardex-plugin";

// The hosts of each kind of request, and of each of its redirects. No request is made to any other.
inline constexpr std::array<std::wstring_view,1> storeApiHosts{L"api.github.com"};
inline constexpr std::array<std::wstring_view,2> storeCatalogHosts{L"raw.githubusercontent.com",L"tstyr.github.io"};
inline constexpr std::array<std::wstring_view,3> storePackageHosts{
    L"github.com",L"objects.githubusercontent.com",L"release-assets.githubusercontent.com"};

// The categories of the store: those of the signed list and "ai". The signed list keeps its own
// (pluginRegistryCategories), which its schema and its script share.
inline std::span<const std::wstring_view> pluginStoreCategories() {
    static constexpr std::wstring_view categories[]{
        L"productivity",L"system",L"media",L"search",L"information",L"developer",L"ai",L"fun"};
    return categories;
}

inline std::wstring pluginTrustTierLabel(PluginTrustTier tier) {
    switch(tier){
    case PluginTrustTier::officialSigned:return L"公式・署名済み";
    case PluginTrustTier::githubCatalog:return L"GitHub 一覧・未署名";
    case PluginTrustTier::githubDirect:break;
    }
    return L"GitHub 直接・未署名";
}
// digest: the source names a SHA-256 for the package.
inline std::wstring pluginTrustTierDetail(PluginTrustTier tier,bool digest) {
    switch(tier){
    case PluginTrustTier::officialSigned:
        return L"公式の一覧の署名と、一覧に書かれた SHA-256 を確かめます。作者やプラグインの安全を保証するものではありません。";
    case PluginTrustTier::githubCatalog:
        return digest?L"署名のない GitHub の一覧です。取得したファイルを、一覧の SHA-256 と照合します。同じファイルかを確かめるだけで、作者や安全は確かめません。":
            L"署名のない GitHub の一覧です。SHA-256 の記載がないため、ファイルが作者の公開したものと同じかを確かめられません。";
    case PluginTrustTier::githubDirect:break;
    }
    return digest?L"入力したリポジトリの Releases から直接取得します。同じリリースにある SHA-256 と照合しますが、作者や安全は確かめません。":
        L"入力したリポジトリの Releases から直接取得します。SHA-256 のファイルがないため、内容の照合はできません。";
}

// ---- Names and addresses

namespace store_detail {
inline bool letterOrDigit(wchar_t c) {
    return (c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')||(c>=L'0'&&c<=L'9');
}
inline bool made(std::wstring_view text,std::wstring_view more) {
    return !text.empty()&&std::all_of(text.begin(),text.end(),[&](wchar_t c){
        return letterOrDigit(c)||more.find(c)!=std::wstring_view::npos;
    });
}
inline bool upward(std::wstring_view text) { return text==L"."||text.find(L"..")!=std::wstring_view::npos; }
inline std::vector<std::wstring_view> split(std::wstring_view text,wchar_t at) {
    std::vector<std::wstring_view> parts;
    for(;;){
        const auto end=text.find(at);
        parts.push_back(text.substr(0,end));
        if(end==std::wstring_view::npos)return parts;
        text.remove_prefix(end+1);
    }
}
inline std::wstring lowered(std::wstring_view text) {
    std::wstring result(text);
    for(auto& c:result)if(c>=L'A'&&c<=L'Z')c=static_cast<wchar_t>(c-L'A'+L'a');
    return result;
}
}

inline bool githubOwner(std::wstring_view text) {
    return text.size()<=39&&store_detail::made(text,L"-")&&text.front()!=L'-'&&text.back()!=L'-';
}
inline bool githubRepository(std::wstring_view text) {
    return text.size()<=100&&store_detail::made(text,L"._-")&&!store_detail::upward(text);
}
// GitHub allows more, such as "/". What is not in this set would have to be escaped in an address.
inline bool githubTag(std::wstring_view text) {
    return text.size()<=100&&store_detail::made(text,L"._+-")&&!store_detail::upward(text);
}
inline bool storeDigest(std::wstring_view text) {
    return text.size()==64&&std::all_of(text.begin(),text.end(),
        [](wchar_t c){return (c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f');});
}
// The names of GitHub do not differ by case.
inline bool sameRepository(std::wstring_view a,std::wstring_view b) {
    return store_detail::lowered(a)==store_detail::lowered(b);
}

struct GitHubTarget {
    std::wstring owner,repository,tag; // Without a tag: the latest release.
    std::wstring name() const { return owner+L"/"+repository; }
    bool operator==(const GitHubTarget&) const=default;
};
// owner/repo, https://github.com/owner/repo or https://github.com/owner/repo/releases/tag/<tag>, and nothing else: no
// other scheme or host, no query, no fragment, no escape and no "..". Spaces around it, one "/" at the end and the
// ".git" of a clone address are taken off.
inline std::optional<GitHubTarget> parseGitHubTarget(std::wstring_view text) {
    if(text.size()>400)return std::nullopt;
    const auto blank=[](wchar_t c){return c==L' '||c==L'\t'||c==L'\r'||c==L'\n'||c==L'\x3000';};
    while(!text.empty()&&blank(text.front()))text.remove_prefix(1);
    while(!text.empty()&&blank(text.back()))text.remove_suffix(1);
    constexpr std::wstring_view site=L"https://github.com/";
    const bool address=text.starts_with(site);
    if(address)text.remove_prefix(site.size());
    if(text.ends_with(L"/"))text.remove_suffix(1);
    const auto parts=store_detail::split(text,L'/');
    GitHubTarget target;
    if(parts.size()==5&&address&&parts[2]==L"releases"&&parts[3]==L"tag"){
        if(!githubTag(parts[4]))return std::nullopt;
        target.tag=parts[4];
    }else if(parts.size()!=2)return std::nullopt;
    auto repository=parts[1];
    if(target.tag.empty()&&repository.size()>4&&repository.ends_with(L".git"))repository.remove_suffix(4);
    if(!githubOwner(parts[0])||!githubRepository(repository))return std::nullopt;
    target.owner=parts[0];
    target.repository=repository;
    return target;
}
inline std::wstring githubReleaseApiUrl(const GitHubTarget& target) {
    const auto releases=L"https://api.github.com/repos/"+target.owner+L"/"+target.repository+L"/releases/";
    return target.tag.empty()?releases+L"latest":releases+L"tags/"+target.tag;
}
// The newest ones, pre-releases among them: "latest" does not name those.
inline std::wstring githubReleaseListApiUrl(const GitHubTarget& target) {
    return L"https://api.github.com/repos/"+target.owner+L"/"+target.repository+L"/releases?per_page=5";
}
inline std::wstring githubRepositoryUrl(std::wstring_view name) { return L"https://github.com/"+std::wstring(name); }

// https and one of these hosts, without a user name and without a port.
inline bool storeUrlAllowed(std::wstring_view url,std::span<const std::wstring_view> hosts) {
    constexpr std::wstring_view scheme=L"https://";
    if(!url.starts_with(scheme)||url.size()>2048)return false;
    url.remove_prefix(scheme.size());
    const auto host=url.substr(0,url.find_first_of(L"/?#\\"));
    return host.size()<url.size()&&url[host.size()]==L'/'&&std::find(hosts.begin(),hosts.end(),host)!=hosts.end();
}

inline constexpr std::size_t storeAddressMost=512;
struct GitHubPackageAddress { std::wstring owner,repository,tag,file; };
// The rule of pluginRegistryPackageUrl, held to the same examples (tests/registry/urls.txt).
inline std::optional<GitHubPackageAddress> storePackageAddress(std::wstring_view url) {
    constexpr std::wstring_view site=L"https://github.com/";
    if(url.size()>storeAddressMost||!url.starts_with(site)||url.find(L"..")!=std::wstring_view::npos)return std::nullopt;
    const auto parts=store_detail::split(url.substr(site.size()),L'/');
    if(parts.size()!=6||parts[2]!=L"releases"||parts[3]!=L"download"||!store_detail::made(parts[0],L"-")||
        !store_detail::made(parts[1],L"._-")||!store_detail::made(parts[4],L"._+-")||
        !store_detail::made(parts[5],L"._+-"))return std::nullopt;
    for(const auto part:parts)if(part==L".")return std::nullopt;
    return GitHubPackageAddress{std::wstring(parts[0]),std::wstring(parts[1]),std::wstring(parts[4]),std::wstring(parts[5])};
}
// The rule of pluginRegistryHomepageUrl, held to the same examples (tests/registry/homepages.txt).
inline bool storeHomepageUrl(std::wstring_view url) {
    constexpr std::wstring_view scheme=L"https://";
    if(url.size()>200||!url.starts_with(scheme))return false;
    const auto rest=url.substr(scheme.size());
    const auto slash=rest.find(L'/');
    const auto host=rest.substr(0,slash);
    if(!store_detail::made(host,L".-")||!store_detail::letterOrDigit(host.front())||
        !store_detail::letterOrDigit(host.back()))return false;
    return slash==std::wstring_view::npos||store_detail::made(rest.substr(slash),L"._~!$&'()*+,;=:@%/?#-");
}
// The rule of validPluginId().
inline bool storePluginId(std::wstring_view id) {
    if(id.size()<3||id.size()>64)return false;
    const auto parts=store_detail::split(id,L'.');
    return parts.size()>=2&&std::all_of(parts.begin(),parts.end(),[](std::wstring_view part){
        return !part.empty()&&part.front()!=L'-'&&part.back()!=L'-'&&std::all_of(part.begin(),part.end(),
            [](wchar_t c){return (c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')||c==L'-';});
    });
}
// YYYY-MM-DDTHH:MM:SSZ. Two such times are in order as text.
inline bool storeTime(std::wstring_view text) {
    constexpr std::wstring_view form=L"0000-00-00T00:00:00Z";
    if(text.size()!=form.size())return false;
    for(std::size_t at=0;at<form.size();++at)
        if(form[at]==L'0'?text[at]<L'0'||text[at]>L'9':text[at]!=form[at])return false;
    const auto number=[&](std::size_t at){return (text[at]-L'0')*10+(text[at+1]-L'0');};
    const int year=number(0)*100+number(2),month=number(5),day=number(8);
    constexpr int days[]{31,28,31,30,31,30,31,31,30,31,30,31};
    const bool leap=year%4==0&&(year%100!=0||year%400==0);
    return year>=1970&&year<=2999&&month>=1&&month<=12&&day>=1&&
        day<=days[month-1]+(month==2&&leap?1:0)&&number(11)<24&&number(14)<60&&number(17)<60;
}

// ---- JSON

// A strict reader of UTF-8 for what comes from outside: no comments, no repeated key, a limit on depth and on the
// number of values. A number stays as it is written. Text is UTF-16, as everywhere in the application; on a
// platform with a wider wchar_t each unit takes one.
struct StoreJsonMember;
struct StoreJson {
    enum class Kind { null, boolean, number, text, array, object };
    Kind kind{Kind::null};
    bool flag{};
    std::string number;
    std::wstring text;
    std::vector<StoreJson> items;
    std::vector<StoreJsonMember> members;
    const StoreJson* find(std::wstring_view key) const;
};
struct StoreJsonMember { std::wstring key; StoreJson value; };
inline const StoreJson* StoreJson::find(std::wstring_view key) const {
    for(const auto& member:members)if(member.key==key)return &member.value;
    return nullptr;
}

namespace store_detail {
class JsonReader {
public:
    explicit JsonReader(std::string_view bytes):bytes_(bytes) {}
    std::optional<StoreJson> read() {
        StoreJson value;
        if(!readValue(value,0))return std::nullopt;
        skip();
        if(at_!=bytes_.size())return std::nullopt;
        return value;
    }
private:
    static constexpr int deepest=16;
    static constexpr std::size_t most=100000;
    std::string_view bytes_;
    std::size_t at_{},count_{};

    void skip() {
        while(at_<bytes_.size()&&(bytes_[at_]==' '||bytes_[at_]=='\t'||bytes_[at_]=='\r'||bytes_[at_]=='\n'))++at_;
    }
    bool take(char c) {
        skip();
        if(at_>=bytes_.size()||bytes_[at_]!=c)return false;
        ++at_;
        return true;
    }
    bool word(std::string_view expected) {
        if(!bytes_.substr(at_).starts_with(expected))return false;
        at_+=expected.size();
        return true;
    }
    bool readValue(StoreJson& value,int depth) {
        if(depth>deepest)return false;
        if(++count_>most)return false;
        skip();
        if(at_>=bytes_.size())return false;
        switch(bytes_[at_]){
        case '{':return readObject(value,depth);
        case '[':return readArray(value,depth);
        case '"':value.kind=StoreJson::Kind::text;return readText(value.text);
        case 't':value.kind=StoreJson::Kind::boolean;value.flag=true;return word("true");
        case 'f':value.kind=StoreJson::Kind::boolean;return word("false");
        case 'n':return word("null");
        default:return readNumber(value);
        }
    }
    bool readObject(StoreJson& value,int depth) {
        value.kind=StoreJson::Kind::object;
        ++at_;
        if(take('}'))return true;
        for(;;){
            StoreJsonMember member;
            skip();
            if(value.members.size()>=512||at_>=bytes_.size()||bytes_[at_]!='"'||!readText(member.key)||value.find(member.key)||!take(':')||
                !readValue(member.value,depth+1))return false;
            value.members.push_back(std::move(member));
            if(take('}'))return true;
            if(!take(','))return false;
        }
    }
    bool readArray(StoreJson& value,int depth) {
        value.kind=StoreJson::Kind::array;
        ++at_;
        if(take(']'))return true;
        for(;;){
            StoreJson item;
            if(!readValue(item,depth+1))return false;
            value.items.push_back(std::move(item));
            if(take(']'))return true;
            if(!take(','))return false;
        }
    }
    bool digits() {
        const auto from=at_;
        while(at_<bytes_.size()&&bytes_[at_]>='0'&&bytes_[at_]<='9')++at_;
        return at_>from;
    }
    bool readNumber(StoreJson& value) {
        value.kind=StoreJson::Kind::number;
        const auto from=at_;
        if(bytes_[at_]=='-')++at_;
        const auto whole=at_;
        if(!digits()||(at_>whole+1&&bytes_[whole]=='0'))return false;
        if(at_<bytes_.size()&&bytes_[at_]=='.'){++at_;if(!digits())return false;}
        if(at_<bytes_.size()&&(bytes_[at_]=='e'||bytes_[at_]=='E')){
            ++at_;
            if(at_<bytes_.size()&&(bytes_[at_]=='+'||bytes_[at_]=='-'))++at_;
            if(!digits())return false;
        }
        value.number=bytes_.substr(from,at_-from);
        return true;
    }
    static void append(std::wstring& text,char32_t point) {
        if(point<0x10000){text+=static_cast<wchar_t>(point);return;}
        text+=static_cast<wchar_t>(0xd800+((point-0x10000)>>10));
        text+=static_cast<wchar_t>(0xdc00+((point-0x10000)&0x3ff));
    }
    bool readText(std::wstring& text) {
        ++at_;
        while(at_<bytes_.size()){
            const auto byte=static_cast<unsigned char>(bytes_[at_]);
            if(byte=='"'){++at_;return true;}
            if(byte<0x20)return false;
            if(byte=='\\'){
                if(++at_>=bytes_.size())return false;
                switch(bytes_[at_++]){
                case '"':text+=L'"';break;
                case '\\':text+=L'\\';break;
                case '/':text+=L'/';break;
                case 'b':text+=L'\b';break;
                case 'f':text+=L'\f';break;
                case 'n':text+=L'\n';break;
                case 'r':text+=L'\r';break;
                case 't':text+=L'\t';break;
                case 'u':{
                    // Half of a pair is kept as it is; pluginShownText refuses it where it is not completed.
                    unsigned unit=0;
                    const auto hex=bytes_.substr(at_,4);
                    const auto read=std::from_chars(hex.data(),hex.data()+hex.size(),unit,16);
                    if(hex.size()!=4||read.ec!=std::errc{}||read.ptr!=hex.data()+4)return false;
                    at_+=4;
                    text+=static_cast<wchar_t>(unit);
                    break;
                }
                default:return false;
                }
                continue;
            }
            if(!readPoint(text))return false;
        }
        return false;
    }
    bool readPoint(std::wstring& text) {
        const auto first=static_cast<unsigned char>(bytes_[at_]);
        const int more=first<0x80?0:first>=0xc2&&first<0xe0?1:first>=0xe0&&first<0xf0?2:first>=0xf0&&first<0xf5?3:-1;
        if(more<0||bytes_.size()-at_<static_cast<std::size_t>(more)+1)return false;
        char32_t point=more==0?first:static_cast<char32_t>(first&(0x3f>>more));
        for(int each=1;each<=more;++each){
            const auto next=static_cast<unsigned char>(bytes_[at_+static_cast<std::size_t>(each)]);
            if((next&0xc0)!=0x80)return false;
            point=(point<<6)|(next&0x3fu);
        }
        // Longer than needed, half of a pair, or beyond the last one.
        constexpr char32_t least[]{0,0x80,0x800,0x10000};
        if(point<least[more]||(point>=0xd800&&point<=0xdfff)||point>0x10ffff)return false;
        at_+=static_cast<std::size_t>(more)+1;
        append(text,point);
        return true;
    }
};
}
inline std::optional<StoreJson> readStoreJson(std::string_view bytes,std::size_t limit) {
    if(bytes.size()>limit)return std::nullopt;
    if(bytes.starts_with("\xEF\xBB\xBF"))bytes.remove_prefix(3);
    return store_detail::JsonReader(bytes).read();
}

namespace store_detail {
inline const StoreJson* member(const StoreJson& json,std::wstring_view key,StoreJson::Kind kind) {
    const auto* found=json.find(key);
    return found&&found->kind==kind?found:nullptr;
}
inline std::wstring textOf(const StoreJson& json,std::wstring_view key) {
    const auto* found=member(json,key,StoreJson::Kind::text);
    return found?found->text:std::wstring{};
}
inline bool flagOf(const StoreJson& json,std::wstring_view key) {
    const auto* found=member(json,key,StoreJson::Kind::boolean);
    return found&&found->flag;
}
// A whole number from 1 to most.
inline std::optional<unsigned long long> wholeOf(const StoreJson& json,std::wstring_view key,unsigned long long most) {
    const auto* found=member(json,key,StoreJson::Kind::number);
    if(!found)return std::nullopt;
    unsigned long long value=0;
    const auto* end=found->number.data()+found->number.size();
    const auto read=std::from_chars(found->number.data(),end,value);
    if(read.ec!=std::errc{}||read.ptr!=end||value<1||value>most)return std::nullopt;
    return value;
}
}

// ---- A release

struct GitHubAsset {
    std::wstring name,url;
    unsigned long long size{};
    std::wstring digestUrl; // <name>.sha256 of the same release; empty when there is none.
};
struct GitHubRelease {
    std::wstring owner,repository,tag,title,notes,publishedAt; // notes: the beginning, without what is not shown.
    bool prerelease{};
    std::vector<GitHubAsset> packages; // The .luardex-plugin files, in the order of the release.
    std::size_t unusable{};            // Further ones, whose name, size or address is refused.
    std::wstring name() const { return owner+L"/"+repository; }
};
enum class GitHubReleaseProblem {
    none,
    malformed, // Not the answer that was asked for.
    draft,     // Not published.
    moved,     // The files are those of another repository than the one that was named.
    noRelease, // The list of releases has none.
    noPackage, // release is given: it has no package that can be used.
};
struct GitHubReleaseRead {
    std::optional<GitHubRelease> release;
    GitHubReleaseProblem problem{};
};

// The first lines of text from outside, each without what pluginShownText refuses.
inline std::wstring storeExcerpt(std::wstring_view text,std::size_t lines=6,std::size_t most=400) {
    std::wstring result;
    std::size_t count=0;
    for(const auto line:store_detail::split(text,L'\n')){
        const auto shown=pluginShownText(line.substr(0,most+1));
        if(shown.blank)continue;
        if(count==lines||result.size()>=most)return result+L"\n…";
        if(count++)result+=L'\n';
        auto kept=shown.text;
        const auto room=most-std::min(most,result.size());
        if(kept.size()>room){
            kept.resize(room);
            // Not in the middle of a pair.
            if(!kept.empty()&&kept.back()>=0xd800&&kept.back()<=0xdbff)kept.pop_back();
            return result+kept+L"…";
        }
        result+=kept;
    }
    return result;
}

namespace store_detail {
inline GitHubReleaseRead readRelease(const StoreJson& json,const GitHubTarget& target) {
    using Kind=StoreJson::Kind;
    const auto no=[](GitHubReleaseProblem problem){return GitHubReleaseRead{std::nullopt,problem};};
    const auto* assets=member(json,L"assets",Kind::array);
    GitHubRelease release;
    release.owner=target.owner;
    release.repository=target.repository;
    release.tag=textOf(json,L"tag_name");
    if(json.kind!=Kind::object||!assets||!githubTag(release.tag)||(!target.tag.empty()&&release.tag!=target.tag))
        return no(GitHubReleaseProblem::malformed);
    if(flagOf(json,L"draft"))return no(GitHubReleaseProblem::draft);
    release.prerelease=flagOf(json,L"prerelease");
    release.title=storeExcerpt(textOf(json,L"name"),1,120);
    release.notes=storeExcerpt(textOf(json,L"body"));
    if(auto time=textOf(json,L"published_at");storeTime(time))release.publishedAt=std::move(time);
    // The address of a file of this very release. Another repository means that this one was renamed or handed on:
    // the user is to look at that name first.
    const auto addressOf=[&](const StoreJson& asset,std::wstring_view name,bool& moved)->std::wstring {
        auto url=textOf(asset,L"browser_download_url");
        if(url.size()>storeAddressMost*3)return {}; // Too long even if all of it were escaped.
        // GitHub escapes the "+" of a version. It answers to the plain one too, which is what the rules of an address
        // know. Any other escape stays and is refused by them.
        for(auto at=url.find(L'%');at!=std::wstring::npos;at=url.find(L'%',at+1)){
            const auto code=std::wstring_view(url).substr(at,3);
            if(code==L"%2B"||code==L"%2b")url.replace(at,3,L"+");
        }
        const auto address=storePackageAddress(url);
        if(!address||address->tag!=release.tag||address->file!=name)return {};
        if(!sameRepository(address->owner+L"/"+address->repository,target.name())){moved=true;return {};}
        return url;
    };
    for(const auto& asset:assets->items){
        const auto name=textOf(asset,L"name");
        if(name.size()<=storePackageExtension.size()||!name.ends_with(storePackageExtension))continue;
        GitHubAsset package;
        package.name=name;
        bool moved=false;
        package.url=addressOf(asset,name,moved);
        if(moved)return no(GitHubReleaseProblem::moved);
        const auto size=wholeOf(asset,L"size",storePackageBytes);
        const auto uploaded=[](const StoreJson& each){
            const auto* state=each.find(L"state");
            return !state||(state->kind==Kind::text&&state->text==L"uploaded");
        };
        bool usable=!package.url.empty()&&size&&uploaded(asset)&&release.packages.size()<storeAssetLimit;
        // A file that says what the package has to be and cannot be asked rules the package out: it is not taken as
        // if there were none.
        for(const auto& other:assets->items)if(textOf(other,L"name")==name+L".sha256"){
            package.digestUrl=addressOf(other,name+L".sha256",moved);
            usable=usable&&!package.digestUrl.empty()&&uploaded(other)&&wholeOf(other,L"size",storeSidecarBytes);
        }
        if(!usable){++release.unusable;continue;}
        package.size=*size;
        release.packages.push_back(std::move(package));
    }
    const auto problem=release.packages.empty()?GitHubReleaseProblem::noPackage:GitHubReleaseProblem::none;
    return {std::move(release),problem};
}
}
// The answer for one release, asked for with githubReleaseApiUrl(target).
inline GitHubReleaseRead parseGitHubRelease(std::string_view bytes,const GitHubTarget& target) {
    const auto json=readStoreJson(bytes,storeApiBytes);
    if(!json)return {std::nullopt,GitHubReleaseProblem::malformed};
    return store_detail::readRelease(*json,target);
}
// The newest published release of the answer for githubReleaseListApiUrl(target), also when it is a pre-release.
inline GitHubReleaseRead parseGitHubReleaseList(std::string_view bytes,const GitHubTarget& target) {
    const auto json=readStoreJson(bytes,storeApiBytes);
    if(!json||json->kind!=StoreJson::Kind::array)return {std::nullopt,GitHubReleaseProblem::malformed};
    for(const auto& each:json->items)
        if(!store_detail::flagOf(each,L"draft"))return store_detail::readRelease(each,target);
    return {std::nullopt,GitHubReleaseProblem::noRelease};
}
// One line: the digest in lower case, and after it nothing or the name of the file, as sha256sum writes it.
inline std::optional<std::wstring> parseSha256Sidecar(std::string_view bytes,std::wstring_view file) {
    if(bytes.size()>storeSidecarBytes)return std::nullopt;
    while(!bytes.empty()&&(bytes.back()=='\n'||bytes.back()=='\r'||bytes.back()==' '))bytes.remove_suffix(1);
    std::wstring line;
    for(const char c:bytes){
        if(c<0x20||c>0x7e)return std::nullopt;
        line+=static_cast<wchar_t>(c);
    }
    const auto digest=line.substr(0,64);
    if(!storeDigest(digest))return std::nullopt;
    std::wstring_view rest(line);
    rest.remove_prefix(64);
    if(rest.empty())return digest;
    if(rest.front()!=L' ')return std::nullopt;
    while(!rest.empty()&&rest.front()==L' ')rest.remove_prefix(1);
    if(rest.starts_with(L"*"))rest.remove_prefix(1);
    if(rest!=file)return std::nullopt;
    return digest;
}

// ---- The list

struct StoreCatalogEntry {
    std::wstring id,name,author,summary,description,category,homepage,license; // homepage may be empty.
    std::vector<std::wstring> tags;
    std::wstring repository; // owner/repo
    std::wstring version,minHostVersion;
    std::vector<std::wstring> needs,permissions,contributes;
    // Empty and 0 for one that is listed without a package ("status": "source"). sha256 can also be empty for one
    // that has a package, and is then told as not checked.
    std::wstring packageUrl,sha256,publishedAt;
    unsigned long long size{};
};
struct StoreCatalog {
    std::wstring updatedAt;
    std::vector<StoreCatalogEntry> plugins;
    std::vector<std::pair<std::wstring,std::size_t>> skipped; // Entries that were left out, by why.
};

namespace store_detail {
struct Refused { const wchar_t* reason; };
[[noreturn]] inline void refuse(const wchar_t* reason) { throw Refused{reason}; }

inline std::wstring given(const StoreJson& json,std::wstring_view key,std::size_t most,const wchar_t* reason,
    bool optional=false) {
    const auto* found=json.find(key);
    if(!found){
        if(optional)return {};
        refuse(reason);
    }
    if(found->kind!=StoreJson::Kind::text||found->text.size()>most||!pluginShownText(found->text).plain())
        refuse(reason);
    return found->text;
}
inline std::vector<std::wstring> names(const StoreJson& json,std::wstring_view key,std::size_t most,
    std::wstring_view more,bool optional,const wchar_t* reason) {
    std::vector<std::wstring> result;
    const auto* found=json.find(key);
    if(!found&&optional)return result;
    if(!found||found->kind!=StoreJson::Kind::array||found->items.size()>most)refuse(reason);
    for(const auto& item:found->items){
        const bool plain=!item.text.empty()&&item.text.size()<=32&&std::all_of(item.text.begin(),item.text.end(),
            [&](wchar_t c){
                return (c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')||c==L'-'||more.find(c)!=std::wstring_view::npos;
            });
        if(item.kind!=StoreJson::Kind::text||!plain||std::find(result.begin(),result.end(),item.text)!=result.end())
            refuse(reason);
        result.push_back(item.text);
    }
    return result;
}
inline StoreCatalogEntry readEntry(const StoreJson& json) {
    if(json.kind!=StoreJson::Kind::object)refuse(L"項目の形式が正しくありません");
    StoreCatalogEntry entry;
    entry.id=given(json,L"id",64,L"ID が正しくありません");
    if(!storePluginId(entry.id))refuse(L"ID が正しくありません");
    entry.name=given(json,L"name",64,L"名前が正しくありません");
    entry.author=given(json,L"author",64,L"作者が正しくありません");
    entry.summary=given(json,L"summary",160,L"要約が正しくありません");
    entry.description=given(json,L"description",1000,L"説明が正しくありません");
    entry.category=given(json,L"category",32,L"分類が正しくありません");
    const auto known=pluginStoreCategories();
    if(std::find(known.begin(),known.end(),std::wstring_view(entry.category))==known.end())refuse(L"知らない分類です");
    if(const auto* tags=json.find(L"tags")){
        if(tags->kind!=StoreJson::Kind::array||tags->items.size()>8)refuse(L"タグが正しくありません");
        for(const auto& tag:tags->items){
            if(tag.kind!=StoreJson::Kind::text||tag.text.size()>32||!pluginShownText(tag.text).plain()||
                std::find(entry.tags.begin(),entry.tags.end(),tag.text)!=entry.tags.end())refuse(L"タグが正しくありません");
            entry.tags.push_back(tag.text);
        }
    }
    entry.homepage=given(json,L"homepage",200,L"ホームページの URL が正しくありません",true);
    if(!entry.homepage.empty()&&!storeHomepageUrl(entry.homepage))refuse(L"ホームページの URL が正しくありません");
    entry.license=given(json,L"license",64,L"ライセンスが正しくありません");
    entry.repository=given(json,L"repository",140,L"リポジトリの名前が正しくありません");
    const auto target=parseGitHubTarget(entry.repository);
    if(!target||target->name()!=entry.repository)refuse(L"リポジトリの名前が正しくありません");
    entry.version=given(json,L"version",20,L"版の番号が正しくありません");
    if(!pluginVersionParts(entry.version))refuse(L"版の番号が正しくありません");
    entry.minHostVersion=given(json,L"minHostVersion",27,L"必要な本体の版が正しくありません",true);
    if(!entry.minHostVersion.empty()&&!pluginVersionParts(entry.minHostVersion,true))
        refuse(L"必要な本体の版が正しくありません");
    entry.needs=names(json,L"requires",16,L"",true,L"必要な機能の書き方が正しくありません");
    entry.permissions=names(json,L"permissions",16,L":",false,L"権限の書き方が正しくありません");
    entry.contributes=names(json,L"contributes",8,L"",false,L"表示先の書き方が正しくありません");

    const auto status=given(json,L"status",16,L"配布の状態が正しくありません");
    if(status==L"source"){
        // Nothing to download, and nothing that looks as if there were.
        for(const auto* key:{L"packageUrl",L"size",L"sha256",L"publishedAt"})
            if(json.find(key))refuse(L"配布の状態が正しくありません");
        return entry;
    }
    if(status!=L"available")refuse(L"配布の状態が正しくありません");
    entry.packageUrl=given(json,L"packageUrl",512,L"配布 URL が正しくありません");
    const auto address=storePackageAddress(entry.packageUrl);
    if(!address||!address->file.ends_with(storePackageExtension)||
        !sameRepository(address->owner+L"/"+address->repository,entry.repository))refuse(L"配布 URL が正しくありません");
    const auto size=wholeOf(json,L"size",storePackageBytes);
    if(!size)refuse(L"パッケージの大きさが正しくありません");
    entry.size=*size;
    entry.sha256=given(json,L"sha256",64,L"SHA-256 が正しくありません",true);
    if(!entry.sha256.empty()&&!storeDigest(entry.sha256))refuse(L"SHA-256 が正しくありません");
    entry.publishedAt=given(json,L"publishedAt",20,L"公開日時が正しくありません");
    if(!storeTime(entry.publishedAt))refuse(L"公開日時が正しくありません");
    return entry;
}
}
// Anything wrong with the list as a whole gives nothing; a wrong entry only leaves that entry out. Keys that are not
// known are passed over.
inline std::optional<StoreCatalog> parseStoreCatalog(std::string_view bytes) {
    using Kind=StoreJson::Kind;
    const auto json=readStoreJson(bytes,storeCatalogBytes);
    if(!json||json->kind!=Kind::object||!store_detail::wholeOf(*json,L"catalogVersion",1))return std::nullopt;
    StoreCatalog catalog;
    catalog.updatedAt=store_detail::textOf(*json,L"updatedAt");
    const auto* plugins=store_detail::member(*json,L"plugins",Kind::array);
    if(!storeTime(catalog.updatedAt)||!plugins||plugins->items.size()>storeCatalogLimit)return std::nullopt;
    const auto skip=[&](const wchar_t* reason){
        for(auto& [why,count]:catalog.skipped)if(why==reason){++count;return;}
        catalog.skipped.emplace_back(reason,1);
    };
    for(const auto& each:plugins->items){
        try{
            // An id that is listed twice names no one plugin.
            const auto id=store_detail::textOf(each,L"id");
            if(!id.empty()&&std::count_if(plugins->items.begin(),plugins->items.end(),
                [&](const StoreJson& other){return store_detail::textOf(other,L"id")==id;})>1)
                store_detail::refuse(L"同じ ID が複数あります");
            catalog.plugins.push_back(store_detail::readEntry(each));
        }catch(const store_detail::Refused& refused){skip(refused.reason);}
    }
    return catalog;
}
}
