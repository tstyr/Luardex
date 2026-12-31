// The list of published plugins: signatures, replay, the form and its limits, the kept copy, package downloads
// and the questions asked of it. Nothing goes to the network: a stand-in transport answers, and redirects are
// followed by the real one against a server on the loopback address. Signing keys are made at run time.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "update/test_support.h"
#include "plugins/plugin_registry.h"
#include <winrt/base.h>
#include <atomic>
#include <fstream>
#include <map>
#include <thread>

using namespace dx;
using test::SigningKey;
using test::signatureFile;
namespace fs = std::filesystem;
using update::HttpFailure;

namespace {
const std::wstring indexUrl = pluginRegistryUrl, signatureUrl = pluginRegistrySignatureUrl;

std::string slurp(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}
void spill(const fs::path& path, const std::string& bytes) {
    std::ofstream(path, std::ios::binary) << bytes;
}
// A kept copy as the reader stores it, put there by hand in place of whatever is there.
void plant(const fs::path& folder, const std::string& list, const std::string& signature) {
    fs::remove(folder / L"index-a.signed");
    fs::remove(folder / L"index-b.signed");
    spill(folder / L"index-a.signed", std::to_string(list.size()) + "\n" + list + signature);
}
size_t filesIn(const fs::path& folder) {
    size_t count = 0;
    std::error_code error;
    for (fs::directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) ++count;
    return count;
}

// Answers from a table. It keeps no limit of its own, so that the limits of the reader are what is tested.
class Server : public update::Transport {
public:
    struct Reply {
        std::string body;
        int status{200};
        HttpFailure failure{HttpFailure::none};
        std::wstring etag;
    };
    std::map<std::wstring, Reply> replies;
    std::vector<update::HttpRequest> requests;
    bool offline{};
    size_t chunk{64 * 1024};
    HANDLE cancelAfterFirst{}; // Set once the first piece has been handed over.
    std::function<void()> afterPiece;

    update::HttpResult get(const update::HttpRequest& request, const update::HttpSink& sink, HANDLE cancel) override {
        requests.push_back(request);
        update::HttpResult result;
        if (offline) return result;
        const auto found = replies.find(request.url);
        result.failure = HttpFailure::none;
        if (found == replies.end()) {
            result.failure = HttpFailure::status;
            result.status = 404;
            return result;
        }
        const Reply& reply = found->second;
        result.etag = reply.etag;
        if (reply.failure != HttpFailure::none) { result.failure = reply.failure; return result; }
        if (reply.status == 200 && !reply.etag.empty() && request.etag == reply.etag) {
            result.status = 304;
            return result;
        }
        result.status = reply.status;
        if (reply.status != 200) { result.failure = HttpFailure::status; return result; }
        for (size_t at = 0; at < reply.body.size(); at += chunk) {
            if (cancel && WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) {
                result.failure = HttpFailure::cancelled;
                return result;
            }
            if (!sink(reply.body.data() + at, std::min(chunk, reply.body.size() - at), reply.body.size())) {
                result.failure = HttpFailure::sink;
                return result;
            }
            if (cancelAfterFirst) SetEvent(cancelAfterFirst);
            if (afterPiece) afterPiece();
        }
        return result;
    }
    void publish(const std::string& index, const std::string& signature, const std::wstring& etag = L"") {
        replies[indexUrl] = {index, 200, HttpFailure::none, etag};
        replies[signatureUrl] = {signature};
    }
};

struct Keys {
    SigningKey previous{L"previous", 1}, current{L"current", 2}, stranger{L"current", 2};
    std::vector<update::PublicKey> trusted{previous.publicKey(), current.publicKey()};
};

// The fields of an entry, each as the JSON text to put there, so that a case can spoil any one.
struct Entry {
    std::string id{"\"io.github.example.one\""}, name{"\"One\""}, author{"\"Author\""}, summary{"\"A summary\""},
        description{"\"A description\""}, category{"\"system\""}, tags{"[\"alpha\",\"beta\"]"},
        homepage{"\"https://example.com/one\""}, license{"\"MIT\""}, version{"\"1.0.0\""},
        minHostVersion, needs, permissions{"[]"}, contributes{"[\"topbar\"]"},
        packageUrl{"\"https://github.com/example/one/releases/download/v1/one.luardex-plugin\""}, size{"10"},
        sha256{'"' + std::string(64, 'a') + '"'}, publishedAt{"\"2026-01-01T00:00:00Z\""}, older, extra;
    static std::string object(std::initializer_list<std::pair<const char*, const std::string*>> members,
        const std::string& more = {}) {
        std::string result = "{";
        for (const auto& [name, value] : members) {
            if (value->empty()) continue;
            if (result.size() > 1) result += ",";
            result += std::string("\"") + name + "\":" + *value;
        }
        return result + more + "}";
    }
    std::string json() const {
        std::string versions = "[" + object({{"version", &version}, {"minHostVersion", &minHostVersion},
            {"requires", &needs}, {"permissions", &permissions}, {"contributes", &contributes},
            {"packageUrl", &packageUrl}, {"size", &size}, {"sha256", &sha256}, {"publishedAt", &publishedAt}}) +
            older + "]";
        return object({{"id", &id}, {"name", &name}, {"author", &author}, {"summary", &summary},
            {"description", &description}, {"category", &category}, {"tags", &tags}, {"homepage", &homepage},
            {"license", &license}, {"versions", &versions}}, extra);
    }
};
std::string indexOf(unsigned long long sequence, const std::vector<std::string>& entries,
    const std::string& more = {}) {
    std::string result = "{\"registryVersion\":1,\"sequence\":" + std::to_string(sequence) +
        ",\"generatedAt\":\"2026-04-01T00:00:00Z\"" + more + ",\"plugins\":[";
    for (size_t i = 0; i < entries.size(); ++i) result += (i ? "," : "") + entries[i];
    return result + "]}";
}

// What the reader noted. The application writes it to its log; the test must not write to the user's.
std::vector<std::wstring> reports;
void report(std::wstring_view what) { reports.emplace_back(what); }

struct Profile {
    fs::path data;
    Server server;
    RegistryEnvironment environment;
    Profile(const fs::path& root, const char* name, const Keys& keys) : data(test::freshDirectory(root, name)) {
        environment.data = data;
        environment.keys = keys.trusted;
        environment.index = &server;
        environment.packages = &server;
        environment.report = &report;
    }
    fs::path folder() const { return data / L"plugin-registry"; }
    RegistryLoad take(const std::string& index, const SigningKey& key) {
        server.publish(index, signatureFile(index, {&key}));
        return refreshPluginRegistry(environment);
    }
};

void noKeys(const fs::path& root, const Keys& keys) {
    // No production key is compiled in yet, so a build from this source uses no list and asks for none.
    CHECK(pluginRegistryKeys().empty());
    Profile profile(root, "no-keys", keys);
    profile.environment.keys = pluginRegistryKeys();
    const auto index = indexOf(1, {Entry{}.json()});
    profile.server.publish(index, signatureFile(index, {&keys.current}));
    for (const auto& load : {refreshPluginRegistry(profile.environment), loadPluginRegistry(profile.environment)}) {
        CHECK(load.unavailable && !load.index && load.failure == RegistryFailure::notPrepared);
        CHECK(load.error.starts_with(L"一覧はまだ用意されていません"));
    }
    RegistryVersion version;
    version.packageUrl = L"https://github.com/example/one/releases/download/v1/one.luardex-plugin";
    version.sha256 = std::wstring(64, L'a');
    version.size = 1;
    const auto download = downloadRegistryPackage(profile.environment, version);
    CHECK(download.file.empty() && !download.error.empty() && download.failure == RegistryFailure::notPrepared);
    const auto fetched = getRegistryPackage(profile.environment, L"io.github.example.one", L"1.0.0",
        profile.data / L"plugins", profile.data / L"plugin-staging");
    CHECK(!fetched.package && fetched.failure == RegistryFailure::notPrepared);
    CHECK(profile.server.requests.empty());

    // What a gallery calls has nothing to set but where the data is. Only tried while it cannot go out.
    if (!pluginRegistryKeys().empty()) return;
    const auto data = test::freshDirectory(root, "product");
    const auto load = fetchPluginList(data);
    CHECK(load.unavailable && load.failure == RegistryFailure::notPrepared && !load.index);
    const auto listedOne = fetchListedPlugin(data, L"io.github.example.one", L"1.0.0", data / L"plugins");
    CHECK(!listedOne.package && listedOne.failure == RegistryFailure::notPrepared);
    CHECK(filesIn(data) == 0);
}

// What Build-Registry.ps1 writes from tests/registry/valid is read whole.
void fromTheScript(const fs::path& root, const fs::path& source, const Keys& keys) {
    Profile profile(root, "script", keys);
    const auto index = slurp(source / L"tests/registry/expected-index.json");
    CHECK(!index.empty());
    const auto load = profile.take(index, keys.current);
    CHECK(load.index && load.error.empty() && !load.cached);
    if (!load.index) return;
    CHECK(load.index->sequence == 100 && load.index->generatedAt == L"2026-04-01T00:00:00Z");
    CHECK(load.index->skipped.empty() && load.index->plugins.size() == 2);
    if (load.index->plugins.size() != 2) return;
    const auto& clock = load.index->plugins[0];
    CHECK(clock.id == L"io.github.example.clock" && clock.name == L"合成の時計");
    CHECK(clock.description.find(L"\"引用符\" と \\ 記号") != std::wstring::npos);
    CHECK(clock.tags.size() == 2 && clock.homepage == L"https://example.com/clock");
    CHECK(clock.versions.size() == 2 && clock.versions[0].version == L"1.10.0");
    CHECK(clock.versions[0].needs.size() == 2 && clock.versions[0].size == 12345);
    CHECK(clock.versions[1].permissions.empty() && clock.versions[1].minHostVersion.empty());
    CHECK(load.index->plugins[1].homepage.empty() && load.index->plugins[1].tags.empty());
}

void signatures(const fs::path& root, const Keys& keys) {
    Profile profile(root, "signatures", keys);
    const auto good = indexOf(10, {Entry{}.json()});
    CHECK(profile.take(good, keys.current).index.has_value());

    const auto newer = indexOf(11, {Entry{}.json()});
    const auto signature = signatureFile(newer, {&keys.current});
    auto tampered = newer;
    tampered[tampered.find("One")] = 'B';
    Entry named;
    named.name = "\"Another\"";
    // Refused lists, each with a cache that could have stood in: nothing is given, and nothing is replaced.
    const std::pair<std::string, std::string> refused[] = {
        {tampered, signature},
        {newer + " ", signature},
        {newer, signatureFile(newer, {&keys.stranger})},
        {newer, signatureFile(good, {&keys.current})},
        {indexOf(12, {named.json()}), signature},
        {newer, ""},
        {newer, "{}"},
        {newer, "{\"signatures\":[]}"},
        {newer, "{\"signatures\":[{\"keyId\":\"current\",\"algorithm\":\"none\",\"signature\":\"\"}]}"},
        // The signature is looked at first: what is not signed is not read at all.
        {"{\"registryVersion\":", signature},
        {"not a list", signatureFile("not a list", {&keys.stranger})},
    };
    for (const auto& [index, file] : refused) {
        profile.server.publish(index, file);
        const auto load = refreshPluginRegistry(profile.environment);
        CHECK(!load.index && load.error.find(L"署名") != std::wstring::npos);
    }
    // No signature file at all: the new list is not used, and the kept one is given with the reason.
    profile.server.publish(newer, signature);
    profile.server.replies.erase(signatureUrl);
    auto load = refreshPluginRegistry(profile.environment);
    CHECK(load.index && load.cached && load.index->sequence == 10 && load.error.find(L"404") != std::wstring::npos);
    Profile fresh(root, "unsigned", keys);
    fresh.server.replies[indexUrl] = {newer};
    load = refreshPluginRegistry(fresh.environment);
    CHECK(!load.index && !load.error.empty());
    CHECK(!loadPluginRegistry(fresh.environment).index);
    // The record did not move for any of them.
    load = loadPluginRegistry(profile.environment);
    CHECK(load.index && load.index->sequence == 10);
}

void replayAndRevocation(const fs::path& root, const Keys& keys) {
    Profile profile(root, "replay", keys);
    const auto first = indexOf(100, {Entry{}.json()});
    CHECK(profile.take(first, keys.current).index.has_value());
    CHECK(profile.take(first, keys.current).index.has_value()); // The same list again is not a replay.
    auto load = profile.take(indexOf(99, {Entry{}.json()}), keys.current);
    CHECK(!load.index && load.error.find(L"古い") != std::wstring::npos);
    Entry other;
    other.name = "\"Forked\"";
    load = profile.take(indexOf(100, {other.json()}), keys.current);
    CHECK(!load.index && load.error.find(L"古い") != std::wstring::npos);
    CHECK(loadPluginRegistry(profile.environment).index.has_value());

    // The record outlasts the kept copy.
    CHECK(fs::remove(profile.folder() / L"index-a.signed"));
    fs::remove(profile.folder() / L"index-b.signed");
    CHECK(!loadPluginRegistry(profile.environment).index);
    CHECK(!profile.take(indexOf(99, {Entry{}.json()}), keys.current).index);

    // An older kept copy put back by hand is not used either.
    const auto older = slurp(profile.folder() / L"trust.state");
    CHECK(profile.take(indexOf(101, {Entry{}.json()}), keys.current).index.has_value());
    plant(profile.folder(), first, signatureFile(first, {&keys.current}));
    load = loadPluginRegistry(profile.environment);
    CHECK(!load.index && load.error.find(L"古い") != std::wstring::npos);
    CHECK(older != slurp(profile.folder() / L"trust.state"));

    // A record that is damaged is not forgotten: nothing is used.
    spill(profile.folder() / L"trust.state", "luardex-update-trust 1\nseen 0 101");
    load = profile.take(indexOf(500, {Entry{}.json()}), keys.current);
    CHECK(!load.index && load.error.find(L"記録") != std::wstring::npos);

    // A list that cannot be remembered is not used.
    Profile blocked(root, "blocked", keys);
    spill(blocked.data / L"file", "x");
    blocked.environment.data = blocked.data / L"file";
    load = blocked.take(first, keys.current);
    CHECK(!load.index && load.failure == RegistryFailure::storage && load.error.find(L"保存できない") != std::wstring::npos);

    // The current key revokes the previous one, and neither itself nor a key that is not known.
    Profile revoking(root, "revoke", keys);
    CHECK(revoking.take(indexOf(1, {Entry{}.json()}), keys.previous).index.has_value());
    CHECK(revoking.take(indexOf(2, {Entry{}.json()}, ",\"revokedKeyIds\":[\"previous\",\"current\",\"unknown\"]"),
        keys.current).index.has_value());
    load = revoking.take(indexOf(3, {Entry{}.json()}), keys.previous);
    CHECK(!load.index && load.error.find(L"署名") != std::wstring::npos);
    CHECK(revoking.take(indexOf(4, {Entry{}.json()}), keys.current).index.has_value());
    CHECK(slurp(revoking.folder() / L"trust.state").find("revoked current") == std::string::npos);
    // The old key cannot revoke the newer one.
    Profile reverse(root, "reverse", keys);
    CHECK(reverse.take(indexOf(1, {Entry{}.json()}, ",\"revokedKeyIds\":[\"current\"]"),
        keys.previous).index.has_value());
    CHECK(reverse.take(indexOf(2, {Entry{}.json()}), keys.current).index.has_value());
}

// A leaked key can sign a list whose number no later list reaches. The list that revokes it still gets in.
void revocationAfterALeak(const fs::path& root, const Keys& keys) {
    constexpr unsigned long long most = 9007199254740991ull;
    const std::string revoke = ",\"revokedKeyIds\":[\"previous\"]";
    const auto older = [](const RegistryLoad& load) {
        return !load.index && load.error.find(L"古い") != std::wstring::npos;
    };
    Profile profile(root, "leaked", keys);
    CHECK(profile.take(indexOf(most, {Entry{}.json()}), keys.previous).index.has_value());
    auto load = profile.take(indexOf(5, {Entry{}.json()}, revoke), keys.current);
    CHECK(load.index && load.index->sequence == 5 && load.error.empty());
    CHECK(loadPluginRegistry(profile.environment).index.has_value());
    load = profile.take(indexOf(most, {Entry{}.json()}), keys.previous);
    CHECK(!load.index && load.error.find(L"署名") != std::wstring::npos);
    // The revocation is known now, so it does not open the door to older lists again.
    CHECK(older(profile.take(indexOf(4, {Entry{}.json()}, revoke), keys.current)));
    CHECK(profile.take(indexOf(5, {Entry{}.json()}, revoke), keys.current).index.has_value());
    CHECK(profile.take(indexOf(6, {Entry{}.json()}, revoke), keys.current).index.has_value());
    CHECK(older(profile.take(indexOf(5, {Entry{}.json()}, revoke), keys.current)));

    // Without a revocation the newer key is held to the number too.
    Profile plain(root, "leaked-plain", keys);
    CHECK(plain.take(indexOf(most, {Entry{}.json()}), keys.previous).index.has_value());
    CHECK(older(plain.take(indexOf(5, {Entry{}.json()}), keys.current)));
    CHECK(older(plain.take(indexOf(5, {Entry{}.json()}, ",\"revokedKeyIds\":[\"unknown\",\"current\"]"),
        keys.current)));

    // The earlier key cannot revoke the newer one, nor forget a number that way.
    Profile earlier(root, "leaked-earlier", keys);
    CHECK(earlier.take(indexOf(100, {Entry{}.json()}), keys.current).index.has_value());
    CHECK(older(earlier.take(indexOf(50, {Entry{}.json()}, ",\"revokedKeyIds\":[\"current\"]"), keys.previous)));
    CHECK(older(earlier.take(indexOf(50, {Entry{}.json()}, revoke), keys.previous)));
    CHECK(slurp(earlier.folder() / L"trust.state").find("revoked") == std::string::npos);
    CHECK(earlier.take(indexOf(101, {Entry{}.json()}), keys.current).index.has_value());
}

RegistryVersion listed(const std::string& bytes);
// What cannot be saved is noted, with no address and no path in the note.
void unsaved(const fs::path& root, const Keys& keys) {
    const auto index = indexOf(1, {Entry{}.json()});
    const auto noted = [](const wchar_t* what) {
        bool found = false;
        for (const auto& line : reports) {
            CHECK(line.find(L"://") == std::wstring::npos && line.find(L'\\') == std::wstring::npos &&
                line.find(L'/') == std::wstring::npos);
            found = found || line.starts_with(what);
        }
        reports.clear();
        return found;
    };
    reports.clear();
    // A file where the folder should be: the record cannot be kept, so the list is not used.
    Profile blocked(root, "blocked", keys);
    spill(blocked.folder(), "x");
    auto load = blocked.take(index, keys.current);
    CHECK(!load.index && load.error.find(L"保存できない") != std::wstring::npos);
    CHECK(noted(L"Plugin registry "));

    Profile etag(root, "no-etag", keys);
    fs::create_directories(etag.folder() / L"index.etag" / L"in-the-way");
    etag.server.publish(index, signatureFile(index, {&keys.current}), L"\"v1\"");
    CHECK(refreshPluginRegistry(etag.environment).index.has_value());
    CHECK(noted(L"Plugin registry ETag not saved (error "));

    // A list that cannot be saved is not used, and its number is not recorded.
    Profile cache(root, "no-cache", keys);
    fs::create_directories(cache.folder() / L"index-a.signed" / L"in-the-way");
    load = cache.take(index, keys.current);
    CHECK(!load.index && load.failure == RegistryFailure::storage);
    CHECK(load.error.find(L"保存できない") != std::wstring::npos);
    CHECK(!fs::exists(cache.folder() / L"trust.state"));
    CHECK(noted(L"Plugin registry cache not saved (error "));

    // A revocation is kept even when the list that brings it cannot be.
    Profile revoking(root, "unsaved-revocation", keys);
    CHECK(revoking.take(index, keys.previous).index.has_value());
    fs::create_directories(revoking.folder() / L"index-b.signed" / L"in-the-way");
    load = revoking.take(indexOf(2, {Entry{}.json()}, ",\"revokedKeyIds\":[\"previous\"]"), keys.current);
    CHECK(!load.index && load.failure == RegistryFailure::storage);
    CHECK(slurp(revoking.folder() / L"trust.state").find("revoked previous") != std::string::npos);
    reports.clear();

    Profile downloads(root, "no-downloads", keys);
    fs::create_directories(downloads.folder());
    spill(downloads.folder() / L"downloads", "x");
    const auto version = listed("the package");
    downloads.server.replies[version.packageUrl] = {"the package"};
    CHECK(downloadRegistryPackage(downloads.environment, version).file.empty());
    CHECK(noted(L"Plugin registry "));
}

void brokenLists(const fs::path& root, const Keys& keys) {
    Profile profile(root, "broken", keys);
    const std::string head = "{\"registryVersion\":1,\"sequence\":5,\"generatedAt\":\"2026-04-01T00:00:00Z\",";
    std::vector<std::string> broken{
        "", "{", "[]", "null", "not json", head + "\"plugins\":[]", head + "\"plugins\":{}}",
        head + "\"other\":[]}", head + "\"plugins\":[],\"revokedKeyIds\":[1]}",
        "{\"registryVersion\":2,\"sequence\":5,\"generatedAt\":\"2026-04-01T00:00:00Z\",\"plugins\":[]}",
        "{\"sequence\":5,\"generatedAt\":\"2026-04-01T00:00:00Z\",\"plugins\":[]}",
        "{\"registryVersion\":1,\"sequence\":0,\"generatedAt\":\"2026-04-01T00:00:00Z\",\"plugins\":[]}",
        "{\"registryVersion\":1,\"sequence\":1.5,\"generatedAt\":\"2026-04-01T00:00:00Z\",\"plugins\":[]}",
        "{\"registryVersion\":1,\"sequence\":\"5\",\"generatedAt\":\"2026-04-01T00:00:00Z\",\"plugins\":[]}",
        "{\"registryVersion\":1,\"sequence\":5,\"generatedAt\":\"today\",\"plugins\":[]}",
        head + "\"plugins\":[],\"x\":" + std::string(20000, '[') + std::string(20000, ']') + "}",
        head + "\"plugins\":[],\"x\":\"\xff\"}",
    };
    broken.push_back(indexOf(5, std::vector<std::string>(pluginRegistryLimit + 1, "{}")));
    for (const auto& index : broken) {
        const auto load = profile.take(index, keys.current);
        CHECK(!load.index && !load.error.empty());
    }
    // Signed and well formed, and one byte over the limit.
    auto large = indexOf(5, {Entry{}.json()});
    large += std::string(pluginRegistryBytes + 1 - large.size(), ' ');
    auto load = profile.take(large, keys.current);
    CHECK(!load.index && load.error.find(L"大きすぎ") != std::wstring::npos);
    CHECK(!fs::exists(profile.folder() / L"index-a.signed") && !fs::exists(profile.folder() / L"index-b.signed"));
    // None of them moved the record.
    CHECK(profile.take(indexOf(1, {}), keys.current).index.has_value());
    CHECK(profile.take(indexOf(2, std::vector<std::string>(pluginRegistryLimit, "{}")), keys.current).index.has_value());
    // A signature file over its limit is not taken.
    const auto index = indexOf(9, {});
    profile.server.publish(index, signatureFile(index, {&keys.current}) + std::string(9000, ' '));
    load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && load.error.find(L"大きすぎ") != std::wstring::npos);
}

void badEntries(const fs::path& root, const Keys& keys) {
    Profile profile(root, "entries", keys);
    std::vector<std::string> entries;
    int count = 0;
    const auto bad = [&](auto change) {
        Entry entry;
        entry.id = "\"io.github.example.bad" + std::to_string(++count) + "\"";
        change(entry);
        entries.push_back(entry.json());
    };
    bad([](Entry& e) { e.id = "\"Bad\""; });
    bad([](Entry& e) { e.id = ""; });
    bad([](Entry& e) { e.name = ""; });
    bad([](Entry& e) { e.name = "7"; });
    bad([](Entry& e) { e.name = '"' + std::string(65, 'x') + '"'; });
    bad([](Entry& e) { e.name = "\"a\\nb\""; });
    bad([](Entry& e) { e.name = "\"a\\u202eb\""; });
    bad([](Entry& e) { e.author = "\"\""; });
    bad([](Entry& e) { e.summary = '"' + std::string(161, 'x') + '"'; });
    bad([](Entry& e) { e.description = '"' + std::string(1001, 'x') + '"'; });
    bad([](Entry& e) { e.category = "\"games\""; });
    bad([](Entry& e) { e.tags = "[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\"]"; });
    bad([](Entry& e) { e.tags = "\"alpha\""; });
    bad([](Entry& e) { e.homepage = "\"http://example.com\""; });
    bad([](Entry& e) { e.homepage = "\"javascript:alert(1)\""; });
    bad([](Entry& e) { e.homepage = "\"https://github.com@example.com/\""; });
    bad([](Entry& e) { e.name = "\"a\\u061cb\""; });
    bad([](Entry& e) { e.name = "\"a\\u200bb\""; });
    bad([](Entry& e) { e.name = "\"a\\u200db\""; });
    bad([](Entry& e) { e.name = "\"a\\u00adb\""; });
    bad([](Entry& e) { e.name = "\"a\\u3164b\""; });
    bad([](Entry& e) { e.name = "\"\\ud83d\\ude42\\u200d\""; });
    bad([](Entry& e) { e.name = "\"   \""; });
    bad([](Entry& e) { e.name = "\"a\\u2060b\""; });
    bad([](Entry& e) { e.name = "\"a\\ufeffb\""; });
    bad([](Entry& e) { e.name = "\"a\\ud800b\""; });
    bad([](Entry& e) { e.name = "\"a\\udc00\""; });
    bad([](Entry& e) { e.name = "\"a\\ud800\""; });
    bad([](Entry& e) { e.license = ""; });
    bad([](Entry& e) { e.version = "\"1.0\""; });
    bad([](Entry& e) { e.minHostVersion = "\"new\""; });
    bad([](Entry& e) { e.needs = "[\"A B\"]"; });
    bad([](Entry& e) { e.permissions = ""; });
    bad([](Entry& e) { e.permissions = "[1]"; });
    bad([](Entry& e) { e.contributes = "[\"topbar\",\"topbar\"]"; });
    bad([](Entry& e) { e.packageUrl = "\"https://example.com/a.luardex-plugin\""; });
    bad([](Entry& e) { e.size = "0"; });
    bad([](Entry& e) { e.size = "67108865"; });
    bad([](Entry& e) { e.size = "1.5"; });
    bad([](Entry& e) { e.sha256 = '"' + std::string(64, 'A') + '"'; });
    bad([](Entry& e) { e.sha256 = '"' + std::string(63, 'a') + '"'; });
    bad([](Entry& e) { e.publishedAt = "\"2026-02-30T00:00:00Z\""; });
    // An older version that is wrong, and versions out of order.
    bad([](Entry& e) { e.older = ",{\"version\":\"0.9.0\"}"; });
    bad([](Entry& e) {
        e.older = ",{\"version\":\"2.0.0\",\"permissions\":[],\"contributes\":[],\"packageUrl\":"
            "\"https://github.com/example/one/releases/download/v2/one.luardex-plugin\",\"size\":1,\"sha256\":\"" +
            std::string(64, 'c') + "\",\"publishedAt\":\"2026-01-01T00:00:00Z\"}";
    });
    entries.push_back("3");
    // Both entries of a repeated id go, whether or not the second one is good by itself.
    Entry twice;
    twice.id = "\"io.github.example.twice\"";
    entries.push_back(twice.json());
    entries.push_back(twice.json());
    Entry thrice = twice;
    thrice.id = "\"io.github.example.spoilt\"";
    entries.push_back(thrice.json());
    thrice.size = "0";
    entries.push_back(thrice.json());
    const size_t expected = entries.size();
    // Keys that are not known are read past, and a permission that is not known is shown as it is.
    Entry good;
    good.extra = ",\"rating\":5,\"later\":{\"a\":[1]}";
    good.permissions = "[\"events:later\"]";
    entries.push_back(good.json());

    const auto load = profile.take(indexOf(1, entries, ",\"note\":\"x\""), keys.current);
    CHECK(load.index && load.index->plugins.size() == 1);
    if (!load.index || load.index->plugins.empty()) return;
    CHECK(load.index->plugins[0].id == L"io.github.example.one");
    size_t skipped = 0, repeated = 0;
    for (const auto& each : load.index->skipped) {
        CHECK(!each.reason.empty());
        skipped += each.count;
        if (each.reason.find(L"同じ ID") != std::wstring::npos) repeated = each.count;
    }
    CHECK(skipped == expected);
    CHECK(repeated == 4);
}

// Joined emoji and the joiners of other scripts are part of a name like any letter (plugins/plugin_text.h).
void joinedNames(const fs::path& root, const Keys& keys) {
    Profile profile(root, "joined", keys);
    Entry entry;
    entry.name = "\"\\ud83d\\udc68\\u200d\\ud83d\\udcbb \\u0645\\u06cc\\u200c\\u062e\"";
    const auto load = profile.take(indexOf(1, {entry.json()}), keys.current);
    CHECK(load.index && load.index->skipped.empty() && load.index->plugins.size() == 1);
    if (load.index && load.index->plugins.size() == 1)
        CHECK(load.index->plugins[0].name == L"\U0001F468\u200D\U0001F4BB \u0645\u06CC\u200C\u062E");
}

void keptCopy(const fs::path& root, const Keys& keys) {
    Profile profile(root, "cache", keys);
    const auto index = indexOf(3, {Entry{}.json()});
    CHECK(loadPluginRegistry(profile.environment).error.find(L"まだありません") != std::wstring::npos);
    profile.server.publish(index, signatureFile(index, {&keys.current}), L"\"v3\"");
    CHECK(refreshPluginRegistry(profile.environment).index.has_value());
    CHECK(profile.server.requests.size() == 2 && profile.server.requests[0].etag.empty());

    // Unchanged: one request, with the ETag of the copy.
    profile.server.requests.clear();
    auto load = refreshPluginRegistry(profile.environment);
    CHECK(load.index && !load.cached && load.error.empty());
    CHECK(profile.server.requests.size() == 1 && profile.server.requests[0].etag == L"\"v3\"");

    profile.server.offline = true;
    load = refreshPluginRegistry(profile.environment);
    CHECK(load.index && load.cached && !load.error.empty());
    CHECK(loadPluginRegistry(profile.environment).index.has_value());
    profile.server.offline = false;
    for (const auto failure : {HttpFailure::timeout, HttpFailure::rateLimited, HttpFailure::truncated}) {
        profile.server.replies[indexUrl].failure = failure;
        load = refreshPluginRegistry(profile.environment);
        CHECK(load.index && load.cached && !load.error.empty());
    }
    // Something came and it is not to be trusted: no list, even with a copy.
    for (const auto failure : {HttpFailure::tls, HttpFailure::redirect, HttpFailure::tooLarge}) {
        profile.server.replies[indexUrl].failure = failure;
        load = refreshPluginRegistry(profile.environment);
        CHECK(!load.index && !load.error.empty());
    }
    profile.server.replies[indexUrl].failure = HttpFailure::none;

    // A copy that was changed on disk is not used, and its ETag is not sent.
    plant(profile.folder(), index + " ", signatureFile(index, {&keys.current}));
    load = loadPluginRegistry(profile.environment);
    CHECK(!load.index && load.error.find(L"署名") != std::wstring::npos);
    profile.server.requests.clear();
    load = refreshPluginRegistry(profile.environment);
    CHECK(load.index && !load.cached && profile.server.requests.size() == 2 && profile.server.requests[0].etag.empty());

    // "Not modified" without a copy to stand for it gives nothing.
    Profile fresh(root, "not-modified", keys);
    fresh.server.replies[indexUrl] = {"", 304};
    CHECK(!refreshPluginRegistry(fresh.environment).index);

    // Stopped before and during the transfer.
    const HANDLE cancel = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    profile.environment.cancel = cancel;
    profile.server.requests.clear();
    load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && load.error == L"取り消しました" && profile.server.requests.empty());
    ResetEvent(cancel);
    const auto next = indexOf(4, {Entry{}.json()});
    profile.server.publish(next, signatureFile(next, {&keys.current}), L"\"v4\"");
    profile.server.chunk = 16;
    profile.server.cancelAfterFirst = cancel;
    load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && load.error == L"取り消しました");
    CloseHandle(cancel);
    profile.environment.cancel = nullptr;
    load = loadPluginRegistry(profile.environment);
    CHECK(load.index && load.index->sequence == 3);
}

RegistryVersion listed(const std::string& bytes);

// Why there is nothing, told apart.
void reasons(const fs::path& root, const Keys& keys) {
    Profile profile(root, "reasons", keys);
    // Nothing at the address and nothing kept: not published yet, which is no fault.
    auto load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && load.failure == RegistryFailure::notPrepared && profile.server.requests.size() == 1);
    CHECK(load.error.starts_with(L"一覧はまだ用意されていません"));
    CHECK(loadPluginRegistry(profile.environment).failure == RegistryFailure::notPrepared);
    profile.server.offline = true;
    load = refreshPluginRegistry(profile.environment);
    CHECK(load.failure == RegistryFailure::network);
    profile.server.offline = false;
    // A list without its signature is a broken publication, not an unpublished one.
    const auto index = indexOf(2, {Entry{}.json()});
    profile.server.replies[indexUrl] = {index};
    CHECK(refreshPluginRegistry(profile.environment).failure == RegistryFailure::network);
    profile.server.publish(index, signatureFile(index, {&keys.stranger}));
    CHECK(refreshPluginRegistry(profile.environment).failure == RegistryFailure::refused);
    load = profile.take(index, keys.current);
    CHECK(load.index && load.failure == RegistryFailure::none);
    // With a copy, an address that answers 404 is a server that does not serve.
    profile.server.replies.erase(indexUrl);
    load = refreshPluginRegistry(profile.environment);
    CHECK(load.index && load.cached && load.failure == RegistryFailure::network);
    profile.server.replies[indexUrl] = {index, 200, HttpFailure::redirect};
    CHECK(refreshPluginRegistry(profile.environment).failure == RegistryFailure::refused);
    const HANDLE cancel = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    profile.environment.cancel = cancel;
    CHECK(refreshPluginRegistry(profile.environment).failure == RegistryFailure::cancelled);
    profile.environment.cancel = nullptr;
    CloseHandle(cancel);
    spill(profile.folder() / L"trust.state", "not a record");
    CHECK(loadPluginRegistry(profile.environment).failure == RegistryFailure::storage);
}

// A 404 says "not published" only where nothing speaks of a list.
void unpublished(const fs::path& root, const Keys& keys) {
    const auto index = indexOf(3, {Entry{}.json()});
    Profile damaged(root, "gone-record", keys);
    fs::create_directories(damaged.folder());
    spill(damaged.folder() / L"trust.state", "not a record");
    auto load = refreshPluginRegistry(damaged.environment);
    CHECK(!load.index && load.failure == RegistryFailure::storage && load.error.find(L"記録") != std::wstring::npos);

    // A revocation that was taken in is a record too, even with no number beside it.
    spill(damaged.folder() / L"trust.state", "luardex-update-trust 1\nrevoked previous\nend\n");
    load = refreshPluginRegistry(damaged.environment);
    CHECK(!load.index && load.failure == RegistryFailure::network && load.error.find(L"404") != std::wstring::npos);

    Profile copy(root, "gone-copy", keys);
    fs::create_directories(copy.folder());
    plant(copy.folder(), index, signatureFile(index, {&keys.stranger}));
    load = refreshPluginRegistry(copy.environment);
    CHECK(!load.index && load.failure == RegistryFailure::refused && load.error.find(L"署名") != std::wstring::npos);
    // A file that is not in the form of a copy is a broken copy, not the lack of one.
    for (const char* broken : {"", "not a copy", "\n", "-1\nx", "5\nab", "99999999999999999999999\nx"}) {
        spill(copy.folder() / L"index-a.signed", broken);
        load = refreshPluginRegistry(copy.environment);
        CHECK(!load.index && load.failure == RegistryFailure::refused &&
            load.error.find(L"壊れて") != std::wstring::npos);
        CHECK(loadPluginRegistry(copy.environment).error == load.error);
    }

    Profile gone(root, "gone-accepted", keys);
    CHECK(gone.take(index, keys.current).index.has_value());
    CHECK(fs::remove(gone.folder() / L"index-a.signed"));
    gone.server.replies.clear();
    load = refreshPluginRegistry(gone.environment);
    CHECK(!load.index && load.failure == RegistryFailure::network && load.error.find(L"404") != std::wstring::npos);
}

// Of the two kept copies the newer one is used, in whichever place it is.
void twoCopies(const fs::path& root, const Keys& keys) {
    const auto list = [](unsigned long long sequence, const std::string& more = {}) {
        return indexOf(sequence, {Entry{}.json()}, more);
    };
    const std::string revoke = ",\"revokedKeyIds\":[\"previous\"]";
    const auto gives = [](Profile& profile, unsigned long long sequence) {
        const auto load = loadPluginRegistry(profile.environment);
        CHECK(load.index && load.index->sequence == sequence && load.error.empty());
    };
    const auto older = [](const RegistryLoad& load) { return load.error.find(L"古い") != std::wstring::npos; };
    const auto noted = [] {
        const bool found = std::find(reports.begin(), reports.end(), L"Plugin registry cache copy not used") !=
            reports.end();
        reports.clear();
        return found;
    };
    const auto forget = [](Profile& profile) { CHECK(fs::remove(profile.folder() / L"trust.state")); };

    // Without the record, with the newer copy in the second place and then in the first.
    Profile profile(root, "two-copies", keys);
    CHECK(profile.take(list(1), keys.current).index.has_value());
    CHECK(profile.take(list(2), keys.current).index.has_value());
    reports.clear();
    gives(profile, 2);
    CHECK(!noted()); // The older one beside it is the usual state.
    forget(profile);
    gives(profile, 2);
    CHECK(older(profile.take(list(1), keys.current)));
    CHECK(profile.take(list(3), keys.current).index.has_value());
    forget(profile);
    gives(profile, 3);
    CHECK(older(profile.take(list(2), keys.current)));

    // A revocation that is taken in while the list that brings it cannot be saved.
    Profile unsaved(root, "two-copies-revoked", keys);
    CHECK(unsaved.take(list(1), keys.current).index.has_value());
    CHECK(unsaved.take(list(2), keys.current).index.has_value());
    const auto first = unsaved.folder() / L"index-a.signed";
    CHECK(SetFileAttributesW(first.c_str(), FILE_ATTRIBUTE_READONLY));
    const auto failed = unsaved.take(list(3, revoke), keys.current);
    CHECK(failed.failure == RegistryFailure::storage && failed.index && failed.index->sequence == 2);
    gives(unsaved, 2);
    CHECK(older(unsaved.take(list(1), keys.current)));
    CHECK(SetFileAttributesW(first.c_str(), FILE_ATTRIBUTE_NORMAL));

    // A broken copy beside the one in use is noted. A broken one in use is not made up for by the older one.
    Profile broken(root, "two-copies-broken", keys);
    CHECK(broken.take(list(1), keys.current).index.has_value());
    CHECK(broken.take(list(2), keys.current).index.has_value());
    spill(broken.folder() / L"index-a.signed", "not a copy");
    reports.clear();
    gives(broken, 2);
    CHECK(noted());
    CHECK(fs::remove(broken.folder() / L"index-a.signed"));
    gives(broken, 2); // Only the second place is taken.
    CHECK(broken.take(list(3), keys.current).index.has_value());
    spill(broken.folder() / L"index-a.signed", "not a copy");
    const auto load = loadPluginRegistry(broken.environment);
    CHECK(!load.index && !load.error.empty());

    // What the newer key revokes is not used again, whichever copy is looked at first.
    for (const bool revokingFirst : {false, true}) {
        Profile leaked(root, revokingFirst ? "two-copies-leak-a" : "two-copies-leak-b", keys);
        if (revokingFirst) CHECK(leaked.take(list(1), keys.previous).index.has_value());
        CHECK(leaked.take(list(1000), keys.previous).index.has_value());
        CHECK(leaked.take(list(5, revoke), keys.current).index.has_value());
        forget(leaked);
        gives(leaked, 5);
    }
    // The record ends at the copy that is used, also when only the older one names a revocation.
    Profile carried(root, "two-copies-carried", keys);
    CHECK(carried.take(list(1), keys.current).index.has_value());
    CHECK(carried.take(list(2, revoke), keys.current).index.has_value());
    CHECK(carried.take(list(3), keys.current).index.has_value());
    forget(carried);
    gives(carried, 3);
    CHECK(older(carried.take(list(2, revoke), keys.current)));
}

// What a gallery stops with.
void stoppedByToken(const fs::path& root, const Keys& keys) {
    Profile profile(root, "token", keys);
    const auto index = indexOf(1, {Entry{}.json()});
    profile.server.publish(index, signatureFile(index, {&keys.current}));
    std::stop_source before;
    before.request_stop();
    auto load = refreshPluginRegistry(profile.environment, before.get_token());
    CHECK(!load.index && load.failure == RegistryFailure::cancelled && profile.server.requests.empty());
    std::stop_source during;
    int pieces = 0;
    profile.server.chunk = 16;
    profile.server.afterPiece = [&] { ++pieces; during.request_stop(); };
    load = refreshPluginRegistry(profile.environment, during.get_token());
    CHECK(!load.index && load.failure == RegistryFailure::cancelled);
    CHECK(pieces == 1 && profile.server.requests.size() == 1); // Stopped in the transfer.
    profile.server.afterPiece = nullptr;
    CHECK(refreshPluginRegistry(profile.environment, std::stop_token{}).index.has_value());
}

// The limit on the whole, by a clock that the test moves.
void timeLimits(const fs::path& root, const Keys& keys) {
    Profile profile(root, "limits", keys);
    ULONGLONG now = 1000;
    profile.environment.clock = [&] { return now; };
    profile.environment.listMs = 500;
    profile.environment.packageMs = 500;
    profile.server.chunk = 16;
    const auto index = indexOf(1, {Entry{}.json()});
    profile.server.publish(index, signatureFile(index, {&keys.current}));
    // Too long over the list: given up in the middle, and the signature is not asked for.
    int pieces = 0;
    profile.server.afterPiece = [&] { ++pieces; now += 1000; };
    auto load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && load.failure == RegistryFailure::network && profile.server.requests.size() == 1);
    CHECK(pieces == 1); // The second piece was not taken.
    CHECK(load.error.find(L"時間の上限") != std::wstring::npos);
    // The list arrives whole and just in time; there is no time left for its signature.
    size_t left = (index.size() + 15) / 16;
    profile.server.afterPiece = [&] { if (!--left) now += 1000; };
    profile.server.requests.clear();
    load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && load.failure == RegistryFailure::network && profile.server.requests.size() == 1);
    CHECK(load.error.find(L"時間の上限") != std::wstring::npos);
    profile.server.afterPiece = nullptr;
    CHECK(refreshPluginRegistry(profile.environment).index.has_value());

    const std::string bytes(1000, 'x');
    const auto version = listed(bytes);
    profile.server.replies[version.packageUrl] = {bytes};
    profile.server.afterPiece = [&] { now += 1000; };
    auto download = downloadRegistryPackage(profile.environment, version);
    CHECK(download.file.empty() && download.failure == RegistryFailure::network);
    CHECK(download.error.find(L"時間の上限") != std::wstring::npos);
    CHECK(filesIn(profile.folder() / L"downloads") == 0);
    // A server that says nothing is told apart from our own limit on the whole.
    profile.server.afterPiece = nullptr;
    profile.server.replies[version.packageUrl].failure = HttpFailure::timeout;
    download = downloadRegistryPackage(profile.environment, version);
    CHECK(download.failure == RegistryFailure::network && download.error.find(L"応答がありません") != std::wstring::npos);
    profile.server.replies[version.packageUrl].failure = HttpFailure::none;
    profile.server.replies[indexUrl].failure = HttpFailure::timeout;
    load = refreshPluginRegistry(profile.environment);
    CHECK(load.cached && load.error.find(L"応答がありません") != std::wstring::npos);
    profile.server.afterPiece = [&] { now += 1; }; // Slow, and within the limit.
    CHECK(!downloadRegistryPackage(profile.environment, version).file.empty());
}

RegistryVersion listed(const std::string& bytes) {
    RegistryVersion version;
    version.version = L"1.0.0";
    version.packageUrl = L"https://github.com/example/one/releases/download/v1/one.luardex-plugin";
    version.sha256 = update::sha256Hex(bytes);
    version.size = bytes.size();
    version.contributes = {L"topbar"};
    return version;
}

void downloads(const fs::path& root, const Keys& keys) {
    Profile profile(root, "download", keys);
    std::string bytes(200000, '\0');
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<char>(i * 31);
    const auto version = listed(bytes);
    const auto downloads = profile.folder() / L"downloads";
    profile.server.replies[version.packageUrl] = {bytes};

    auto result = downloadRegistryPackage(profile.environment, version);
    CHECK(result.error.empty() && result.file == downloads / (version.sha256 + L".luardex-plugin"));
    CHECK(slurp(result.file) == bytes && filesIn(downloads) == 1);
    CHECK(profile.server.requests.size() == 1 && profile.server.requests[0].limit == version.size);

    const auto refused = [&](const RegistryVersion& asked, const wchar_t* reason) {
        const auto failed = downloadRegistryPackage(profile.environment, asked);
        CHECK(failed.file.empty() && failed.error.find(reason) != std::wstring::npos);
        // Neither a partial file nor the package of an earlier call is left.
        CHECK(filesIn(downloads) == 0);
    };
    auto other = bytes;
    other[100000] ^= 1;
    profile.server.replies[version.packageUrl] = {other};
    refused(version, L"SHA-256");
    profile.server.replies[version.packageUrl] = {bytes + "x"};
    refused(version, L"超えた");
    profile.server.replies[version.packageUrl] = {bytes.substr(0, bytes.size() - 1)};
    refused(version, L"大きさが一覧と違う");
    profile.server.replies[version.packageUrl] = {""};
    refused(version, L"大きさが一覧と違う");
    profile.server.replies[version.packageUrl] = {bytes, 404};
    refused(version, L"404");
    profile.server.replies[version.packageUrl] = {bytes, 200, HttpFailure::redirect};
    refused(version, L"許可していない");
    profile.server.offline = true;
    refused(version, L"接続できません");
    profile.server.offline = false;

    const HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    profile.environment.cancel = cancel;
    profile.server.replies[version.packageUrl] = {bytes};
    profile.server.cancelAfterFirst = cancel;
    refused(version, L"取り消しました");
    profile.server.cancelAfterFirst = nullptr;
    CloseHandle(cancel);
    profile.environment.cancel = nullptr;

    // What is not a listed package is not asked for.
    profile.server.requests.clear();
    for (const auto change : {0, 1, 2, 3}) {
        auto asked = version;
        if (change == 0) asked.packageUrl = L"https://example.com/one.luardex-plugin";
        if (change == 1) asked.sha256 = L"../../" + std::wstring(58, L'a');
        if (change == 2) asked.size = 0;
        if (change == 3) asked.size = update::packageBytesLimit + 1;
        const auto failed = downloadRegistryPackage(profile.environment, asked);
        CHECK(failed.file.empty() && !failed.error.empty());
    }
    CHECK(profile.server.requests.empty());
}

// Without a key that can sign a list there is nothing the application could show.
void usableKeys(const Keys& keys) {
    CHECK(pluginRegistryHasKey(keys.trusted));
    CHECK(!pluginRegistryHasKey(std::span<const update::PublicKey>{}));
    auto retired = keys.trusted;
    for (auto& key : retired) key.x = {}, key.y = {};
    CHECK(!pluginRegistryHasKey(retired));
    retired.push_back(keys.trusted.back());
    CHECK(pluginRegistryHasKey(retired));
}

// The package that arrives is compared with the listing again once it is opened.
void openedPackage(const fs::path& root, const Keys& keys) {
    Profile profile(root, "package", keys);
    const auto source = test::freshDirectory(root, "source");
    spill(source / L"plugin.json", "{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"io.github.example.one\","
        "\"name\":\"One\",\"version\":\"1.0.0\",\"entry\":\"one.exe\",\"contributes\":[\"topbar\"],"
        "\"permissions\":[\"events:theme\"]}");
    spill(source / L"one.exe", "not a program; never started");
    std::wstring error;
    const auto archive = root / L"one.luardex-plugin";
    CHECK(packPlugin(source, archive, error));
    auto version = listed(slurp(archive));
    version.permissions = {L"events:theme"};
    profile.server.replies[version.packageUrl] = {slurp(archive)};
    const auto download = downloadRegistryPackage(profile.environment, version);
    CHECK(!download.file.empty());
    const auto package = openPluginPackage(download.file, {}, profile.data / L"staging", error);
    CHECK(package.has_value());
    if (!package) return;
    RegistryPlugin plugin;
    plugin.id = L"io.github.example.one";
    plugin.name = L"One";
    CHECK(registryPackageMismatch(*package, plugin, version).empty());
    auto renamed = plugin;
    renamed.name = L"Another";
    CHECK(!registryPackageMismatch(*package, renamed, version).empty());
    auto spoofed = *package; // The list takes no mark that reorders text; a manifest is not held to that.
    spoofed.manifest.name = L"On\x202e" L"e";
    CHECK(!registryPackageMismatch(spoofed, plugin, version).empty());
    auto acting = *package;
    acting.manifest.quickActions.push_back({L"run", L"Run \x202e" L"cod.exe"});
    CHECK(!registryPackageMismatch(acting, plugin, version).empty());
    acting.manifest.quickActions.back().label = L"実行";
    CHECK(registryPackageMismatch(acting, plugin, version).empty());
    auto wrong = plugin;
    wrong.id = L"io.github.example.two";
    CHECK(!registryPackageMismatch(*package, wrong, version).empty());
    for (int change = 0; change < 4; ++change) {
        auto asked = version;
        if (change == 0) asked.version = L"1.0.1";
        if (change == 1) asked.sha256 = std::wstring(64, L'a');
        if (change == 2) asked.permissions.clear(); // The package receives more than the list says.
        if (change == 3) asked.contributes = {L"widget"};
        CHECK(!registryPackageMismatch(*package, plugin, asked).empty());
    }
    discardPluginPackage(*package);
}

// From the kept list to an opened package, which is all that happens.
void gotten(const fs::path& root, const Keys& keys) {
    Profile profile(root, "gotten", keys);
    const auto source = test::freshDirectory(root, "gotten-source");
    spill(source / L"plugin.json", "{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"io.github.example.one\","
        "\"name\":\"One\",\"version\":\"1.0.0\",\"entry\":\"one.exe\",\"contributes\":[\"topbar\"],"
        "\"permissions\":[\"events:theme\"]}");
    spill(source / L"one.exe", "not a program; never started");
    std::wstring error;
    const auto archive = root / L"gotten.luardex-plugin";
    CHECK(packPlugin(source, archive, error));
    const auto bytes = slurp(archive);
    const auto plugins = profile.data / L"plugins", staging = profile.data / L"plugin-staging";
    fs::create_directories(plugins);

    Entry entry;
    entry.permissions = "[\"events:theme\"]";
    entry.size = std::to_string(bytes.size());
    entry.sha256 = '"' + winrt::to_string(update::sha256Hex(bytes)) + '"';
    const std::wstring url = L"https://github.com/example/one/releases/download/v1/one.luardex-plugin";
    unsigned long long sequence = 0;
    const auto publish = [&](const Entry& as, const std::string& more = {}) {
        CHECK(profile.take(indexOf(++sequence, {as.json()}, more), keys.current).index.has_value());
        profile.server.requests.clear();
    };
    const auto get = [&](const wchar_t* id = L"io.github.example.one", const wchar_t* version = L"1.0.0",
        std::stop_token stop = {}) {
        return getRegistryPackage(profile.environment, id, version, plugins, staging, luardexPluginHost(), stop);
    };
    const auto refused = [&](RegistryFailure failure, size_t requests) {
        const auto result = get();
        CHECK(!result.package && result.failure == failure && !result.error.empty());
        CHECK(profile.server.requests.size() == requests);
        profile.server.requests.clear();
        // Nothing is left behind, and nothing reached the plugin folder.
        CHECK(filesIn(profile.folder() / L"downloads") == 0 && filesIn(staging) == 0 && filesIn(plugins) == 0);
    };
    CHECK(get().failure == RegistryFailure::notPrepared); // No list has been taken.
    publish(entry);
    profile.server.replies[url] = {bytes};

    auto result = get();
    CHECK(result.package && result.failure == RegistryFailure::none && result.error.empty());
    if (!result.package) return;
    CHECK(result.package->change == PluginChange::install && result.package->target == plugins / L"io.github.example.one");
    // Asked for once, and the list itself not again. Not installed, not approved, and the download is gone.
    CHECK(profile.server.requests.size() == 1 && profile.server.requests[0].url == url);
    CHECK(filesIn(plugins) == 0 && filesIn(profile.folder() / L"downloads") == 0);
    CHECK(!fs::exists(profile.data / L"plugin-approvals") && !fs::exists(profile.data / L"settings.json"));
    // What it gives goes into the place as a package from a file does.
    CHECK(installPluginPackage(*result.package, profile.data, error));
    discardPluginPackage(*result.package);
    result = get();
    CHECK(result.package && result.package->change == PluginChange::reinstall);
    if (result.package) discardPluginPackage(*result.package);
    fs::remove_all(plugins);
    fs::create_directories(plugins);
    fs::remove_all(staging);
    profile.server.requests.clear();

    for (const auto& [id, version] : {std::pair<const wchar_t*, const wchar_t*>{L"io.github.example.two", L"1.0.0"},
             {L"io.github.example.one", L"2.0.0"}}) {
        const auto absent = get(id, version);
        CHECK(!absent.package && absent.failure == RegistryFailure::notListed && profile.server.requests.empty());
    }
    std::stop_source stopped;
    stopped.request_stop();
    CHECK(get(L"io.github.example.one", L"1.0.0", stopped.get_token()).failure == RegistryFailure::cancelled);
    CHECK(profile.server.requests.empty());
    std::stop_source during;
    int pieces = 0;
    profile.server.chunk = 16;
    profile.server.afterPiece = [&] { ++pieces; during.request_stop(); };
    result = get(L"io.github.example.one", L"1.0.0", during.get_token());
    CHECK(!result.package && result.failure == RegistryFailure::cancelled);
    CHECK(pieces == 1); // The transfer itself was stopped, not only what came after it.
    CHECK(filesIn(profile.folder() / L"downloads") == 0 && filesIn(staging) == 0 && filesIn(plugins) == 0);
    profile.server.afterPiece = nullptr;
    profile.server.chunk = 64 * 1024;
    profile.server.requests.clear();

    auto other = bytes;
    other.back() ^= 1;
    profile.server.replies[url] = {other};
    refused(RegistryFailure::refused, 1);
    profile.server.replies[url] = {bytes};
    profile.server.offline = true;
    refused(RegistryFailure::network, 1);
    profile.server.offline = false;

    // The list says it receives nothing; the package declares that it receives the theme.
    auto quiet = entry;
    quiet.permissions = "[]";
    publish(quiet);
    refused(RegistryFailure::refused, 1);
    // What cannot be used here is not fetched.
    auto needing = entry;
    needing.needs = "[\"teleport\"]";
    publish(needing);
    refused(RegistryFailure::incompatible, 0);
    // The listed bytes, and they are no package.
    const std::string junk = "no package";
    auto broken = entry;
    broken.size = std::to_string(junk.size());
    broken.sha256 = '"' + winrt::to_string(update::sha256Hex(junk)) + '"';
    publish(broken);
    profile.server.replies[url] = {junk};
    refused(RegistryFailure::unreadable, 1);

    profile.server.replies[url] = {bytes};

    // Stopped when the package is already unpacked: it is discarded.
    publish(entry);
    std::stop_source after;
    std::vector<std::string> points;
    profile.environment.fault = [&](const char* point) {
        points.emplace_back(point);
        after.request_stop();
    };
    result = get(L"io.github.example.one", L"1.0.0", after.get_token());
    CHECK(!result.package && result.failure == RegistryFailure::cancelled);
    CHECK(points == std::vector<std::string>{"opened"});
    CHECK(filesIn(profile.folder() / L"downloads") == 0 && filesIn(staging) == 0 && filesIn(plugins) == 0);
    profile.environment.fault = nullptr;
    profile.server.requests.clear();

    // What the package shows only once it is open: it asks for more than this host, or shows nowhere.
    const auto packed = [&](const std::string& rest) {
        const auto folder = test::freshDirectory(root, "gotten-other");
        spill(folder / L"plugin.json", "{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"io.github.example.one\","
            "\"name\":\"One\",\"version\":\"1.0.0\",\"entry\":\"one.exe\",\"permissions\":[\"events:theme\"]" +
            rest + "}");
        spill(folder / L"one.exe", "not a program; never started");
        const auto other = root / L"gotten-other.luardex-plugin";
        fs::remove(other);
        CHECK(packPlugin(folder, other, error));
        const auto content = slurp(other);
        auto as = entry;
        as.size = std::to_string(content.size());
        as.sha256 = '"' + winrt::to_string(update::sha256Hex(content)) + '"';
        profile.server.replies[url] = {content};
        return as;
    };
    publish(packed(",\"contributes\":[\"topbar\"],\"requires\":[\"teleport\"]"));
    refused(RegistryFailure::incompatible, 1);
    auto nowhere = packed("");
    nowhere.contributes = "[]";
    publish(nowhere);
    refused(RegistryFailure::incompatible, 1);
    // A place the list names and this build does not know.
    auto elsewhere = entry;
    elsewhere.contributes = "[\"topbar\",\"hologram\"]";
    publish(elsewhere);
    refused(RegistryFailure::incompatible, 0);

    // The places on this PC are not the package's fault.
    publish(entry);
    profile.server.replies[url] = {bytes};
    fs::remove_all(staging);
    spill(staging, "a file where the folder goes");
    refused(RegistryFailure::storage, 1);
    fs::remove(staging);
    fs::create_directories(plugins / L"io.github.example.one"); // Of that name, and not that plugin.
    result = get();
    CHECK(!result.package && result.failure == RegistryFailure::storage && filesIn(staging) == 0);
    fs::remove_all(plugins / L"io.github.example.one");

    // A newer list that cannot be saved leaves the kept one in use, down to an opened package. Each of the two
    // places holds the copy in use once, and the save fails at the copy and at the record.
    const auto record = profile.folder() / L"trust.state";
    const fs::path places[]{profile.folder() / L"index-a.signed", profile.folder() / L"index-b.signed"};
    const auto readOnly = [](const fs::path& file, bool on) {
        CHECK(SetFileAttributesW(file.c_str(), on ? FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL));
    };
    publish(entry);
    publish(entry);
    for (int round = 0; round < 2; ++round) {
        for (const bool atRecord : {false, true}) {
            const auto kept = sequence;
            const bool first =
                slurp(places[0]).find("\"sequence\":" + std::to_string(kept) + ",") != std::string::npos;
            const auto blocked = atRecord ? record : places[first ? 1 : 0];
            const auto before = slurp(record);
            readOnly(blocked, true);
            const auto load = profile.take(indexOf(kept + 1, {entry.json()}), keys.current);
            CHECK(load.failure == RegistryFailure::storage && !load.error.empty() && load.cached);
            CHECK(load.index && load.index->sequence == kept);
            CHECK(slurp(record) == before);
            const auto again = loadPluginRegistry(profile.environment);
            CHECK(again.index && again.index->sequence == kept && again.error.empty());
            result = get();
            CHECK(result.package.has_value());
            if (result.package) discardPluginPackage(*result.package);
            readOnly(blocked, false);
        }
        publish(entry); // Once it can be saved it is taken.
        CHECK(loadPluginRegistry(profile.environment).index->sequence == sequence);
    }

    // A kept list whose key has since been revoked gives nothing, so no update is offered or fetched from it.
    Profile revoked(root, "revoked-copy", keys);
    const auto old = indexOf(5, {entry.json()});
    CHECK(revoked.take(old, keys.previous).index.has_value());
    CHECK(revoked.take(indexOf(6, {entry.json()}, ",\"revokedKeyIds\":[\"previous\"]"), keys.current).index.has_value());
    // Numbered higher than all that was seen, so that only the revocation stands against it.
    const auto forged = indexOf(7, {entry.json()});
    plant(revoked.folder(), forged, signatureFile(forged, {&keys.previous}));
    revoked.server.requests.clear();
    CHECK(!loadPluginRegistry(revoked.environment).index);
    const auto from = getRegistryPackage(revoked.environment, L"io.github.example.one", L"1.0.0",
        revoked.data / L"plugins", revoked.data / L"plugin-staging");
    CHECK(!from.package && from.failure == RegistryFailure::refused && revoked.server.requests.empty());
}

void questions(const fs::path& root, const Keys& keys) {
    Profile profile(root, "questions", keys);
    Entry one;
    Entry two;
    two.id = "\"io.github.example.two\"";
    two.name = "\"天気\"";
    two.author = "\"Someone\"";
    two.summary = "\"Forecast for the desktop\"";
    two.tags = "[\"weather\"]";
    two.category = "\"information\"";
    two.version = "\"2.0.0\"";
    two.minHostVersion = "\"9.0.0\"";
    two.older = ",{\"version\":\"1.5.0\",\"requires\":[\"topbar\"],\"permissions\":[],\"contributes\":[\"topbar\"],"
        "\"packageUrl\":\"https://github.com/example/two/releases/download/v1/two.luardex-plugin\",\"size\":1,"
        "\"sha256\":\"" + std::string(64, 'c') + "\",\"publishedAt\":\"2026-01-01T00:00:00Z\"}";
    Entry three;
    three.id = "\"io.github.example.three\"";
    three.name = "\"Three\"";
    three.needs = "[\"teleport\"]";
    const auto load = profile.take(indexOf(1, {one.json(), two.json(), three.json()}), keys.current);
    CHECK(load.index && load.index->plugins.size() == 3);
    if (!load.index || load.index->plugins.size() != 3) return;
    const auto& index = *load.index;
    const auto found = [&](const wchar_t* text, const wchar_t* category = L"") {
        std::wstring ids;
        for (const auto* plugin : searchPluginRegistry(index, text, category))
            ids += plugin->id.substr(plugin->id.rfind(L'.') + 1) + L' ';
        return ids;
    };
    CHECK(found(L"") == L"one two three ");
    CHECK(found(L"THREE") == L"three ");                 // Name and id, without regard to case.
    CHECK(found(L"someone") == L"two ");                 // Author.
    CHECK(found(L"forecast DESKTOP") == L"two ");        // Summary, every word.
    CHECK(found(L"desktop　forecast") == L"two ");       // An ideographic space separates words too.
    CHECK(found(L"天気") == L"two ");
    CHECK(found(L"weather") == L"two ");                 // Tag.
    CHECK(found(L"example.one") == L"one ");             // Id.
    CHECK(found(L"", L"information") == L"two ");
    CHECK(found(L"three", L"information").empty());
    CHECK(found(L"description").empty());

    const PluginHostInfo host{luardexPluginHost().version, {L"topbar"}};
    const auto& plain = index.plugins[0];
    auto status = registryPluginStatus(plain, L"", host);
    CHECK(status.availability == RegistryAvailability::notInstalled && status.version == &plain.versions[0]);
    CHECK(registryPluginStatus(plain, L"1.0.0", host).availability == RegistryAvailability::current);
    CHECK(registryPluginStatus(plain, L"1.2.0", host).availability == RegistryAvailability::current);
    // Newer than anything listed is told apart from the same: nothing is offered either way.
    CHECK(registryPluginStatus(plain, L"1.2.0", host).installedNewer);
    CHECK(!registryPluginStatus(plain, L"1.2.0", host).version);
    for (const auto* installed : {L"1.0.0", L"0.9.0", L"", L"unreadable"})
        CHECK(!registryPluginStatus(plain, installed, host).installedNewer);
    CHECK(registryPluginStatus(plain, L"0.9.0", host).availability == RegistryAvailability::updateAvailable);
    // A version that cannot be compared: nothing is offered over it, and it is not called current.
    const std::wstring fourPart = std::wstring(L"1.0.0") + L".0";
    for (const std::wstring_view installed : {std::wstring_view(L"unreadable"), std::wstring_view(L"1.0"),
             std::wstring_view(fourPart)}) {
        const auto unreadable = registryPluginStatus(plain, installed, host);
        CHECK(unreadable.availability == RegistryAvailability::unknown && !unreadable.version);
    }
    // A listed version that shows in a place this build does not know is not offered.
    RegistryPlugin strange = plain;
    strange.versions.insert(strange.versions.begin(), strange.versions.front());
    strange.versions[0].version = L"2.0.0";
    strange.versions[0].contributes = {L"topbar", L"hologram"};
    status = registryPluginStatus(strange, L"", host);
    CHECK(status.availability == RegistryAvailability::notInstalled && status.version == &strange.versions[1]);
    CHECK(status.reason.find(L"hologram") != std::wstring::npos);
    CHECK(registryPluginStatus(strange, L"1.0.0", host).availability == RegistryAvailability::current);
    strange.versions.pop_back();
    CHECK(registryPluginStatus(strange, L"", host).availability == RegistryAvailability::unsupported);
    CHECK(registryPluginStatus(strange, L"1.0.0", host).availability == RegistryAvailability::unsupported);
    // One that only offers quick actions names no place in the list.
    strange.versions[0].contributes.clear();
    CHECK(registryPluginStatus(strange, L"", host).availability == RegistryAvailability::notInstalled);
    // The newest one needs a newer host: the older one is offered, with the reason.
    const auto& held = index.plugins[1];
    status = registryPluginStatus(held, L"", host);
    CHECK(status.availability == RegistryAvailability::notInstalled && status.version == &held.versions[1]);
    CHECK(status.reason.find(L"9.0.0") != std::wstring::npos);
    status = registryPluginStatus(held, L"1.0.0", host);
    CHECK(status.availability == RegistryAvailability::updateAvailable && status.version == &held.versions[1]);
    status = registryPluginStatus(held, L"1.5.0", host);
    CHECK(status.availability == RegistryAvailability::current && !status.version && !status.reason.empty());
    // No version can be used here.
    status = registryPluginStatus(index.plugins[2], L"", host);
    CHECK(status.availability == RegistryAvailability::unsupported && !status.version);
    CHECK(status.reason.find(L"teleport") != std::wstring::npos);
    CHECK(registryPluginStatus(index.plugins[2], L"0.5.0", host).availability == RegistryAvailability::unsupported);
    CHECK(registryPluginStatus(index.plugins[2], L"1.0.0", host).availability == RegistryAvailability::current);
    CHECK(registryPluginStatus(index.plugins[2], L"2.0.0", host).installedNewer);

    // The name that was typed comes first, then names that begin with it, then the rest; else the list's order.
    RegistryIndex named;
    for (const auto* name : {L"Daily Weather", L"Weather Map", L"Calendar", L"Sky", L"weather", L"Weather Now"}) {
        RegistryPlugin plugin;
        plugin.name = name;
        plugin.tags = {L"weather"};
        named.plugins.push_back(plugin);
    }
    const auto order = [&](const wchar_t* text) {
        std::wstring names;
        for (const auto* plugin : searchPluginRegistry(named, text)) names += plugin->name + L'|';
        return names;
    };
    CHECK(order(L"Weather") == L"weather|Weather Map|Weather Now|Daily Weather|Calendar|Sky|");
    CHECK(order(L"  weather ") == L"weather|Weather Map|Weather Now|Daily Weather|Calendar|Sky|");
    CHECK(order(L"weather map") == L"Weather Map|");
    CHECK(order(L"") == L"Daily Weather|Weather Map|Calendar|Sky|weather|Weather Now|");
    // All that was typed counts for the order, not only its first word.
    named.plugins.clear();
    for (const auto* name : {L"Big Clock Face", L"Clock Facelift", L"Clock Face"}) {
        RegistryPlugin plugin;
        plugin.name = name;
        named.plugins.push_back(plugin);
    }
    CHECK(order(L" clock face ") == L"Clock Face|Clock Facelift|Big Clock Face|");
    // However the words were spaced.
    CHECK(order(L"clock   face") == L"Clock Face|Clock Facelift|Big Clock Face|");
    CHECK(order(L"clock　face") == L"Clock Face|Clock Facelift|Big Clock Face|");
}

// The rules that the script and the application share.
void sharedRules(const fs::path& source) {
    std::istringstream urls(slurp(source / L"tests/registry/urls.txt"));
    std::string line;
    int checked = 0;
    while (std::getline(urls, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const bool ok = line.starts_with("ok ");
        const auto url = test::widen(line.substr(3));
        if (pluginRegistryPackageUrl(url) != ok) std::printf("URL: %s\n", line.c_str());
        CHECK(pluginRegistryPackageUrl(url) == ok);
        ++checked;
    }
    CHECK(checked > 20);

    std::istringstream homepages(slurp(source / L"tests/registry/homepages.txt"));
    checked = 0;
    while (std::getline(homepages, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const bool ok = line.starts_with("ok ");
        const std::wstring url{winrt::to_hstring(line.substr(3))};
        if (pluginRegistryHomepageUrl(url) != ok) std::printf("homepage: %s\n", line.c_str());
        CHECK(pluginRegistryHomepageUrl(url) == ok);
        ++checked;
    }
    CHECK(checked > 20);

    using namespace winrt::Windows::Data::Json;
    const auto schema = slurp(source / L"registry/schemas/plugin.schema.json");
    JsonObject json{nullptr};
    CHECK(JsonObject::TryParse(winrt::to_hstring(schema), json));
    if (!json) return;
    const auto names = [](const JsonArray& array) {
        std::vector<std::wstring> result;
        for (const auto& value : array) result.emplace_back(value.GetString());
        std::sort(result.begin(), result.end());
        return result;
    };
    std::vector<std::wstring> categories;
    for (const auto category : pluginRegistryCategories()) categories.emplace_back(category);
    std::sort(categories.begin(), categories.end());
    CHECK(names(json.GetNamedObject(L"properties").GetNamedObject(L"category").GetNamedArray(L"enum")) == categories);
    std::vector<std::wstring> permissions{L"launcher:query"};
    for (const auto& kind : pluginEventKinds()) permissions.emplace_back(kind.permission);
    std::sort(permissions.begin(), permissions.end());
    const auto version = json.GetNamedObject(L"$defs").GetNamedObject(L"version").GetNamedObject(L"properties");
    CHECK(names(version.GetNamedObject(L"permissions").GetNamedObject(L"items").GetNamedArray(L"enum")) == permissions);
    std::vector<std::wstring> places;
    for (const auto place : pluginContributions()) places.emplace_back(place);
    std::sort(places.begin(), places.end());
    CHECK(names(version.GetNamedObject(L"contributes").GetNamedObject(L"items").GetNamedArray(L"enum")) == places);
}

// ---- Redirects, followed by the real transport.

std::string reply(const std::string& status, const std::string& headers, const std::string& body) {
    return "HTTP/1.1 " + status + "\r\n" + headers + "Content-Length: " + std::to_string(body.size()) +
        "\r\nConnection: close\r\n\r\n" + body;
}
// What "/drip" and "/drip-list" sent before the other end went away, of dripBytes.
constexpr int dripBytes = 2000;
std::atomic<int> dripped{}, listDripped{};
void serve(SOCKET listener, std::map<std::string, std::string> pages) {
    for (;;) {
        const SOCKET client = accept(listener, nullptr, nullptr);
        if (client == INVALID_SOCKET) return;
        std::string request;
        char buffer[2048];
        while (request.find("\r\n\r\n") == std::string::npos) {
            const int read = recv(client, buffer, sizeof(buffer), 0);
            if (read <= 0) break;
            request.append(buffer, read);
        }
        const auto path = request.substr(4, request.find(' ', 4) - 4);
        const auto found = pages.find(path);
        if (path == "/drip" || path == "/drip-list") {
            auto& sent = path == "/drip" ? dripped : listDripped;
            const std::string head = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(dripBytes) +
                "\r\nConnection: close\r\n\r\n";
            send(client, head.data(), static_cast<int>(head.size()), 0);
            while (sent < dripBytes && send(client, "x", 1, 0) == 1) {
                ++sent;
                Sleep(20);
            }
        } else {
            const auto response = found == pages.end() ? reply("404 Not Found", "", "") : found->second;
            send(client, response.data(), static_cast<int>(response.size()), 0);
        }
        shutdown(client, SD_SEND);
        closesocket(client);
    }
}
// Sends a fixed https address to the loopback server; everything after that is the transport's own work.
class Loopback : public update::Transport {
public:
    Loopback(update::HttpOptions options, std::wstring base) : options_(std::move(options)), base_(std::move(base)) {
        options_.loopbackHttp = true;
    }
    std::map<std::wstring, std::wstring> paths;
    update::HttpResult get(const update::HttpRequest& request, const update::HttpSink& sink, HANDLE cancel) override {
        auto moved = request;
        moved.url = base_ + paths[request.url];
        const auto result = update::WinHttpTransport(options_).get(moved, sink, cancel);
        last = result.failure;
        return result;
    }
    HttpFailure last{HttpFailure::none};
private:
    update::HttpOptions options_;
    std::wstring base_;
};

void redirects(const fs::path& root, const Keys& keys) {
    using update::allowedRequestUrl;
    const auto indexHosts = pluginRegistryIndexHttp(), packageHosts = pluginRegistryPackageHttp();
    CHECK(!indexHosts.loopbackHttp && !packageHosts.loopbackHttp);
    CHECK(allowedRequestUrl(indexUrl, indexHosts) && allowedRequestUrl(signatureUrl, indexHosts));
    CHECK(!allowedRequestUrl(L"https://github.com/a", indexHosts));
    CHECK(!allowedRequestUrl(L"https://example.github.io/index.json", indexHosts));
    CHECK(!allowedRequestUrl(L"http://tstyr.github.io/Luardex/index.json", indexHosts));
    CHECK(allowedRequestUrl(L"https://release-assets.githubusercontent.com/a?sig=1", packageHosts));
    CHECK(!allowedRequestUrl(indexUrl, packageHosts));
    CHECK(!allowedRequestUrl(L"https://api.github.com/a", packageHosts));
    CHECK(!allowedRequestUrl(L"https://raw.githubusercontent.com/a", packageHosts));

    // The real transport looks at the address before it connects, so the two cannot be swapped unseen.
    for (const auto& [options, url] : {std::pair{packageHosts, indexUrl},
             std::pair{indexHosts, std::wstring(L"https://github.com/a")}}) {
        bool given = false;
        const auto result = update::WinHttpTransport(options).get({url},
            [&](const char*, size_t, unsigned long long) { return given = true; }, nullptr);
        CHECK(result.failure == HttpFailure::redirect && !given);
    }

    WSADATA data{};
    CHECK(!WSAStartup(MAKEWORD(2, 2), &data));
    const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    int length = sizeof(address);
    const bool listening = listener != INVALID_SOCKET &&
        !bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) && !listen(listener, 8) &&
        !getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length);
    CHECK(listening);
    if (!listening) return;
    const std::string base = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));
    const std::string package = "the package";
    const auto to = [](const std::string& location) { return reply("302 Found", "Location: " + location + "\r\n", ""); };
    const auto index = indexOf(1, {Entry{}.json()});
    std::thread server(serve, listener, std::map<std::string, std::string>{
        {"/file", reply("200 OK", "", package)}, {"/within", to(base + "/file")},
        {"/elsewhere", to("https://example.invalid/x")}, {"/pages", to("https://tstyr.github.io/x")},
        {"/api", to("https://api.github.com/x")}, {"/github", to("https://github.com/x")},
        {"/index", reply("200 OK", "", index)}, {"/signature", reply("200 OK", "", signatureFile(index, {&keys.current}))}});

    Profile profile(root, "redirect", keys);
    Loopback packages(packageHosts, test::widen(base)), lists(indexHosts, test::widen(base));
    profile.environment.packages = &packages;
    profile.environment.index = &lists;
    const auto version = listed(package);
    packages.paths[version.packageUrl] = L"/within";
    CHECK(!downloadRegistryPackage(profile.environment, version).file.empty());
    for (const auto* path : {L"/elsewhere", L"/pages", L"/api"}) {
        packages.paths[version.packageUrl] = path;
        const auto result = downloadRegistryPackage(profile.environment, version);
        CHECK(result.file.empty() && packages.last == HttpFailure::redirect);
    }
    lists.paths[indexUrl] = L"/index";
    lists.paths[signatureUrl] = L"/signature";
    CHECK(refreshPluginRegistry(profile.environment).index.has_value());
    lists.paths[indexUrl] = L"/github";
    auto load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && lists.last == HttpFailure::redirect);
    lists.paths[indexUrl] = L"/index";
    lists.paths[signatureUrl] = L"/elsewhere";
    load = refreshPluginRegistry(profile.environment);
    CHECK(!load.index && lists.last == HttpFailure::redirect);

    // The limit is looked at as pieces arrive, so a server that keeps each wait short does not hold on.
    auto slow = listed(std::string(dripBytes, 'x'));
    packages.paths[slow.packageUrl] = L"/drip";
    int asked = 0;
    profile.environment.clock = [&]() -> ULONGLONG { return asked++ ? 1'000'000'000ull : 0ull; };
    const auto dripping = downloadRegistryPackage(profile.environment, slow);
    CHECK(dripping.file.empty() && dripping.failure == RegistryFailure::network);
    // The list too. Over the limit from the first byte that was sent; the kept list is given.
    lists.paths[indexUrl] = L"/drip-list";
    profile.environment.clock = [&]() -> ULONGLONG { return listDripped ? 1'000'000'000ull : 0ull; };
    load = refreshPluginRegistry(profile.environment);
    CHECK(load.cached && load.error.find(L"時間の上限") != std::wstring::npos);

    closesocket(listener);
    server.join();
    // Given up long before the server was through.
    CHECK(dripped > 0 && dripped < dripBytes);
    CHECK(listDripped > 0 && listDripped < dripBytes);
    WSACleanup();
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) {
        std::printf("Usage: PluginRegistryScenario <work folder> <source folder>\n");
        return 2;
    }
    const fs::path root = argv[1], source = argv[2];
    std::error_code error;
    fs::create_directories(root, error);
    const Keys keys;
    noKeys(root, keys);
    fromTheScript(root, source, keys);
    signatures(root, keys);
    replayAndRevocation(root, keys);
    revocationAfterALeak(root, keys);
    unsaved(root, keys);
    unpublished(root, keys);
    twoCopies(root, keys);
    stoppedByToken(root, keys);
    brokenLists(root, keys);
    badEntries(root, keys);
    joinedNames(root, keys);
    keptCopy(root, keys);
    downloads(root, keys);
    usableKeys(keys);
    openedPackage(root, keys);
    reasons(root, keys);
    timeLimits(root, keys);
    gotten(root, keys);
    questions(root, keys);
    sharedRules(source);
    redirects(root, keys);
    std::printf("%d failure(s)\n", test::failures);
    return test::failures ? 1 : 0;
}
