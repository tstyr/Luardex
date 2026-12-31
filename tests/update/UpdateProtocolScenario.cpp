// SemVer, manifest form, signatures and the rules that decide whether an offer is taken.
#include "test_support.h"
#include "update/package_path.h"
#include "update/policy.h"
#include "update/release.h"
#include "update/trusted_keys.h"
#include <winrt/base.h>
#include <fstream>

using namespace dx::update;
using test::ManifestText;
using test::SigningKey;
using test::signatureFile;

namespace {
int order(const wchar_t* left, const wchar_t* right) {
    const auto a = parseVersion(left), b = parseVersion(right);
    CHECK(a && b);
    return a && b ? compareVersions(*a, *b) : 0;
}
void versions() {
    // The precedence example of semver.org.
    const wchar_t* ascending[] = {L"1.0.0-alpha", L"1.0.0-alpha.1", L"1.0.0-alpha.beta", L"1.0.0-beta",
        L"1.0.0-beta.2", L"1.0.0-beta.11", L"1.0.0-rc.1", L"1.0.0", L"1.0.1", L"1.1.0", L"2.0.0"};
    for (size_t i = 1; i < std::size(ascending); ++i) {
        CHECK(order(ascending[i - 1], ascending[i]) < 0);
        CHECK(order(ascending[i], ascending[i - 1]) > 0);
    }
    CHECK(order(L"v0.1.0-alpha.6", L"0.1.0-alpha.6") == 0);
    CHECK(order(L"0.1.0-alpha.9", L"0.1.0-alpha.10") < 0);
    CHECK(order(L"1.0.0+build.7", L"1.0.0+other") == 0);
    for (const auto* bad : {L"", L"1.0", L"01.0.0", L"1.0.0-", L"1.0.0-a..b", L"1.0.0-01",
             L"1.0.0+", L"1.0.0-a_b", L"a.b.c", L" 1.0.0"})
        CHECK(!parseVersion(bad));
    CHECK(!parseVersion(std::wstring(L"1.0.0") + L".0"));
    CHECK(parseVersion(L"v1.2.3-rc.1+x")->text() == L"1.2.3-rc.1");
    const Version large{1, 0, 0, {L"100000000000000000000000000000"}};
    const Version smaller{1, 0, 0, {L"99999999999999999999999999999"}};
    const Version padded{1, 0, 0, {L"000" + smaller.prerelease.front()}};
    CHECK(compareVersions(large, smaller) > 0);
    CHECK(compareVersions(smaller, padded) == 0);
}
void releaseTags() {
    const auto body = "1.0.0-" + std::string(122, 'a');
    const auto read = [](const std::string& field) {
        return parseReleases(R"([{"tag_name":)" + field + "}]");
    };
    const auto exact = read("\"v" + body + "\"");
    CHECK(exact && exact->size() == 1 && exact->front().version.text() == test::widen(body));
    const auto longTag = read("\"v" + body + "a\"");
    CHECK(longTag && longTag->empty());
    const auto wrongType = read("128");
    CHECK(wrongType && wrongType->empty());
}
// Only this repository's pages and files are taken, however the address is written.
void releaseAddresses() {
    const auto page = [](const std::string& url) {
        const auto read = parseReleases(R"([{"tag_name":"v1.0.0","html_url":")" + url + R"("}])");
        CHECK(read && read->size() == 1);
        return read && read->size() == 1 ? read->front().pageUrl : std::wstring(L"?");
    };
    const std::string own = "https://github.com/tstyr/Luardex/";
    for (const auto* good : {"releases/tag/v0.1.0-alpha.9", "releases/tag/v1.0.0+build.7", "releases/download/v0.1.0-alpha.9/a_b-1.zip"})
        CHECK(page(own + good) == test::widen(own + good));
    for (const auto* bad : {"", "../../other/tool/releases/tag/v1", "releases/%2e%2e/%2e%2e/other", "releases/tag/v1?next=x",
             "releases/tag/v1#x", "releases/tag/a b"})
        CHECK(page(own + bad).empty());
    CHECK(page("https://github.com/tstyr/Luardex.evil/releases/tag/v1").empty());
    CHECK(page("http://github.com/tstyr/Luardex/releases/tag/v1").empty());
}
void paths() {
    for (const auto* good : {L"Luardex.exe", L"data/a.json", L"a/b/c/d.txt"}) CHECK(safePackagePath(good));
    for (const auto* bad : {L"", L"/a", L"a/", L"a//b", L"..", L"../a", L"a/../b", L".", L"a\\b", L"C:/a",
             L"a:stream", L"CON", L"nul.txt", L"com1", L"LPT9.log", L"a.", L"a ", L" a", L"a*b", L"a?b",
             L"LUARDE~1.EXE", L"a/b/c/d/e", L"é.txt", L"a\tb"})
        CHECK(!safePackagePath(bad));
}
void forms() {
    CHECK(parseManifest(ManifestText{}.json()).manifest);
    const auto refused = [](auto change) {
        ManifestText text;
        change(text);
        const auto result = parseManifest(text.json());
        return !result.manifest && !result.error.empty();
    };
    CHECK(refused([](auto& m) { m.schemaVersion = "2"; }));
    CHECK(refused([](auto& m) { m.product = "\"other\""; }));
    CHECK(refused([](auto& m) { m.version = "\"1\""; }));
    CHECK(refused([](auto& m) { m.channel = "\"beta\""; }));
    CHECK(refused([](auto& m) { m.channel = "\"stable\""; m.version = "\"1.0.0-rc.1\""; }));
    CHECK(refused([](auto& m) { m.packageSize = "0"; }));
    CHECK(refused([](auto& m) { m.packageSize = "68000000"; }));
    CHECK(refused([](auto& m) { m.packageSize = "10.5"; }));
    CHECK(refused([](auto& m) { m.sha256 = "\"ABC\""; }));
    CHECK(refused([](auto& m) { m.files = "[]"; }));
    CHECK(refused([](auto& m) { m.sequence = "0"; }));
    CHECK(refused([](auto& m) { m.publishedAt = "\"2026-13-01T00:00:00Z\""; }));
    CHECK(refused([](auto& m) { m.expiresAt = m.publishedAt; }));
    CHECK(refused([](auto& m) { m.minimumWindowsVersion = "\"11\""; }));
    CHECK(refused([](auto& m) { m.signingKeyId = ""; }));
    const std::string digest(64, 'b');
    const auto files = [&](std::initializer_list<std::pair<const char*, const char*>> entries) {
        std::string result = "[";
        for (const auto& [path, size] : entries) {
            if (result.size() > 1) result += ',';
            result += std::string("{\"path\":\"") + path + "\",\"size\":" + size + ",\"sha256\":\"" + digest + "\"}";
        }
        return result + "]";
    };
    CHECK(refused([&](auto& m) { m.files = files({{"../evil.exe", "1"}}); }));
    CHECK(refused([&](auto& m) { m.files = files({{"a.exe", "1"}, {"A.EXE", "1"}}); }));
    CHECK(refused([&](auto& m) { m.files = files({{"a", "1"}, {"a/b", "1"}}); }));
    CHECK(refused([&](auto& m) { m.files = files({{"a", "100000000"}, {"b", "100000000"}}); }));
    CHECK(!parseManifest("").manifest);
    CHECK(!parseManifest("[]").manifest);
    CHECK(!parseManifest("\xff\xfe").manifest);
    CHECK(!parseManifest(std::string(20000, '[') + std::string(20000, ']')).manifest);
    CHECK(!parseManifest(std::string(manifestBytesLimit + 1, ' ')).manifest);
    CHECK(parseUtcTime(L"1970-01-02T00:00:00Z") == 86400);
    CHECK(!parseUtcTime(L"2026-02-30T00:00:00Z"));
}

struct Fixture {
    SigningKey previous{L"previous", 1}, current{L"current", 2}, next{L"next", 3}, stranger{L"current", 2};
    std::vector<PublicKey> keys{previous.publicKey(), current.publicKey(), next.publicKey()};
    Host host{L"x64", {10, 0, 26100}, 1, *parseUtcTime(L"2026-12-22T00:00:00Z")};
    TrustState state;
    Request request() const {
        return {*parseVersion(L"0.1.0"), Channel::preview, keys,
            {L"https://github.com/tstyr/Luardex/releases/download/"}};
    }
    Offer offer(const ManifestText& text) {
        const auto json = text.json();
        return evaluateOffer(json, signatureFile(json, {&current}), request(), host, state);
    }
};
void signatures(Fixture& f) {
    const auto json = ManifestText{}.json();
    const auto good = signatureFile(json, {&f.current});
    CHECK(evaluateOffer(json, good, f.request(), f.host, f.state).accepted());
    // One changed byte, a signature by a key of the same name, and nothing at all.
    auto tampered = json;
    tampered[tampered.find("0.2.0")] = '9';
    CHECK(evaluateOffer(tampered, good, f.request(), f.host, f.state).refusal == Refusal::untrusted);
    CHECK(evaluateOffer(json + " ", good, f.request(), f.host, f.state).refusal == Refusal::untrusted);
    CHECK(evaluateOffer(json, signatureFile(json, {&f.stranger}), f.request(), f.host, f.state).refusal ==
        Refusal::untrusted);
    for (const auto* bad : {"", "{}", "{\"signatures\":[]}", "{\"signatures\":[1]}",
             "{\"signatures\":[{\"keyId\":\"current\",\"algorithm\":\"none\",\"signature\":\"\"}]}", "not json"})
        CHECK(!evaluateOffer(json, bad, f.request(), f.host, f.state).accepted());
    // A tampered manifest is refused before its content is judged.
    CHECK(evaluateOffer("{", good, f.request(), f.host, f.state).refusal == Refusal::untrusted);
    // signingKeyId must be among the signatures.
    ManifestText other;
    other.signingKeyId = "\"next\"";
    CHECK(f.offer(other).refusal == Refusal::untrusted);
    // A rotation release carries both signatures; a client that knows only the older key accepts it.
    const auto both = other.json();
    const std::vector<PublicKey> older{f.current.publicKey()};
    auto request = f.request();
    request.keys = older;
    CHECK(evaluateOffer(both, signatureFile(both, {&f.next, &f.current}), request, f.host, f.state).accepted());
    // No production key is compiled in yet, so nothing can verify there.
    CHECK(!updatesCanBeApplied());
    request.keys = productionKeys();
    CHECK(evaluateOffer(json, good, request, f.host, f.state).refusal == Refusal::untrusted);
}
void rules(Fixture& f) {
    const auto refusal = [&](auto change) {
        ManifestText text;
        change(text);
        return f.offer(text).refusal;
    };
    CHECK(refusal([](auto&) {}) == Refusal::none);
    CHECK(refusal([](auto& m) { m.channel = "\"nightly\""; }) == Refusal::channel);
    CHECK(refusal([](auto& m) { m.channel = "\"stable\""; }) == Refusal::none);
    CHECK(refusal([](auto& m) { m.architecture = "\"arm64\""; }) == Refusal::architecture);
    CHECK(refusal([](auto& m) { m.packageUrl = "\"https://example.com/a.zip\""; }) == Refusal::untrustedUrl);
    CHECK(refusal([](auto& m) {
        m.packageUrl = "\"https://github.com/tstyr/Luardex/releases/download/../../x.zip\"";
    }) == Refusal::untrustedUrl);
    CHECK(refusal([](auto& m) {
        m.packageUrl = "\"http://github.com/tstyr/Luardex/releases/download/v1/x.zip\"";
    }) == Refusal::untrustedUrl);
    CHECK(refusal([](auto& m) { m.publishedAt = "\"2027-01-01T00:00:00Z\""; }) == Refusal::notYetValid);
    CHECK(refusal([](auto& m) { m.expiresAt = "\"2026-12-21T00:00:00Z\""; }) == Refusal::expired);
    CHECK(refusal([](auto& m) { m.minimumUpdaterVersion = "2"; }) == Refusal::updaterTooOld);
    CHECK(refusal([](auto& m) { m.minimumWindowsVersion = "\"10.0.30000\""; }) == Refusal::windowsTooOld);
    CHECK(refusal([](auto& m) { m.version = "\"0.1.0\""; }) == Refusal::notNewer);
    CHECK(refusal([](auto& m) { m.version = "\"0.0.9\""; }) == Refusal::notNewer);
    CHECK(refusal([](auto& m) { m.version = "\"0.1.0-rc.1\""; }) == Refusal::notNewer);
    for (int i = 0; i <= static_cast<int>(Refusal::notNewer); ++i)
        CHECK(!refusalText(static_cast<Refusal>(i)).empty());
    CHECK(currentHost().windows[2] > 0 && currentHost().now > 1'700'000'000);
}
void replayAndRevocation(Fixture& f) {
    ManifestText first;
    const auto accepted = f.offer(first);
    rememberOffer(accepted, f.keys, f.state);
    CHECK(f.state.highest[static_cast<size_t>(Channel::preview)].sequence == 100);
    CHECK(f.offer(first).accepted()); // The same manifest again is not a replay.
    ManifestText older = first;
    older.sequence = "99";
    CHECK(f.offer(older).refusal == Refusal::replayed);
    ManifestText forked = first;
    forked.version = "\"0.3.0\"";
    CHECK(f.offer(forked).refusal == Refusal::replayed);
    ManifestText otherChannel = older;
    otherChannel.channel = "\"stable\"";
    CHECK(f.offer(otherChannel).accepted());
    // A refused offer records nothing.
    ManifestText expired = first;
    expired.sequence = "500";
    expired.expiresAt = "\"2026-12-21T00:00:00Z\"";
    rememberOffer(f.offer(expired), f.keys, f.state);
    CHECK(f.state.highest[static_cast<size_t>(Channel::preview)].sequence == 100);

    // The current key revokes the previous one, but cannot revoke a later one or itself.
    ManifestText revoking = first;
    revoking.sequence = "101";
    revoking.extra = ",\"revokedKeyIds\":[\"previous\",\"next\",\"current\",\"unknown\"]";
    rememberOffer(f.offer(revoking), f.keys, f.state);
    CHECK(f.state.revokedKeys == std::vector<std::wstring>{L"previous"});
    ManifestText byPrevious = first;
    byPrevious.sequence = "102";
    byPrevious.signingKeyId = "\"previous\"";
    const auto json = byPrevious.json();
    CHECK(evaluateOffer(json, signatureFile(json, {&f.previous}), f.request(), f.host, f.state).refusal ==
        Refusal::untrusted);
}
// A leaked key can sign the highest number there is. Its revocation must still arrive.
void revocationAfterLeak(const Fixture& f) {
    const auto preview = static_cast<size_t>(Channel::preview), stable = static_cast<size_t>(Channel::stable);
    const auto signedBy = [&](const ManifestText& text, const SigningKey& key, const TrustState& state) {
        const auto json = text.json();
        return evaluateOffer(json, signatureFile(json, {&key}), f.request(), f.host, state);
    };
    TrustState state;
    ManifestText leaked;
    leaked.sequence = "9007199254740991";
    leaked.signingKeyId = "\"previous\"";
    for (const char* channel : {"\"preview\"", "\"stable\""}) {
        leaked.channel = channel;
        const auto offer = signedBy(leaked, f.previous, state);
        CHECK(offer.accepted());
        rememberOffer(offer, f.keys, state);
    }
    CHECK(state.highest[preview].sequence == 9007199254740991 && state.highest[stable].sequence == 9007199254740991);

    // Without a revocation, or by a key that may not revoke, the record holds.
    ManifestText plain;
    CHECK(signedBy(plain, f.current, state).refusal == Refusal::replayed);
    CHECK(!rememberRevocations(signedBy(plain, f.current, state), f.keys, state));
    ManifestText backwards = leaked;
    backwards.extra = ",\"revokedKeyIds\":[\"current\",\"previous\"]";
    CHECK(!rememberRevocations(signedBy(backwards, f.previous, state), f.keys, state));
    ManifestText revoking;
    revoking.extra = ",\"revokedKeyIds\":[\"previous\"]";
    const auto json = revoking.json();
    CHECK(!rememberRevocations(evaluateOffer(json, signatureFile(json, {&f.stranger}), f.request(), f.host, state),
        f.keys, state));
    CHECK(state.revokedKeys.empty() && state.highest[preview].sequence == 9007199254740991);

    // Refused by its number, it still revokes; then it is judged again and taken.
    const auto refused = signedBy(revoking, f.current, state);
    CHECK(refused.refusal == Refusal::replayed);
    CHECK(rememberRevocations(refused, f.keys, state));
    CHECK(state.revokedKeys == std::vector<std::wstring>{L"previous"});
    CHECK(state.highest[preview].sequence == 100 && state.highest[stable].sequence == 100);
    const auto taken = signedBy(revoking, f.current, state);
    CHECK(taken.accepted());
    rememberOffer(taken, f.keys, state);
    CHECK(state.highest[preview].sequence == 100);

    // The leaked key is out, an older manifest is refused again, and the same revocation forgets nothing more.
    CHECK(signedBy(leaked, f.previous, state).refusal == Refusal::untrusted);
    ManifestText older = revoking;
    older.sequence = "99";
    CHECK(signedBy(older, f.current, state).refusal == Refusal::replayed);
    CHECK(!rememberRevocations(signedBy(older, f.current, state), f.keys, state));
    CHECK(state.highest[preview].sequence == 100);

    // An expired manifest installs nothing, and its revocation counts all the same. Whoever shows it holds no key,
    // so it must not open the way for manifests older than itself, on its own channel or another one.
    TrustState fresh;
    fresh.highest[preview] = fresh.highest[stable] = {3000, L"another"};
    fresh.highest[static_cast<size_t>(Channel::nightly)] = {50, L"lower"};
    ManifestText expired = revoking;
    expired.sequence = "2000";
    expired.expiresAt = "\"2026-12-21T00:00:00Z\"";
    const auto late = signedBy(expired, f.current, fresh);
    CHECK(late.refusal == Refusal::expired && rememberRevocations(late, f.keys, fresh));
    CHECK(fresh.highest[preview].sequence == 2000 && fresh.highest[stable].sequence == 2000);
    CHECK(fresh.highest[static_cast<size_t>(Channel::nightly)].sequence == 50); // Never raised.
    ManifestText genuine;
    genuine.sequence = "1000";
    CHECK(signedBy(genuine, f.current, fresh).refusal == Refusal::replayed);
    genuine.channel = "\"stable\"";
    CHECK(signedBy(genuine, f.current, fresh).refusal == Refusal::replayed);

    // The leaked key may have used the very number of the manifest that revokes it.
    TrustState same;
    same.highest[preview] = {100, L"another"};
    const auto equal = signedBy(revoking, f.current, same);
    CHECK(equal.refusal == Refusal::replayed && rememberRevocations(equal, f.keys, same));
    CHECK(signedBy(revoking, f.current, same).accepted());

    // Signed by the right key, but naming one that did not sign: nothing of it is believed.
    TrustState untouched;
    untouched.highest[preview] = {3000, L"another"};
    ManifestText misnamed = revoking;
    misnamed.signingKeyId = "\"next\"";
    const auto misled = signedBy(misnamed, f.current, untouched);
    CHECK(misled.manifest && misled.refusal == Refusal::untrusted);
    CHECK(!rememberRevocations(misled, f.keys, untouched));
    CHECK(untouched.revokedKeys.empty() && untouched.highest[preview].sequence == 3000);
}
// A leaked key leaves the list of trusted keys as its id and generation, without its value.
void retiredKey(const Fixture& f) {
    auto keys = f.keys;
    for (auto& key : keys) if (key.id == L"previous") key.x = key.y = {};
    auto request = f.request();
    request.keys = keys;
    TrustState state;
    state.highest[static_cast<size_t>(Channel::preview)] = {9007199254740991, L"leaked"};
    ManifestText leaked;
    leaked.signingKeyId = "\"previous\"";
    auto json = leaked.json();
    CHECK(evaluateOffer(json, signatureFile(json, {&f.previous}), request, f.host, {}).refusal == Refusal::untrusted);
    ManifestText revoking;
    revoking.extra = ",\"revokedKeyIds\":[\"previous\"]";
    json = revoking.json();
    const auto offer = evaluateOffer(json, signatureFile(json, {&f.current}), request, f.host, state);
    CHECK(offer.refusal == Refusal::replayed && rememberRevocations(offer, keys, state));
    CHECK(evaluateOffer(json, signatureFile(json, {&f.current}), request, f.host, state).accepted());
}
void stored(const test::fs::path& root, const Fixture& f) {
    const auto folder = test::freshDirectory(root, "trust");
    const auto file = folder / L"trust.state";
    const auto fresh = loadTrustState(file);
    CHECK(fresh && !fresh->highest[1].sequence);
    CHECK(saveTrustState(file, f.state));
    const auto loaded = loadTrustState(file);
    CHECK(loaded && loaded->revokedKeys == f.state.revokedKeys &&
        loaded->highest[1].sequence == f.state.highest[1].sequence &&
        loaded->highest[1].sha256 == f.state.highest[1].sha256);
    // A damaged record must not read as "nothing seen yet".
    for (const char* bad : {"", "junk", "luardex-update-trust 1\nseen 1 5", "luardex-update-trust 1\nseen 9 5 x\nend\n"}) {
        std::ofstream(file, std::ios::binary) << bad;
        CHECK(!loadTrustState(file));
    }
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    winrt::init_apartment();
    versions();
    releaseTags();
    releaseAddresses();
    paths();
    forms();
    Fixture fixture;
    signatures(fixture);
    rules(fixture);
    replayAndRevocation(fixture);
    revocationAfterLeak(fixture);
    retiredKey(fixture);
    stored(argv[1], fixture);
    std::printf("%d failure(s)\n", test::failures);
    return test::failures ? 1 : 0;
}
