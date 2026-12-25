#include "update/policy.h"
#include <windows.h>
#include <algorithm>
#include <ctime>

namespace dx::update {
Host currentHost() {
    Host host;
    host.now = _time64(nullptr);
    // GetVersionEx answers for the manifest of the program; this answers for the system.
    using Query = LONG(WINAPI*)(OSVERSIONINFOW*);
    const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW version{sizeof(version)};
    if (query && query(&version) == 0)
        host.windows = {version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber};
    return host;
}
bool allowedPackageUrl(std::wstring_view url, const std::vector<std::wstring>& prefixes) {
    for (const auto& prefix : prefixes) {
        if (prefix.empty() || !url.starts_with(prefix)) continue;
        const auto rest = url.substr(prefix.size());
        // No query, fragment or escape, and no way back up from the prefix.
        return !rest.empty() && rest.find(L"..") == std::wstring_view::npos &&
            std::all_of(rest.begin(), rest.end(), [](wchar_t c) {
                return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                    std::wstring_view(L"._+-/").find(c) != std::wstring_view::npos;
            });
    }
    return false;
}
Offer evaluateOffer(std::string_view bytes, std::string_view signatureFile, const Request& request,
    const Host& host, const TrustState& state) {
    Offer offer;
    const auto verification = verifyManifest(bytes, signatureFile, request.keys, state.revokedKeys);
    if (!verification.valid) { offer.detail = verification.error; return offer; }
    auto parsed = parseManifest(bytes);
    const auto refuse = [&](Refusal refusal, std::wstring detail = {}) {
        offer.refusal = refusal;
        offer.detail = std::move(detail);
        return offer;
    };
    if (!parsed.manifest) return refuse(Refusal::malformed, parsed.error);
    offer.manifest = std::move(parsed.manifest);
    offer.digest = sha256Hex(bytes);
    offer.generation = verification.generation;
    const Manifest& manifest = *offer.manifest;
    if (std::find(verification.named.begin(), verification.named.end(), manifest.signingKeyId) ==
        verification.named.end()) return refuse(Refusal::untrusted, L"signingKeyId has no signature");
    if (offer.digest.empty()) return refuse(Refusal::malformed, L"the manifest could not be hashed");
    if (manifest.channel > request.channel) return refuse(Refusal::channel);
    if (manifest.architecture != host.architecture) return refuse(Refusal::architecture);
    if (!allowedPackageUrl(manifest.packageUrl, request.urlPrefixes)) return refuse(Refusal::untrustedUrl);
    if (manifest.publishedAt > host.now + clockTolerance) return refuse(Refusal::notYetValid);
    if (manifest.expiresAt <= host.now) return refuse(Refusal::expired);
    if (manifest.minimumUpdaterVersion > host.updater) return refuse(Refusal::updaterTooOld);
    if (manifest.minimumWindowsVersion > host.windows) return refuse(Refusal::windowsTooOld);
    const Seen& seen = state.highest[static_cast<size_t>(manifest.channel)];
    // An older manifest sent again, or a second one under the number of an accepted one.
    if (manifest.sequence < seen.sequence || (manifest.sequence == seen.sequence && seen.sequence &&
            offer.digest != seen.sha256)) return refuse(Refusal::replayed);
    if (compareVersions(manifest.version, request.installed) <= 0) return refuse(Refusal::notNewer);
    return refuse(Refusal::none);
}
bool rememberRevocations(const Offer& offer, std::span<const PublicKey> keys, TrustState& state) {
    if (!offer.manifest || offer.refusal == Refusal::untrusted || offer.refusal == Refusal::malformed) return false;
    bool learned = false;
    for (const auto& id : offer.manifest->revokedKeyIds) {
        const auto key = std::find_if(keys.begin(), keys.end(), [&](const PublicKey& k) { return k.id == id; });
        // Only an earlier key can be revoked, so that a leaked old one cannot revoke its successors.
        if (key == keys.end() || key->generation >= offer.generation) continue;
        if (std::find(state.revokedKeys.begin(), state.revokedKeys.end(), id) != state.revokedKeys.end()) continue;
        state.revokedKeys.push_back(id);
        learned = true;
    }
    // As far back as the manifest that told of it, not to nothing: a genuine older one must stay refused.
    if (learned) for (auto& seen : state.highest)
        if (seen.sequence >= offer.manifest->sequence) seen = {offer.manifest->sequence, offer.digest};
    return learned;
}
void rememberOffer(const Offer& offer, std::span<const PublicKey> keys, TrustState& state) {
    // A manifest that verified and was merely not newer still moves the record forward.
    if (!offer.manifest || (offer.refusal != Refusal::none && offer.refusal != Refusal::notNewer)) return;
    rememberRevocations(offer, keys, state);
    Seen& seen = state.highest[static_cast<size_t>(offer.manifest->channel)];
    if (offer.manifest->sequence > seen.sequence) seen = {offer.manifest->sequence, offer.digest};
}
std::wstring refusalText(Refusal refusal) {
    switch (refusal) {
    case Refusal::none: return L"更新できます";
    case Refusal::untrusted: return L"更新情報の署名を確認できません";
    case Refusal::malformed: return L"更新情報の形式が正しくありません";
    case Refusal::channel: return L"選んでいる更新チャンネルの対象外です";
    case Refusal::architecture: return L"この PC の種類に対応していません";
    case Refusal::untrustedUrl: return L"許可していない配布元が指定されています";
    case Refusal::expired: return L"更新情報の有効期限が切れています";
    case Refusal::notYetValid: return L"更新情報の日時が先です。PC の時刻を確認してください";
    case Refusal::updaterTooOld: return L"この更新にはインストーラーでの更新が必要です";
    case Refusal::windowsTooOld: return L"この更新には新しい Windows が必要です";
    case Refusal::replayed: return L"確認済みより古い更新情報のため使いません";
    case Refusal::notNewer: return L"最新の版を使っています";
    }
    return {};
}
}
