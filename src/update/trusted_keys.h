#pragma once
#include "update/signature.h"

namespace dx::update {
// Public keys of the release signing keys. None has been issued yet, so a build from this source
// reports new versions and installs none of them (updatesCanBeApplied). The private half never
// enters the repository; docs/distribution.md says how a key is added here and rotated. A leaked key keeps
// its line, with zeros for its value (PublicKey::retired).
inline std::span<const PublicKey> productionKeys() {
    return {};
}
inline bool updatesCanBeApplied() { return !productionKeys().empty(); }
}
