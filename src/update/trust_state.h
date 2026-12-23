#pragma once
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dx::update {
struct Seen {
    unsigned long long sequence{};
    std::wstring sha256;
};
// What has to outlast a restart for an old manifest or a revoked key to stay refused.
struct TrustState {
    std::array<Seen, 3> highest{}; // By channel.
    std::vector<std::wstring> revokedKeys;
};
// A missing file is a fresh state. An unreadable or damaged one is nullopt: the record must not be
// forgotten silently, so no update is applied until the installer's repair resets it.
std::optional<TrustState> loadTrustState(const std::filesystem::path& path);
bool saveTrustState(const std::filesystem::path& path, const TrustState& state);
}
