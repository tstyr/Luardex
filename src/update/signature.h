#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dx::update {
// SHA-256 tells that bytes are the ones that were named. Who named them is what the signature tells.
class Sha256 {
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    void add(const void* data, size_t size);
    // Lower case hexadecimal; empty if any step failed.
    std::wstring finish();
private:
    void* hash_{};
    bool failed_{};
};
std::wstring sha256Hex(std::string_view bytes);
// Reads in pieces. Empty if the file cannot be read.
std::wstring sha256File(const std::filesystem::path& path);

// An ECDSA P-256 public key that the client trusts.
struct PublicKey {
    std::wstring id;
    unsigned generation{}; // A manifest signed by a later generation may revoke an earlier one, not the reverse.
    std::array<std::uint8_t, 32> x{}, y{};
    // A leaked key keeps its id and generation, so that its revocation is still understood, and loses its value.
    bool retired() const { return x == decltype(x){} && y == decltype(y){}; }
};
struct Verification {
    bool valid{};
    unsigned generation{};          // The latest generation among the keys that verified.
    std::vector<std::wstring> named; // Every key id the signature file names.
    std::wstring error;
};
// The signature file is {"signatures":[{"keyId":..,"algorithm":"ecdsa-p256-sha256","signature":base64}]}.
// Each signature is r then s (64 bytes) over the SHA-256 of the manifest file's bytes, exactly as
// downloaded: nothing is parsed or rewritten first. One trusted key that was not revoked is enough,
// so that a release signed by the old and the new key is accepted on both sides of a rotation.
Verification verifyManifest(std::string_view manifest, std::string_view signatureFile,
    std::span<const PublicKey> keys, const std::vector<std::wstring>& revoked);
}
