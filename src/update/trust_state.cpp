#include "update/trust_state.h"
#include "core/storage.h"
#include "update/files.h"
#include "update/manifest.h"
#include <windows.h>
#include <sstream>

namespace dx::update {
namespace {
constexpr char header[] = "luardex-update-trust 1";
}
// A line each: "seen <channel> <sequence> <sha256>" and "revoked <key id>", then "end".
std::optional<TrustState> loadTrustState(const std::filesystem::path& path) {
    const auto bytes = readSmallFile(path, 16 * 1024);
    if (!bytes) {
        // Only a file that is not there is a first run.
        if (!fileExists(path) && (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND))
            return TrustState{};
        return std::nullopt;
    }
    std::istringstream input(*bytes);
    std::string line;
    if (!std::getline(input, line) || line != header) return std::nullopt;
    TrustState state;
    while (std::getline(input, line)) {
        if (line == "end") return state;
        std::istringstream fields(line);
        std::string kind, extra;
        fields >> kind;
        if (kind == "seen") {
            unsigned channel{};
            Seen seen;
            std::string digest;
            if (!(fields >> channel >> seen.sequence >> digest) || channel >= state.highest.size() || (fields >> extra))
                return std::nullopt;
            seen.sha256.assign(digest.begin(), digest.end());
            if (!lowerHexDigest(seen.sha256)) return std::nullopt;
            state.highest[channel] = std::move(seen);
        } else if (kind == "revoked") {
            std::string id;
            if (!(fields >> id) || (fields >> extra)) return std::nullopt;
            state.revokedKeys.emplace_back(id.begin(), id.end());
        } else return std::nullopt;
    }
    return std::nullopt; // Cut off before "end".
}
bool saveTrustState(const std::filesystem::path& path, const TrustState& state) {
    std::string bytes = std::string(header) + '\n';
    const auto narrow = [](const std::wstring& text) {
        std::string result;
        for (const wchar_t c : text) result += static_cast<char>(c);
        return result;
    };
    for (size_t i = 0; i < state.highest.size(); ++i)
        if (state.highest[i].sequence)
            bytes += "seen " + std::to_string(i) + ' ' + std::to_string(state.highest[i].sequence) + ' ' +
                narrow(state.highest[i].sha256) + '\n';
    for (const auto& id : state.revokedKeys) {
        // Ids come from the trusted list, which holds ASCII names without spaces.
        if (id.empty() || id.find(L' ') != std::wstring::npos) return false;
        bytes += "revoked " + narrow(id) + '\n';
    }
    bytes += "end\n";
    return atomicWrite(path, bytes);
}
}
