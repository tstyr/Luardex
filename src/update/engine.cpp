#include "update/engine.h"
#include "core/storage.h"
#include "update/files.h"
#include "update/release.h"
#include <windows.h>
#include <algorithm>
#include <ctime>

namespace dx::update {
namespace fs = std::filesystem;
namespace {
struct Fetched {
    HttpResult result;
    std::string body;
};
Fetched fetch(Environment& environment, const std::wstring& url, unsigned long long limit,
    const std::wstring& etag = {}) {
    Fetched fetched;
    fetched.result = environment.transport->get({url, etag, limit},
        [&](const char* data, size_t size, unsigned long long) { fetched.body.append(data, size); return true; },
        environment.cancel);
    return fetched;
}
// The release list, from the server or, when it says nothing changed, from the copy kept of it.
std::optional<std::string> releaseList(Environment& environment, std::wstring& message) {
    const auto cache = environment.data / L"update-releases.json";
    const auto stateFile = environment.data / L"update-releases.state";
    const auto kept = readRecord(stateFile);
    const auto value = [&](const char* key) {
        const auto found = kept.values.find(key);
        return found == kept.values.end() ? std::wstring{} : found->second;
    };
    const long long retryAt = _wtoi64(value("retryAt").c_str());
    // Waiting out a rate limit costs no request. A wait longer than a day is not believed.
    if (retryAt > environment.host.now && retryAt < environment.host.now + 86400) {
        message = httpFailureText({HttpFailure::rateLimited});
        return std::nullopt;
    }
    auto cached = readSmallFile(cache, releaseListLimit);
    const bool usable = cached && value("source") == environment.releases;
    auto fetched = fetch(environment, environment.releases, releaseListLimit, usable ? value("etag") : L"");
    if (fetched.result.notModified() && usable) return cached;
    if (fetched.result.ok()) {
        if (atomicWrite(cache, fetched.body))
            writeRecord(stateFile, {{"etag", fetched.result.etag}, {"source", environment.releases}});
        return fetched.body;
    }
    if (fetched.result.failure == HttpFailure::rateLimited)
        writeRecord(stateFile, {{"etag", value("etag")}, {"source", value("source")},
            {"retryAt", std::to_wstring(fetched.result.retryAt)}});
    message = httpFailureText(fetched.result.failure == HttpFailure::none
        ? HttpResult{HttpFailure::status, fetched.result.status} : fetched.result);
    return std::nullopt;
}
fs::path offerFile(const Layout& layout) { return layout.updates() / L"offer.json"; }
fs::path offerSignature(const Layout& layout) { return layout.updates() / L"offer.json.sig"; }
fs::path trustFile(const Environment& environment) { return environment.data / L"update-trust.state"; }
Request requestOf(const Environment& environment) {
    return {environment.installed, loadPreferences(environment.data).channel, environment.keys, environment.urlPrefixes};
}
// Fetches and verifies the manifest of a release, and keeps it for the download and the apply.
void offer(Environment& environment, const Release& release, Status& status) {
    if (environment.keys.empty()) {
        status.message = L"署名の鍵が未設定のため、自動更新は使えません。配布ページから入手してください";
        return;
    }
    if (environment.layout.root.empty() || !readInstallation(environment.layout)) {
        status.message = L"ポータブル版は自動で更新できません。配布ページから入手してください";
        return;
    }
    if (release.manifestUrl.empty() || release.signatureUrl.empty()) {
        status.message = L"このリリースには更新情報がありません。配布ページから入手してください";
        return;
    }
    const auto manifest = fetch(environment, release.manifestUrl, manifestBytesLimit);
    const auto signature = manifest.result.ok()
        ? fetch(environment, release.signatureUrl, 8 * 1024) : Fetched{manifest.result, {}};
    if (!signature.result.ok()) {
        status.message = httpFailureText(signature.result);
        return;
    }
    auto trust = loadTrustState(trustFile(environment));
    if (!trust) {
        status.message = L"更新の記録が壊れています。インストーラーの修復を実行してください";
        return;
    }
    auto verified = evaluateOffer(manifest.body, signature.body, requestOf(environment), environment.host, *trust);
    if (rememberRevocations(verified, environment.keys, *trust)) {
        // Kept whatever becomes of this offer, which is then judged by the new record.
        if (!saveTrustState(trustFile(environment), *trust)) {
            status.message = L"更新情報を保存できません";
            return;
        }
        verified = evaluateOffer(manifest.body, signature.body, requestOf(environment), environment.host, *trust);
    }
    if (!verified.accepted()) {
        status.message = refusalText(verified.refusal);
        return;
    }
    // The signed version has to be the one of the release it came with.
    if (compareVersions(verified.manifest->version, release.version) != 0) {
        status.message = L"更新情報の版がリリースと一致しません";
        return;
    }
    rememberOffer(verified, environment.keys, *trust);
    if (!saveTrustState(trustFile(environment), *trust) || !makeDirectories(environment.layout.updates()) ||
        !atomicWrite(offerFile(environment.layout), manifest.body) ||
        !atomicWrite(offerSignature(environment.layout), signature.body)) {
        status.message = L"更新情報を保存できません";
        return;
    }
    status.installable = true;
}
}
void publish(Environment& environment, const Status& status) {
    if (!saveStatus(environment.data, status)) log(L"Update status not saved");
    if (environment.report) environment.report(status);
}
Status checkForUpdate(Environment& environment) {
    Status status = loadStatus(environment.data);
    status.current = environment.installed.text();
    status.received = status.total = 0;
    status.message.clear();
    status.state = State::checking;
    const auto installation = environment.layout.root.empty() ? std::nullopt : readInstallation(environment.layout);
    status.previous = installation ? installation->previous : std::wstring{};
    publish(environment, status);
    // A failure keeps what the last successful check found.
    const auto fail = [&](const std::wstring& message) {
        status.state = State::failed;
        status.message = message;
        publish(environment, status);
        return status;
    };
    std::wstring message;
    const auto body = releaseList(environment, message);
    if (!body) return fail(message);
    const auto releases = parseReleases(*body);
    if (!releases) return fail(L"配布元の応答を読めません");
    status.checkedAt = environment.host.now;
    status.installable = false;
    status.notes.clear(); status.releaseUrl.clear(); status.latest.clear();
    const auto newest = newestRelease(*releases, loadPreferences(environment.data).channel);
    if (newest) {
        status.latest = newest->version.text();
        status.notes = newest->notes;
        status.releaseUrl = newest->pageUrl;
    }
    if (!newest || compareVersions(newest->version, environment.installed) <= 0) {
        status.state = State::idle;
        status.message = L"最新の版を使っています";
    } else {
        status.state = State::available;
        offer(environment, *newest, status);
    }
    publish(environment, status);
    return status;
}
Offer storedOffer(const Environment& environment) {
    Offer none;
    const auto manifest = readSmallFile(offerFile(environment.layout), manifestBytesLimit);
    const auto signature = readSmallFile(offerSignature(environment.layout), 8 * 1024);
    const auto trust = loadTrustState(trustFile(environment));
    if (!manifest || !signature || !trust) return none;
    return evaluateOffer(*manifest, *signature, requestOf(environment), environment.host, *trust);
}
Status downloadUpdate(Environment& environment) {
    Status status = loadStatus(environment.data);
    status.current = environment.installed.text();
    status.message.clear();
    const auto fail = [&](State state, const std::wstring& message) {
        status.state = state;
        status.message = message;
        status.received = status.total = 0;
        publish(environment, status);
        return status;
    };
    const auto offered = storedOffer(environment);
    if (!offered.accepted()) return fail(State::failed, refusalText(offered.refusal));
    const Manifest& manifest = *offered.manifest;
    const auto name = manifest.version.text();
    if (!versionName(name)) return fail(State::failed, L"版の番号が使えません");
    const auto& layout = environment.layout;
    const auto partial = layout.download() / L"package.partial";
    const auto staged = layout.staging() / name;
    std::wstring error;
    // A check after the download finds the same offer again. What was staged for it is used as it is, so that it
    // is neither fetched twice nor lost when the network is gone. The file list was written last.
    const auto kept = noReparsePoints(layout.root, staged) ? readFileList(staged) : std::nullopt;
    if (kept && kept->size() == manifest.files.size() && verifyFiles(staged, manifest.files, error)) {
        status.state = State::ready;
        status.received = status.total = 0;
        publish(environment, status);
        return status;
    }
    if (!noReparsePoints(layout.root, layout.download()) || !noReparsePoints(layout.root, layout.staging()) ||
        !removeTree(layout.download()) || !removeTree(layout.staging()) ||
        !makeDirectories(layout.download()) || !makeDirectories(layout.staging()))
        return fail(State::failed, L"ダウンロード先を用意できません");
    unsigned long long unpacked = 0;
    for (const auto& file : manifest.files) unpacked += file.size;
    ULARGE_INTEGER available{};
    if (GetDiskFreeSpaceExW(layout.updates().c_str(), &available, nullptr, nullptr) &&
        available.QuadPart < manifest.packageSize + unpacked + 16ull * 1024 * 1024)
        return fail(State::failed, L"空き容量が足りません");

    status.state = State::downloading;
    status.total = manifest.packageSize;
    status.received = 0;
    publish(environment, status);
    HANDLE file = CreateFileW(partial.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail(State::failed, L"ダウンロード先にファイルを作れません");
    ULONGLONG reported = GetTickCount64();
    HttpResult result;
    // Written as it arrives, so the package is never held in memory.
    try {
        result = environment.transport->get({manifest.packageUrl, {}, manifest.packageSize},
            [&](const char* data, size_t size, unsigned long long) {
                reach(environment.fault, "download");
                DWORD written{};
                if (!WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) || written != size) return false;
                status.received += size;
                if (GetTickCount64() - reported >= 200) { reported = GetTickCount64(); publish(environment, status); }
                return true;
            }, environment.cancel);
    } catch (...) {
        CloseHandle(file);
        throw;
    }
    const bool flushed = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    if (result.failure == HttpFailure::cancelled) {
        DeleteFileW(partial.c_str());
        return fail(State::available, httpFailureText(result));
    }
    if (!result.ok() || !flushed) {
        DeleteFileW(partial.c_str());
        return fail(State::failed, result.ok() ? L"ダウンロードを保存できません" : httpFailureText(result));
    }
    status.state = State::verifying;
    publish(environment, status);
    reach(environment.fault, "verify");
    if (status.received != manifest.packageSize || sha256File(partial) != manifest.sha256) {
        DeleteFileW(partial.c_str());
        return fail(State::failed, L"ダウンロードした内容が更新情報と一致しません");
    }
    status.state = State::staging;
    publish(environment, status);
    if (!extractPackage(partial, manifest.files, staged, error, environment.fault) ||
        !writeFileList(staged, manifest.files) || !verifyFiles(staged, manifest.files, error)) {
        removeTree(layout.staging());
        DeleteFileW(partial.c_str());
        return fail(State::failed, error.empty() ? L"展開した内容を保存できません" : error);
    }
    DeleteFileW(partial.c_str());
    reach(environment.fault, "staged");
    status.state = State::ready;
    status.received = status.total = 0;
    publish(environment, status);
    return status;
}
}
