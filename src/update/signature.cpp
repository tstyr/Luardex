#include "update/signature.h"
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstring>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace dx::update {
using namespace winrt::Windows::Data::Json;
namespace {
struct Key {
    BCRYPT_KEY_HANDLE handle{};
    ~Key() { if (handle) BCryptDestroyKey(handle); }
};
bool importKey(const PublicKey& source, Key& key) {
    struct { BCRYPT_ECCKEY_BLOB header; std::uint8_t x[32], y[32]; } blob{};
    blob.header.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    blob.header.cbKey = 32;
    std::copy(source.x.begin(), source.x.end(), blob.x);
    std::copy(source.y.begin(), source.y.end(), blob.y);
    return BCRYPT_SUCCESS(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB,
        &key.handle, reinterpret_cast<PUCHAR>(&blob), sizeof(blob), 0));
}
bool verifies(const PublicKey& source, std::array<std::uint8_t, 32>& digest, std::array<std::uint8_t, 64>& signature) {
    Key key;
    return importKey(source, key) && BCryptVerifySignature(key.handle, nullptr, digest.data(),
        static_cast<ULONG>(digest.size()), signature.data(), static_cast<ULONG>(signature.size()), 0) == 0;
}
bool digestOf(std::string_view bytes, std::array<std::uint8_t, 32>& digest) {
    return BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())), static_cast<ULONG>(bytes.size()),
        digest.data(), static_cast<ULONG>(digest.size())));
}
std::wstring hexadecimal(const std::uint8_t* data, size_t size) {
    constexpr wchar_t digits[] = L"0123456789abcdef";
    std::wstring result;
    for (size_t i = 0; i < size; ++i) { result += digits[data[i] >> 4]; result += digits[data[i] & 15]; }
    return result;
}
std::optional<std::array<std::uint8_t, 64>> base64Signature(const std::wstring& text) {
    std::array<std::uint8_t, 64> result{};
    DWORD size = static_cast<DWORD>(result.size());
    if (text.size() > 128 || !CryptStringToBinaryW(text.c_str(), static_cast<DWORD>(text.size()),
            CRYPT_STRING_BASE64, result.data(), &size, nullptr, nullptr) || size != result.size())
        return std::nullopt;
    return result;
}
}
Sha256::Sha256() {
    BCRYPT_HASH_HANDLE hash{};
    failed_ = !BCRYPT_SUCCESS(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0));
    hash_ = hash;
}
Sha256::~Sha256() { if (hash_) BCryptDestroyHash(hash_); }
void Sha256::add(const void* data, size_t size) {
    auto bytes = static_cast<const std::uint8_t*>(data);
    while (!failed_ && size) {
        const ULONG part = static_cast<ULONG>(std::min<size_t>(size, 1u << 20));
        failed_ = !BCRYPT_SUCCESS(BCryptHashData(hash_, const_cast<PUCHAR>(bytes), part, 0));
        bytes += part; size -= part;
    }
}
std::wstring Sha256::finish() {
    std::uint8_t digest[32]{};
    if (failed_ || !BCRYPT_SUCCESS(BCryptFinishHash(hash_, digest, sizeof(digest), 0))) return {};
    failed_ = true; // A finished hash takes no more data.
    return hexadecimal(digest, sizeof(digest));
}
std::wstring sha256Hex(std::string_view bytes) {
    Sha256 hash;
    hash.add(bytes.data(), bytes.size());
    return hash.finish();
}
std::wstring sha256File(const std::filesystem::path& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    Sha256 hash;
    std::vector<std::uint8_t> chunk(64 * 1024);
    DWORD read{};
    bool ok = true;
    while ((ok = ReadFile(file, chunk.data(), static_cast<DWORD>(chunk.size()), &read, nullptr) != FALSE) && read)
        hash.add(chunk.data(), read);
    CloseHandle(file);
    return ok ? hash.finish() : std::wstring{};
}
Verification verifyManifest(std::string_view manifest, std::string_view signatureFile,
    std::span<const PublicKey> keys, const std::vector<std::wstring>& revoked) {
    Verification result;
    std::array<std::uint8_t, 32> digest{};
    if (signatureFile.empty() || signatureFile.size() > 8 * 1024 || !digestOf(manifest, digest)) {
        result.error = L"the signature file is empty or too large";
        return result;
    }
    try {
        // The file holds ASCII only: key ids, the algorithm name and base64.
        std::wstring wide;
        for (const char c : signatureFile) {
            if (static_cast<unsigned char>(c) > 0x7e) { result.error = L"the signature file is not ASCII"; return result; }
            wide += static_cast<wchar_t>(c);
        }
        JsonObject json;
        if (!JsonObject::TryParse(wide, json)) { result.error = L"the signature file is not JSON"; return result; }
        const auto array = json.GetNamedArray(L"signatures");
        if (!array.Size() || array.Size() > 8) { result.error = L"the signature file has no usable list"; return result; }
        for (const auto& value : array) {
            const auto entry = value.GetObject();
            const std::wstring id{entry.GetNamedString(L"keyId")};
            result.named.push_back(id);
            if (entry.GetNamedString(L"algorithm") != L"ecdsa-p256-sha256") continue;
            auto signature = base64Signature(std::wstring{entry.GetNamedString(L"signature")});
            if (!signature || std::find(revoked.begin(), revoked.end(), id) != revoked.end()) continue;
            for (const auto& key : keys) {
                if (key.id != id || key.retired() || !verifies(key, digest, *signature)) continue;
                result.valid = true;
                result.generation = std::max(result.generation, key.generation);
            }
        }
    } catch (const winrt::hresult_error&) {
        result = {};
        result.error = L"the signature file could not be read";
        return result;
    }
    if (!result.valid) result.error = L"no trusted key verified the manifest";
    return result;
}
}
