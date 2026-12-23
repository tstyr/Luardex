#pragma once
// Checking for, fetching and staging an update. Applying it is in apply.h.
#include "update/http.h"
#include "update/layout.h"
#include "update/package.h"
#include "update/policy.h"
#include "update/state.h"

namespace dx::update {
inline constexpr wchar_t releaseListUrl[] = L"https://api.github.com/repos/tstyr/Luardex/releases?per_page=20";
inline constexpr wchar_t releaseDownloadPrefix[] = L"https://github.com/tstyr/Luardex/releases/download/";

struct Environment {
    Layout layout;              // Empty root: a portable copy, which checks but cannot apply.
    std::filesystem::path data; // The data profile directory.
    bool development{};         // Which profile that is.
    Version installed;
    std::span<const PublicKey> keys;
    std::wstring releases{releaseListUrl};
    std::vector<std::wstring> urlPrefixes{releaseDownloadPrefix};
    Transport* transport{};
    Host host;
    HANDLE cancel{};            // An event that stops the work when set; may be null.
    Fault fault;
    std::function<void(const Status&)> report;
};
// Saves and reports a status.
void publish(Environment& environment, const Status& status);
// Looks for a newer release and, where it can be applied, verifies its manifest. Downloads nothing else.
Status checkForUpdate(Environment& environment);
// Downloads the package of the verified offer and unpacks it into the staging directory.
Status downloadUpdate(Environment& environment);
// The offer stored by the last successful check, verified again.
Offer storedOffer(const Environment& environment);
}
