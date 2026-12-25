#include "plugins/plugin_registry.h"

#include "core/storage.h"
#include "plugins/plugin_protocol.h"
#include "update/files.h"
#include "update/manifest.h"
#include "update/policy.h"
#include "update/semver.h"
#include "update/trust_state.h"

#include <array>
#include <charconv>
#include <cmath>
#include <map>

namespace dx {
using namespace winrt::Windows::Data::Json;
namespace {
constexpr size_t signatureBytes=8*1024;
constexpr wchar_t notAvailable[]=L"一覧はまだ用意されていません（一覧の署名を確かめる鍵が、この版にはありません）";
constexpr wchar_t notPublished[]=L"一覧はまだ用意されていません（配布元にまだ公開されていません）";
constexpr wchar_t cancelledText[]=L"取り消しました";
// Our own limit on the whole, not a server that stayed silent.
constexpr wchar_t overdueText[]=L"時間の上限を超えたため中止しました";
constexpr wchar_t recordUnreadable[]=L"一覧の確認の記録を読めないため、一覧を使いません";

fs::path folderOf(const RegistryEnvironment& environment) { return environment.data/L"plugin-registry"; }
bool cancelled(HANDLE cancel) { return cancel&&WaitForSingleObject(cancel,0)==WAIT_OBJECT_0; }

// ---- The form of the list. Read only after its signature has verified.

struct Refused { const wchar_t* reason; };
[[noreturn]] void refuse(const wchar_t* reason) { throw Refused{reason}; }

// Control characters, marks that reorder text or take no room, and halves of a surrogate pair: a name must read
// as it is written. Build-Registry.ps1 refuses the same.
bool printable(std::wstring_view text) {
    for(size_t at=0;at<text.size();++at){
        const wchar_t c=text[at];
        if(c>=0xd800&&c<=0xdfff){
            if(c>0xdbff||at+1==text.size()||text[at+1]<0xdc00||text[at+1]>0xdfff)return false;
            ++at;
        }else if(c<32||(c>=0x7f&&c<=0x9f)||c==0x061c||(c>=0x200b&&c<=0x200f)||(c>=0x2028&&c<=0x202e)||
            c==0x2060||(c>=0x2066&&c<=0x2069)||c==0xfeff)return false;
    }
    return true;
}
std::wstring textValue(const IJsonValue& value,size_t most,const wchar_t* reason) {
    if(value.ValueType()!=JsonValueType::String)refuse(reason);
    std::wstring text{value.GetString()};
    if(text.size()>most||!printable(text))refuse(reason);
    return text;
}
std::wstring requiredText(const JsonObject& json,const wchar_t* key,size_t most,const wchar_t* reason) {
    if(!json.HasKey(key))refuse(reason);
    auto text=textValue(json.GetNamedValue(key),most,reason);
    if(text.empty())refuse(reason);
    return text;
}
std::wstring optionalText(const JsonObject& json,const wchar_t* key,size_t most,const wchar_t* reason) {
    return json.HasKey(key)?textValue(json.GetNamedValue(key),most,reason):std::wstring{};
}
JsonArray arrayOf(const JsonObject& json,const wchar_t* key,size_t most,const wchar_t* reason) {
    if(!json.HasKey(key)||json.GetNamedValue(key).ValueType()!=JsonValueType::Array)refuse(reason);
    const auto array=json.GetNamedArray(key);
    if(array.Size()>most)refuse(reason);
    return array;
}
// Short names of a-z, 0-9, "-" and, where given, more: features, permissions and places of display.
std::vector<std::wstring> names(const JsonObject& json,const wchar_t* key,size_t most,std::wstring_view more,
    bool mayBeAbsent,const wchar_t* reason) {
    std::vector<std::wstring> result;
    if(mayBeAbsent&&!json.HasKey(key))return result;
    for(const auto& value:arrayOf(json,key,most,reason)){
        auto name=textValue(value,32,reason);
        const auto allowed=[&](wchar_t c){
            return (c>=L'a'&&c<=L'z')||(c>=L'0'&&c<=L'9')||c==L'-'||more.find(c)!=std::wstring_view::npos;
        };
        if(name.empty()||!std::all_of(name.begin(),name.end(),allowed)||
            std::find(result.begin(),result.end(),name)!=result.end())refuse(reason);
        result.push_back(std::move(name));
    }
    return result;
}
// Dot separated numbers of up to six digits, as plugin.json writes versions. A missing fourth one is zero.
std::optional<std::array<unsigned,4>> numbers(std::wstring_view text,int least,int most) {
    std::array<unsigned,4> result{};
    int parts=1,digits=0;
    for(const wchar_t c:text){
        if(c>=L'0'&&c<=L'9'){
            if(++digits>6||parts>most)return std::nullopt;
            auto& number=result[static_cast<size_t>(parts-1)];
            number=number*10+static_cast<unsigned>(c-L'0');
        }else if(c==L'.'&&digits&&parts<most){++parts;digits=0;}
        else return std::nullopt;
    }
    if(parts<least||!digits)return std::nullopt;
    return result;
}
double wholeNumber(const JsonObject& json,const wchar_t* key,double most,const wchar_t* reason) {
    if(!json.HasKey(key)||json.GetNamedValue(key).ValueType()!=JsonValueType::Number)refuse(reason);
    const double value=json.GetNamedNumber(key);
    if(!(value>=1&&value<=most&&value==std::floor(value)))refuse(reason);
    return value;
}
RegistryVersion readVersion(const JsonObject& json) {
    RegistryVersion result;
    result.version=requiredText(json,L"version",20,L"版の番号が正しくありません");
    if(!numbers(result.version,3,3))refuse(L"版の番号が正しくありません");
    result.minHostVersion=optionalText(json,L"minHostVersion",27,L"必要な本体の版が正しくありません");
    if(!result.minHostVersion.empty()&&!numbers(result.minHostVersion,3,4))
        refuse(L"必要な本体の版が正しくありません");
    result.needs=names(json,L"requires",16,L"",true,L"必要な機能の書き方が正しくありません");
    result.permissions=names(json,L"permissions",16,L":",false,L"権限の書き方が正しくありません");
    result.contributes=names(json,L"contributes",8,L"",false,L"表示先の書き方が正しくありません");
    result.packageUrl=requiredText(json,L"packageUrl",512,L"配布 URL が正しくありません");
    if(!pluginRegistryPackageUrl(result.packageUrl))refuse(L"配布 URL が正しくありません");
    result.size=static_cast<unsigned long long>(wholeNumber(json,L"size",
        static_cast<double>(update::packageBytesLimit),L"パッケージの大きさが正しくありません"));
    result.sha256=requiredText(json,L"sha256",64,L"SHA-256 が正しくありません");
    if(!update::lowerHexDigest(result.sha256))refuse(L"SHA-256 が正しくありません");
    result.publishedAt=requiredText(json,L"publishedAt",20,L"公開日時が正しくありません");
    if(!update::parseUtcTime(result.publishedAt))refuse(L"公開日時が正しくありません");
    return result;
}
RegistryPlugin readPlugin(const JsonObject& json) {
    RegistryPlugin result;
    result.id=requiredText(json,L"id",64,L"ID が正しくありません");
    if(!validPluginId(result.id))refuse(L"ID が正しくありません");
    result.name=requiredText(json,L"name",64,L"名前が正しくありません");
    result.author=requiredText(json,L"author",64,L"作者が正しくありません");
    result.summary=requiredText(json,L"summary",160,L"要約が正しくありません");
    result.description=requiredText(json,L"description",1000,L"説明が正しくありません");
    result.category=requiredText(json,L"category",32,L"分類が正しくありません");
    const auto categories=pluginRegistryCategories();
    if(std::find(categories.begin(),categories.end(),std::wstring_view(result.category))==categories.end())
        refuse(L"知らない分類です");
    if(json.HasKey(L"tags"))for(const auto& value:arrayOf(json,L"tags",8,L"タグが正しくありません")){
        auto tag=textValue(value,32,L"タグが正しくありません");
        if(tag.empty()||std::find(result.tags.begin(),result.tags.end(),tag)!=result.tags.end())
            refuse(L"タグが正しくありません");
        result.tags.push_back(std::move(tag));
    }
    result.homepage=optionalText(json,L"homepage",200,L"ホームページの URL が正しくありません");
    if(!result.homepage.empty()&&!pluginRegistryHomepageUrl(result.homepage))refuse(L"ホームページの URL が正しくありません");
    result.license=requiredText(json,L"license",64,L"ライセンスが正しくありません");
    for(const auto& value:arrayOf(json,L"versions",static_cast<uint32_t>(pluginRegistryVersionLimit),
            L"版の一覧が正しくありません")){
        if(value.ValueType()!=JsonValueType::Object)refuse(L"版の一覧が正しくありません");
        auto version=readVersion(value.GetObject());
        if(!result.versions.empty()&&
            *numbers(version.version,3,3)>=*numbers(result.versions.back().version,3,3))
            refuse(L"版が新しい順に並んでいません");
        result.versions.push_back(std::move(version));
    }
    if(result.versions.empty())refuse(L"版の一覧が正しくありません");
    return result;
}
struct Parsed {
    RegistryIndex index;
    std::vector<std::wstring> revokedKeyIds;
};
// Anything wrong with the list as a whole gives nothing; a wrong entry only leaves that entry out.
std::optional<Parsed> parse(std::string_view bytes) {
    if(bytes.starts_with("\xEF\xBB\xBF"))bytes.remove_prefix(3);
    if(pluginJsonTooDeep(bytes))return std::nullopt;
    const auto wide=pluginWide(bytes);
    try{
        JsonObject json{nullptr};
        if(!wide||!JsonObject::TryParse(*wide,json))return std::nullopt;
        if(wholeNumber(json,L"registryVersion",1,L"")!=1)return std::nullopt;
        Parsed result;
        // The largest number that JSON readers keep exactly.
        result.index.sequence=static_cast<unsigned long long>(wholeNumber(json,L"sequence",9007199254740991.0,L""));
        result.index.generatedAt=requiredText(json,L"generatedAt",20,L"");
        if(!update::parseUtcTime(result.index.generatedAt))return std::nullopt;
        result.revokedKeyIds=names(json,L"revokedKeyIds",16,L".",true,L"");
        const auto plugins=arrayOf(json,L"plugins",static_cast<uint32_t>(pluginRegistryLimit),L"");

        // An id that is listed twice names no one plugin, so every entry that has it is left out.
        const auto idOf=[](const IJsonValue& value)->std::wstring {
            if(value.ValueType()!=JsonValueType::Object)return {};
            const auto entry=value.GetObject();
            if(!entry.HasKey(L"id")||entry.GetNamedValue(L"id").ValueType()!=JsonValueType::String)return {};
            return std::wstring{entry.GetNamedString(L"id")};
        };
        std::map<std::wstring,size_t> listed;
        for(const auto& value:plugins)if(const auto id=idOf(value);!id.empty())++listed[id];
        const auto skip=[&](const wchar_t* reason){
            for(auto& skipped:result.index.skipped)if(skipped.reason==reason){++skipped.count;return;}
            result.index.skipped.push_back({reason,1});
        };
        for(const auto& value:plugins){
            try{
                if(value.ValueType()!=JsonValueType::Object)refuse(L"項目の形式が正しくありません");
                if(const auto id=idOf(value);!id.empty()&&listed[id]>1)refuse(L"同じ ID が複数あります");
                result.index.plugins.push_back(readPlugin(value.GetObject()));
            }catch(const Refused& refused){skip(refused.reason);}
            catch(const winrt::hresult_error&){skip(L"項目の形式が正しくありません");}
        }
        return result;
    }catch(const Refused&){return std::nullopt;}
    catch(const winrt::hresult_error&){return std::nullopt;}
}

// ---- Trust

// What failed and the code only: an address says what was asked for, and a path names the user.
void note(const RegistryEnvironment& environment,std::wstring_view what,DWORD error) {
    if(environment.report)environment.report(std::wstring(what)+L" (error "+std::to_wstring(error)+L")");
}
bool makeFolder(const RegistryEnvironment& environment,const fs::path& folder) {
    std::error_code error;
    fs::create_directories(folder,error);
    if(error)note(environment,L"Plugin registry folder not made",static_cast<DWORD>(error.value()));
    return !error;
}
struct Accepted {
    std::optional<RegistryIndex> index;
    std::wstring error;
    RegistryFailure failure{};
    bool older{}; // Refused only for being behind what the record names.
};
// The one way to an index: verified, read, not older than what was seen, and that recorded.
// keep saves the copy before the record names it; it is given the digest that the record names until then. A list
// that was read from the copy has none to save.
Accepted accept(const RegistryEnvironment& environment,std::string_view bytes,std::string_view signature,
    const std::function<bool(const std::wstring& recorded)>& keep={}) {
    const auto fail=[](const wchar_t* error,RegistryFailure failure=RegistryFailure::refused){
        return Accepted{std::nullopt,error,failure};
    };
    if(bytes.size()>pluginRegistryBytes)return fail(L"一覧が大きすぎるため使いません");
    const auto folder=folderOf(environment);
    const auto recordFile=folder/L"trust.state";
    auto record=update::loadTrustState(recordFile);
    if(!record)return fail(recordUnreadable,RegistryFailure::storage);
    const auto verification=update::verifyManifest(bytes,signature,environment.keys,record->revokedKeys);
    if(!verification.valid)return fail(L"一覧の署名を確認できないため使いません");
    auto parsed=parse(bytes);
    if(!parsed)return fail(L"一覧の形式が正しくないため使いません");
    const auto digest=update::sha256Hex(bytes);
    if(digest.empty())return fail(L"一覧を確かめられないため使いません");
    // The list has no channels: the first slot is its record.
    auto& seen=record->highest[0];
    const auto recorded=seen.sha256;
    bool revoked=false;
    // Revocations are taken before the number is looked at. A leaked key may have signed a list with a number
    // that no later list reaches, and the list that revokes that key has to get past it. For the same reason a
    // revocation that is new here drops what was seen: that may have come from the revoked key.
    for(const auto& id:parsed->revokedKeyIds){
        const auto key=std::find_if(environment.keys.begin(),environment.keys.end(),
            [&](const update::PublicKey& each){return each.id==id;});
        // Only an earlier key can be revoked, so that a leaked old one cannot revoke its successors.
        if(key==environment.keys.end()||key->generation>=verification.generation)continue;
        if(std::find(record->revokedKeys.begin(),record->revokedKeys.end(),id)!=record->revokedKeys.end())continue;
        record->revokedKeys.push_back(id);
        seen={};
        revoked=true;
    }
    // An older list sent again, or a second one under the number of an accepted one, is refused.
    if(parsed->index.sequence<seen.sequence||(parsed->index.sequence==seen.sequence&&digest!=seen.sha256))
        return Accepted{std::nullopt,L"確認済みより古い一覧のため使いません",RegistryFailure::refused,true};
    // A list that cannot be remembered is not used, or an older one would be taken after it.
    const auto remember=[&]{
        if(!makeFolder(environment,folder))return false;
        if(update::saveTrustState(recordFile,*record))return true;
        note(environment,L"Plugin registry record not saved",GetLastError());
        return false;
    };
    const auto unremembered=[&]{
        return fail(L"一覧の確認の記録を保存できないため、一覧を使いません",RegistryFailure::storage);
    };
    // A revocation holds whether or not the list can be kept.
    if(revoked&&!remember())return unremembered();
    // The copy first: a number recorded for a list that was not saved would rule out the copy that is left.
    if(keep&&!keep(recorded))return fail(L"一覧を保存できないため使いません",RegistryFailure::storage);
    if(parsed->index.sequence>seen.sequence){
        seen={parsed->index.sequence,digest};
        if(!remember())return unremembered();
    }
    return {std::move(parsed->index),{}};
}

// ---- The kept copy

// The list and its signature are one file, so that neither is put in place without the other: the length of the
// list on the first line, then the list, then the signature. There are two places, and a new copy goes to one
// that does not hold what the record names, so that the copy in use stays until the record names the next one.
constexpr const wchar_t* copyNames[]{L"index-a.signed",L"index-b.signed"};
struct Copy {
    std::string list,signature;
    std::wstring error; // Set when there is a file that cannot be used.
    RegistryFailure failure{};
};
std::optional<Copy> readCopy(const fs::path& path) {
    std::string bytes;
    const auto read=update::readFile(path,pluginRegistryBytes+signatureBytes+32,bytes);
    if(read==update::FileRead::missing)return std::nullopt;
    Copy copy;
    if(read!=update::FileRead::ok){
        copy.error=L"取得した一覧の控えを読めません";
        copy.failure=RegistryFailure::storage;
        return copy;
    }
    const auto end=bytes.find('\n');
    size_t length=0;
    if(end!=std::string::npos){
        const auto number=std::from_chars(bytes.data(),bytes.data()+end,length);
        if(number.ec==std::errc{}&&number.ptr==bytes.data()+end&&length<=bytes.size()-end-1){
            copy.list=bytes.substr(end+1,length);
            copy.signature=bytes.substr(end+1+length);
            return copy;
        }
    }
    copy.error=L"取得した一覧の控えが壊れています";
    copy.failure=RegistryFailure::refused;
    return copy;
}
bool holds(const std::optional<Copy>& copy,const std::wstring& digest) {
    return copy&&copy->error.empty()&&update::sha256Hex(copy->list)==digest;
}
struct Cached {
    std::optional<RegistryIndex> index;
    std::wstring etag;  // Only when it belongs to these bytes.
    std::wstring error; // Set when there is a copy that cannot be used.
    RegistryFailure failure{};
};
Cached readCache(const RegistryEnvironment& environment) {
    const auto folder=folderOf(environment);
    std::vector<Copy> copies;
    for(const auto name:copyNames)if(auto copy=readCopy(folder/name))copies.push_back(std::move(*copy));
    // What one copy revokes rules out the key that may have signed the other, whichever is looked at first:
    // both are taken in before either is chosen, and the record then ends at the one that is chosen.
    if(copies.size()>1)
        for(const auto& copy:copies)if(copy.error.empty())accept(environment,copy.list,copy.signature);
    Cached cached;
    const Copy* used=nullptr;
    bool broken=false;
    for(const auto& copy:copies){
        auto accepted=copy.error.empty()?accept(environment,copy.list,copy.signature):
            Accepted{std::nullopt,copy.error,copy.failure};
        if(!accepted.index){
            // The older of the two is refused as such on every read; that is not a fault.
            broken=broken||!copy.error.empty()||
                (accepted.failure==RegistryFailure::refused&&!accepted.older);
            if(cached.error.empty()){
                cached.error=std::move(accepted.error);
                cached.failure=accepted.failure;
            }
        }else if(!used||accepted.index->sequence>cached.index->sequence){
            cached.index=std::move(accepted.index);
            used=&copy;
        }
    }
    if(!used)return cached;
    if(broken&&environment.report)environment.report(L"Plugin registry cache copy not used");
    cached.error.clear();
    cached.failure={};
    // Two lines: the SHA-256 of the list, then the ETag it came with.
    if(const auto record=update::readSmallFile(folder/L"index.etag",4096)){
        const auto end=record->find('\n');
        if(end!=std::string::npos&&update::wide(record->substr(0,end))==update::sha256Hex(used->list))
            cached.etag=update::wide(record->substr(end+1));
    }
    return cached;
}
bool writeCopy(const RegistryEnvironment& environment,const std::wstring& recorded,const std::string& list,
    const std::string& signature) {
    const auto folder=folderOf(environment);
    if(!makeFolder(environment,folder))return false;
    const size_t place=holds(readCopy(folder/copyNames[0]),recorded)?1:0;
    if(atomicWrite(folder/copyNames[place],std::to_string(list.size())+'\n'+list+signature))return true;
    note(environment,L"Plugin registry cache not saved",GetLastError());
    return false;
}
// A failure here only means that the next start asks for the whole list again.
void writeEtag(const RegistryEnvironment& environment,const std::string& list,const std::wstring& etag) {
    const auto file=folderOf(environment)/L"index.etag";
    DeleteFileW(file.c_str());
    if(!etag.empty()&&!atomicWrite(file,update::utf8(update::sha256Hex(list))+'\n'+update::utf8(etag)))
        note(environment,L"Plugin registry ETag not saved",GetLastError());
}

RegistryFailure failureOf(update::HttpFailure failure) {
    using update::HttpFailure;
    switch(failure){
    case HttpFailure::cancelled: return RegistryFailure::cancelled;
    case HttpFailure::tls:
    case HttpFailure::redirect:
    case HttpFailure::tooLarge: return RegistryFailure::refused;
    case HttpFailure::sink: return RegistryFailure::storage;
    default: return RegistryFailure::network;
    }
}
struct Fetched {
    update::HttpResult result;
    std::string body;
    bool overdue{}; // Given up at our own limit.
};
// due: by the clock of the environment, when the whole refresh has to be over.
Fetched fetch(const RegistryEnvironment& environment,const wchar_t* url,size_t limit,const std::wstring& etag,
    ULONGLONG due) {
    Fetched fetched;
    if(environment.clock()>=due){
        fetched.result.failure=update::HttpFailure::timeout;
        fetched.overdue=true;
        return fetched;
    }
    bool late=false;
    // The limit is held here too, whatever the transport does with its own.
    fetched.result=environment.index->get({url,etag,limit},[&](const char* data,size_t size,unsigned long long){
        if(environment.clock()>=due){late=true;return false;} // A server that sends a little at a time.
        if(size>limit-fetched.body.size())return false;
        fetched.body.append(data,size);
        return true;
    },environment.cancel);
    if(fetched.result.failure==update::HttpFailure::sink)fetched.result.failure=update::HttpFailure::tooLarge;
    if(late){fetched.result.failure=update::HttpFailure::timeout;fetched.overdue=true;}
    if(cancelled(environment.cancel)){fetched.result.failure=update::HttpFailure::cancelled;fetched.overdue=false;}
    return fetched;
}
// Nothing usable came from the server, as opposed to something that cannot be trusted.
bool nothingCame(update::HttpFailure failure) {
    using update::HttpFailure;
    return failure==HttpFailure::offline||failure==HttpFailure::timeout||failure==HttpFailure::status||
        failure==HttpFailure::rateLimited||failure==HttpFailure::truncated;
}
struct RemoveUnlessKept {
    fs::path path;
    bool keep{};
    ~RemoveUnlessKept() { if(!keep)DeleteFileW(path.c_str()); }
};
// An event that a stop_token sets, as the transfers take one.
class StopEvent {
public:
    explicit StopEvent(const std::stop_token& stop):signal_(stop,Set{handle_.value}) {}
    HANDLE get() const { return handle_.value; }
private:
    struct Handle {
        HANDLE value=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        ~Handle() { if(value)CloseHandle(value); }
    };
    struct Set {
        HANDLE event;
        void operator()() const { SetEvent(event); }
    };
    Handle handle_; // Outlives the callback below.
    std::stop_callback<Set> signal_;
};
// Why a listed version cannot be used here, as far as the list tells; empty when it can.
std::wstring unusable(const RegistryVersion& version,const PluginHostInfo& host) {
    PluginManifest asks;
    asks.minHostVersion=version.minHostVersion;
    asks.needs=version.needs;
    if(auto unmet=pluginUnmetRequirement(asks,host);!unmet.empty())return unmet;
    // A plugin.json with a name this build does not know is refused when it is opened.
    const auto known=pluginContributions();
    for(const auto& place:version.contributes)
        if(std::find(known.begin(),known.end(),std::wstring_view(place))==known.end())
            return L"この版の Luardex が知らない表示先があります: "+place;
    return {};
}
// The transports and places of the application itself. Nothing else goes into what a gallery calls.
struct Product {
    update::WinHttpTransport index{pluginRegistryIndexHttp()},packages{pluginRegistryPackageHttp()};
    RegistryEnvironment environment;
    explicit Product(const fs::path& data) {
        environment.data=data;
        environment.index=&index;
        environment.packages=&packages;
    }
};
}

update::HttpOptions pluginRegistryIndexHttp() {
    update::HttpOptions options;
    options.hosts={L"tstyr.github.io"};
    return options;
}
update::HttpOptions pluginRegistryPackageHttp() {
    update::HttpOptions options;
    // Where GitHub serves release files from; not the API.
    options.hosts={L"github.com",L"objects.githubusercontent.com",L"release-assets.githubusercontent.com"};
    return options;
}

bool pluginRegistryHasKey(std::span<const update::PublicKey> keys) {
    return std::any_of(keys.begin(),keys.end(),[](const update::PublicKey& key){return !key.retired();});
}

RegistryLoad loadPluginRegistry(const RegistryEnvironment& environment) {
    RegistryLoad load;
    if(environment.keys.empty()){
        load.unavailable=true;
        load.error=notAvailable;
        load.failure=RegistryFailure::notPrepared;
        return load;
    }
    if(environment.data.empty()){
        load.error=L"データの保存先を使えません";
        load.failure=RegistryFailure::storage;
        return load;
    }
    auto cached=readCache(environment);
    load.index=std::move(cached.index);
    load.cached=load.index.has_value();
    load.error=std::move(cached.error);
    load.failure=cached.failure;
    if(!load.index&&load.error.empty()){
        load.error=L"取得した一覧はまだありません";
        load.failure=RegistryFailure::notPrepared;
    }
    return load;
}

RegistryLoad refreshPluginRegistry(const RegistryEnvironment& environment) {
    RegistryLoad load;
    if(environment.keys.empty()){
        // Nothing is asked for: no answer could be used.
        load.unavailable=true;
        load.error=notAvailable;
        load.failure=RegistryFailure::notPrepared;
        return load;
    }
    if(environment.data.empty()||!environment.index){
        load.error=L"データの保存先を使えません";
        load.failure=RegistryFailure::storage;
        return load;
    }
    if(cancelled(environment.cancel)){
        load.error=cancelledText;
        load.failure=RegistryFailure::cancelled;
        return load;
    }
    auto cached=readCache(environment);
    const ULONGLONG due=environment.clock()+environment.listMs;
    const auto kept=[&](const Fetched& fetched){
        auto result=fetched.result;
        if(result.failure==update::HttpFailure::none)result.failure=update::HttpFailure::status;
        load.error=fetched.overdue?overdueText:update::httpFailureText(result);
        load.failure=failureOf(result.failure);
        if(cached.index&&nothingCame(result.failure)){
            load.index=std::move(cached.index);
            load.cached=true;
        }
        return load;
    };
    const auto index=fetch(environment,pluginRegistryUrl,pluginRegistryBytes,cached.etag,due);
    // "Not modified" answers the ETag of a copy that verified a moment ago, and nothing else.
    if(index.result.notModified()&&!cached.etag.empty()){
        load.index=std::move(cached.index);
        return load;
    }
    // "Not published" is said only when nothing here speaks of a list: no copy, good or bad, and no record of one.
    // That is not a fault of the network.
    if(!cached.index&&index.result.failure==update::HttpFailure::status&&index.result.status==404){
        if(!cached.error.empty()){
            load.error=std::move(cached.error);
            load.failure=cached.failure;
            return load;
        }
        const auto record=update::loadTrustState(folderOf(environment)/L"trust.state");
        if(!record){
            load.error=recordUnreadable;
            load.failure=RegistryFailure::storage;
            return load;
        }
        if(!record->highest[0].sequence&&record->revokedKeys.empty()){
            load.error=notPublished;
            load.failure=RegistryFailure::notPrepared;
            return load;
        }
    }
    if(!index.result.ok())return kept(index);
    const auto signature=fetch(environment,pluginRegistrySignatureUrl,signatureBytes,{},due);
    if(!signature.result.ok())return kept(signature);
    auto accepted=accept(environment,index.body,signature.body,[&](const std::wstring& recorded){
        return writeCopy(environment,recorded,index.body,signature.body);
    });
    if(!accepted.index){
        load.error=std::move(accepted.error);
        load.failure=accepted.failure;
        // What cannot be saved leaves the copy that was in use. It is read again, as the record is now.
        if(accepted.failure==RegistryFailure::storage){
            load.index=readCache(environment).index;
            load.cached=load.index.has_value();
        }
        return load;
    }
    writeEtag(environment,index.body,index.result.etag);
    load.index=std::move(accepted.index);
    return load;
}

RegistryLoad refreshPluginRegistry(const RegistryEnvironment& environment,std::stop_token stop) {
    const StopEvent stopping(stop);
    if(!stopping.get()){
        RegistryLoad load;
        load.error=L"取得を始められません";
        load.failure=RegistryFailure::storage;
        return load;
    }
    auto asked=environment;
    asked.cancel=stopping.get();
    return refreshPluginRegistry(asked);
}

bool pluginRegistryPackageUrl(std::wstring_view url) {
    constexpr std::wstring_view prefix=L"https://github.com/";
    // Plain characters only, and no ".." anywhere.
    if(url.size()>512||!update::allowedPackageUrl(url,{std::wstring(prefix)}))return false;
    std::vector<std::wstring_view> parts;
    for(auto rest=url.substr(prefix.size());;){
        const auto slash=rest.find(L'/');
        parts.push_back(rest.substr(0,slash));
        if(slash==std::wstring_view::npos)break;
        rest.remove_prefix(slash+1);
    }
    return parts.size()==6&&parts[2]==L"releases"&&parts[3]==L"download"&&
        parts[0].find_first_of(L"._+")==std::wstring_view::npos&&parts[1].find(L'+')==std::wstring_view::npos&&
        std::none_of(parts.begin(),parts.end(),[](std::wstring_view part){return part.empty()||part==L".";});
}

bool pluginRegistryHomepageUrl(std::wstring_view url) {
    constexpr std::wstring_view scheme=L"https://";
    if(url.size()>200||!url.starts_with(scheme))return false;
    const auto rest=url.substr(scheme.size());
    const auto letter=[](wchar_t c){return (c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')||(c>=L'0'&&c<=L'9');};
    const auto slash=rest.find(L'/');
    const auto host=rest.substr(0,slash);
    // No user name and no port: either only serves to make one address look like another.
    if(host.empty()||!letter(host.front())||!letter(host.back())||
        !std::all_of(host.begin(),host.end(),[&](wchar_t c){return letter(c)||c==L'.'||c==L'-';}))return false;
    if(slash==std::wstring_view::npos)return true;
    const auto path=rest.substr(slash);
    return std::all_of(path.begin(),path.end(),[&](wchar_t c){
        return letter(c)||std::wstring_view(L"._~!$&'()*+,;=:@%/?#-").find(c)!=std::wstring_view::npos;
    });
}

RegistryDownload downloadRegistryPackage(const RegistryEnvironment& environment,const RegistryVersion& version) {
    const auto fail=[](std::wstring error,RegistryFailure failure=RegistryFailure::storage){
        return RegistryDownload{{},std::move(error),failure};
    };
    if(environment.keys.empty())return fail(notAvailable,RegistryFailure::notPrepared);
    if(environment.data.empty()||!environment.packages)return fail(L"データの保存先を使えません");
    if(!pluginRegistryPackageUrl(version.packageUrl)||!update::lowerHexDigest(version.sha256)||!version.size||
        version.size>update::packageBytesLimit||
        !update::allowedRequestUrl(version.packageUrl,pluginRegistryPackageHttp()))
        return fail(L"一覧の項目が正しくないため、取得しません",RegistryFailure::refused);
    if(cancelled(environment.cancel))return fail(cancelledText,RegistryFailure::cancelled);
    const auto folder=folderOf(environment)/L"downloads";
    if(!makeFolder(environment,folder))return fail(L"ダウンロード先を用意できません");
    std::error_code ignored;
    for(fs::directory_iterator at(folder,ignored),end;!ignored&&at!=end;at.increment(ignored)){
        const auto extension=at->path().extension();
        if(extension==L".part"||extension==pluginPackageExtension)DeleteFileW(at->path().c_str());
    }
    // Named after the digest: nothing from the list or the server decides where it goes.
    RemoveUnlessKept partial{folder/(version.sha256+L".part")};
    const HANDLE file=CreateFileW(partial.path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE){
        note(environment,L"Plugin registry download not made",GetLastError());
        return fail(L"ダウンロード先にファイルを作れません");
    }
    unsigned long long received=0;
    bool larger=false,late=false;
    const ULONGLONG due=environment.clock()+environment.packageMs;
    update::HttpResult result;
    try{
        // Written as it arrives, so the package is never held in memory.
        result=environment.packages->get({version.packageUrl,{},version.size},
            [&](const char* data,size_t size,unsigned long long){
                if(environment.clock()>=due){late=true;return false;}
                if(size>version.size-received){larger=true;return false;}
                DWORD written{};
                if(!WriteFile(file,data,static_cast<DWORD>(size),&written,nullptr)||written!=size)return false;
                received+=size;
                return true;
            },environment.cancel);
    }catch(...){
        CloseHandle(file);
        throw;
    }
    const bool flushed=FlushFileBuffers(file)!=FALSE;
    CloseHandle(file);
    if(cancelled(environment.cancel)||result.failure==update::HttpFailure::cancelled)
        return fail(cancelledText,RegistryFailure::cancelled);
    if(larger||result.failure==update::HttpFailure::tooLarge)
        return fail(L"パッケージが一覧の大きさを超えたため中止しました",RegistryFailure::refused);
    if(late)return fail(overdueText,RegistryFailure::network);
    if(!result.ok()){
        if(result.failure==update::HttpFailure::none)result.failure=update::HttpFailure::status;
        return fail(update::httpFailureText(result),failureOf(result.failure));
    }
    if(!flushed)return fail(L"ダウンロードを保存できません");
    if(received!=version.size)
        return fail(L"パッケージの大きさが一覧と違うため使いません",RegistryFailure::refused);
    if(update::sha256File(partial.path)!=version.sha256)
        return fail(L"パッケージの SHA-256 が一覧と違うため使いません",RegistryFailure::refused);
    const auto target=folder/(version.sha256+pluginPackageExtension);
    if(!MoveFileExW(partial.path.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING))
        return fail(L"ダウンロードを保存できません");
    partial.keep=true;
    return {target,{}};
}

std::wstring registryPackageMismatch(const PluginPackage& package,const RegistryPlugin& plugin,
    const RegistryVersion& version) {
    const auto same=[](std::vector<std::wstring> left,std::vector<std::wstring> right){
        std::sort(left.begin(),left.end());
        std::sort(right.begin(),right.end());
        return left==right;
    };
    if(package.manifest.id!=plugin.id)return L"パッケージの ID が一覧と違います";
    // The name the user chose it by, and the one the confirmation shows. The listed one is printable().
    if(package.manifest.name!=plugin.name)return L"パッケージの名前が一覧と違います";
    if(package.manifest.version!=version.version)return L"パッケージの版が一覧と違います";
    // Of the bytes that were unpacked: a file changed after it was checked shows here.
    if(package.sha256!=version.sha256)return L"パッケージの内容が一覧と違います";
    // The user chose it by what the list says it may receive and where it shows.
    if(!same(package.manifest.permissions,version.permissions))return L"パッケージの権限が一覧と違います";
    if(!same(package.manifest.contributes,version.contributes))return L"パッケージの表示先が一覧と違います";
    // The other words of the package that the confirmation shows, held to the rule of the list.
    for(const auto& action:package.manifest.quickActions)
        if(!printable(action.label))return L"パッケージの操作の名前に、使えない記号があります";
    return {};
}

RegistryPackage getRegistryPackage(const RegistryEnvironment& environment,std::wstring_view id,
    std::wstring_view version,const fs::path& plugins,const fs::path& staging,const PluginHostInfo& host,
    std::stop_token stop) {
    const auto fail=[](std::wstring error,RegistryFailure failure){
        return RegistryPackage{std::nullopt,failure,std::move(error)};
    };
    const StopEvent stopping(stop);
    if(!stopping.get())return fail(L"取得を始められません",RegistryFailure::storage);
    if(stop.stop_requested())return fail(cancelledText,RegistryFailure::cancelled);
    auto asked=environment;
    asked.cancel=stopping.get();
    const auto load=loadPluginRegistry(asked);
    if(!load.index)return fail(load.error,load.failure);
    const auto plugin=std::find_if(load.index->plugins.begin(),load.index->plugins.end(),
        [&](const RegistryPlugin& each){return each.id==id;});
    const RegistryVersion* listed=nullptr;
    if(plugin!=load.index->plugins.end())
        for(const auto& each:plugin->versions)if(each.version==version)listed=&each;
    if(!listed)return fail(L"一覧にありません。一覧を取得し直してください",RegistryFailure::notListed);
    // Asked before anything is fetched that could not be used.
    if(auto why=unusable(*listed,host);!why.empty())return fail(std::move(why),RegistryFailure::incompatible);
    const auto download=downloadRegistryPackage(asked,*listed);
    if(download.file.empty())return fail(download.error,download.failure);
    const RemoveUnlessKept fetched{download.file}; // The opened copy is what is installed.
    std::wstring error;
    PluginOpenFailure why{};
    auto package=openPluginPackage(download.file,plugins,staging,error,host,stop,&why);
    if(environment.fault)environment.fault("opened");
    if(stop.stop_requested()){
        if(package)discardPluginPackage(*package);
        return fail(cancelledText,RegistryFailure::cancelled);
    }
    if(!package)
        return fail(std::move(error),why==PluginOpenFailure::unsupported?RegistryFailure::incompatible:
            why==PluginOpenFailure::storage?RegistryFailure::storage:RegistryFailure::unreadable);
    if(auto mismatch=registryPackageMismatch(*package,*plugin,*listed);!mismatch.empty()){
        discardPluginPackage(*package);
        return fail(std::move(mismatch),RegistryFailure::refused);
    }
    return {std::move(package),RegistryFailure::none,{}};
}

RegistryLoad keptPluginList(const fs::path& data) {
    const Product product(data);
    return loadPluginRegistry(product.environment);
}

RegistryLoad fetchPluginList(const fs::path& data,std::stop_token stop) {
    const Product product(data);
    return refreshPluginRegistry(product.environment,stop);
}

RegistryPackage fetchListedPlugin(const fs::path& data,std::wstring_view id,std::wstring_view version,
    const fs::path& plugins,std::stop_token stop) {
    const Product product(data);
    // Beside the plugin folder, as for a package that the user picks.
    return getRegistryPackage(product.environment,id,version,plugins,data/L"plugin-staging",luardexPluginHost(),
        stop);
}

std::span<const std::wstring_view> pluginRegistryCategories() {
    static constexpr std::wstring_view categories[]{
        L"productivity",L"system",L"media",L"search",L"information",L"developer",L"fun"};
    return categories;
}

std::vector<const RegistryPlugin*> searchPluginRegistry(const RegistryIndex& index,std::wstring_view text,
    std::wstring_view category) {
    std::vector<std::wstring_view> words;
    for(size_t at=0;at<text.size();){
        const auto end=std::min(text.find_first_of(L" \t\x3000",at),text.size());
        if(end>at)words.push_back(text.substr(at,end-at));
        at=end+1;
    }
    const auto has=[](const std::wstring& field,std::wstring_view word){
        return FindStringOrdinal(FIND_FROMSTART,field.c_str(),static_cast<int>(field.size()),word.data(),
            static_cast<int>(word.size()),TRUE)>=0;
    };
    std::vector<const RegistryPlugin*> result;
    for(const auto& plugin:index.plugins){
        if(!category.empty()&&plugin.category!=category)continue;
        const bool all=std::all_of(words.begin(),words.end(),[&](std::wstring_view word){
            return has(plugin.name,word)||has(plugin.author,word)||has(plugin.summary,word)||has(plugin.id,word)||
                std::any_of(plugin.tags.begin(),plugin.tags.end(),[&](const std::wstring& tag){return has(tag,word);});
        });
        if(all)result.push_back(&plugin);
    }
    if(!words.empty()){
        // The words that were typed, one plain space between them.
        std::wstring typed;
        for(const auto word:words){
            if(!typed.empty())typed+=L' ';
            typed+=word;
        }
        const auto priority=[&](const RegistryPlugin* plugin){
            const auto& name=plugin->name;
            const int length=static_cast<int>(typed.size());
            if(CompareStringOrdinal(name.c_str(),static_cast<int>(name.size()),typed.data(),length,TRUE)==CSTR_EQUAL)
                return 0;
            return FindStringOrdinal(FIND_STARTSWITH,name.c_str(),static_cast<int>(name.size()),typed.data(),length,
                TRUE)==0?1:2;
        };
        std::stable_sort(result.begin(),result.end(),
            [&](const RegistryPlugin* a,const RegistryPlugin* b){return priority(a)<priority(b);});
    }
    return result;
}

RegistryStatus registryPluginStatus(const RegistryPlugin& plugin,std::wstring_view installed,
    const PluginHostInfo& host) {
    RegistryStatus status;
    const RegistryVersion* usable=nullptr;
    for(const auto& version:plugin.versions){
        const auto why=unusable(version,host);
        if(why.empty()){usable=&version;break;}
        if(status.reason.empty())status.reason=why;
    }
    if(installed.empty()){
        status.availability=usable?RegistryAvailability::notInstalled:RegistryAvailability::unsupported;
        status.version=usable;
        return status;
    }
    const auto have=numbers(installed,3,3);
    // Nothing is offered over a version that cannot be compared.
    if(!have){
        status.availability=RegistryAvailability::unknown;
        return status;
    }
    status.installedNewer=!plugin.versions.empty()&&*have>*numbers(plugin.versions.front().version,3,3);
    const auto newer=[&](const RegistryVersion& version){return *numbers(version.version,3,3)>*have;};
    if(usable&&newer(*usable)){
        status.availability=RegistryAvailability::updateAvailable;
        status.version=usable;
    }else if(!usable&&!plugin.versions.empty()&&newer(plugin.versions.front())){
        status.availability=RegistryAvailability::unsupported;
    }else status.availability=RegistryAvailability::current;
    return status;
}
}
