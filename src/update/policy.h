#pragma once
#include "update/manifest.h"
#include "update/signature.h"
#include "update/trust_state.h"

namespace dx::update {
// Raised when a manifest needs something that an earlier updater cannot do.
inline constexpr int updaterProtocol = 1;
// How far ahead of this PC's clock a manifest may have been published.
inline constexpr long long clockTolerance = 24 * 3600;

enum class Refusal {
    none, untrusted, malformed, channel, architecture, untrustedUrl, expired, notYetValid,
    updaterTooOld, windowsTooOld, replayed, notNewer
};
struct Host {
    std::wstring architecture{L"x64"};
    std::array<unsigned, 3> windows{};
    int updater{updaterProtocol};
    long long now{};
};
Host currentHost();
struct Request {
    Version installed;
    Channel channel{Channel::preview};
    std::span<const PublicKey> keys;
    std::vector<std::wstring> urlPrefixes; // A package is downloaded from below one of these only.
};
struct Offer {
    Refusal refusal{Refusal::untrusted};
    std::wstring detail;
    std::optional<Manifest> manifest; // Set once the signature and the form are good.
    std::wstring digest;              // SHA-256 of the manifest file.
    unsigned generation{};
    bool accepted() const { return refusal == Refusal::none; }
};
// The signature is checked before anything in the manifest is read.
Offer evaluateOffer(std::string_view manifest, std::string_view signatureFile, const Request& request,
    const Host& host, const TrustState& state);
// Records the keys that a verified manifest revokes, even one refused for another reason, and tells whether there
// was a new one. The leaked key may have signed the highest number there is, which would refuse every later
// manifest and so the revocation itself. What was seen therefore goes back to the number of this manifest on
// every channel, and no further: numbers grow over all channels, so what was published before stays refused.
bool rememberRevocations(const Offer& offer, std::span<const PublicKey> keys, TrustState& state);
// Records an accepted offer: nothing older than it is taken again, and the keys it revoked stay revoked.
void rememberOffer(const Offer& offer, std::span<const PublicKey> keys, TrustState& state);
bool allowedPackageUrl(std::wstring_view url, const std::vector<std::wstring>& prefixes);
// For the user, in Japanese.
std::wstring refusalText(Refusal refusal);
}
