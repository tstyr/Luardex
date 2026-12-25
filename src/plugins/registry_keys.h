#pragma once
#include "update/signature.h"

namespace dx {
// Public keys that the list of published plugins may be signed with. They are apart from the keys of the
// updates (update/trusted_keys.h), so that who may name plugins cannot also replace the application. None has
// been issued yet, so a build from this source uses no list at all. docs/plugin-registry.md says how a key is
// added here; its private half never enters the repository. A key that leaked stays in this list, with zeros
// for its value (PublicKey::retired): only the revocation of a key that is listed here is recorded.
inline std::span<const update::PublicKey> pluginRegistryKeys() {
    return {};
}
}
