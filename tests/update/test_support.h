#pragma once
// Shared by the update scenarios. Test keys are made at run time and never written anywhere.
#include "update/manifest.h"
#include "update/signature.h"
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>

namespace test {
namespace fs = std::filesystem;

inline int failures = 0;
inline void check(bool ok, const char* what, int line) {
    if (ok) return;
    ++failures;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define CHECK(condition) ::test::check(static_cast<bool>(condition), #condition, __LINE__)

inline std::string narrow(const std::wstring& text) {
    std::string result;
    for (const wchar_t c : text) result += static_cast<char>(c);
    return result;
}
inline std::wstring widen(const std::string& text) { return std::wstring(text.begin(), text.end()); }

class SigningKey {
public:
    SigningKey(std::wstring id, unsigned generation) {
        public_.id = std::move(id);
        public_.generation = generation;
        struct { BCRYPT_ECCKEY_BLOB header; std::uint8_t x[32], y[32]; } blob{};
        ULONG size{};
        const bool ok = BCRYPT_SUCCESS(BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, &key_, 256, 0)) &&
            BCRYPT_SUCCESS(BCryptFinalizeKeyPair(key_, 0)) &&
            BCRYPT_SUCCESS(BCryptExportKey(key_, nullptr, BCRYPT_ECCPUBLIC_BLOB, reinterpret_cast<PUCHAR>(&blob),
                sizeof(blob), &size, 0));
        CHECK(ok);
        std::copy(std::begin(blob.x), std::end(blob.x), public_.x.begin());
        std::copy(std::begin(blob.y), std::end(blob.y), public_.y.begin());
    }
    ~SigningKey() { if (key_) BCryptDestroyKey(key_); }
    SigningKey(const SigningKey&) = delete;
    const dx::update::PublicKey& publicKey() const { return public_; }
    std::string entry(const std::string& bytes) const {
        std::uint8_t digest[32]{}, signature[64]{};
        ULONG size{};
        CHECK(BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
            reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())), static_cast<ULONG>(bytes.size()),
            digest, sizeof(digest))));
        CHECK(BCRYPT_SUCCESS(BCryptSignHash(key_, nullptr, digest, sizeof(digest), signature, sizeof(signature),
            &size, 0)) && size == sizeof(signature));
        char text[128]{};
        DWORD length = sizeof(text);
        CHECK(CryptBinaryToStringA(signature, sizeof(signature), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
            text, &length));
        return "{\"keyId\":\"" + narrow(public_.id) + "\",\"algorithm\":\"ecdsa-p256-sha256\",\"signature\":\"" +
            std::string(text, length) + "\"}";
    }
private:
    BCRYPT_KEY_HANDLE key_{};
    dx::update::PublicKey public_;
};
inline std::string signatureFile(const std::string& manifest, std::initializer_list<const SigningKey*> keys) {
    std::string result = "{\"signatures\":[";
    bool first = true;
    for (const auto* key : keys) {
        if (!first) result += ',';
        first = false;
        result += key->entry(manifest);
    }
    return result + "]}";
}

// The fields of a manifest, each as the JSON text to put there, so that a case can spoil any one.
struct ManifestText {
    std::string schemaVersion{"1"}, product{"\"luardex\""}, version{"\"0.2.0\""}, channel{"\"preview\""},
        architecture{"\"x64\""},
        packageUrl{"\"https://github.com/tstyr/Luardex/releases/download/v0.2.0/Luardex-update.zip\""},
        packageSize{"1000"}, sha256{'"' + std::string(64, 'a') + '"'},
        files{"[{\"path\":\"Luardex.exe\",\"size\":10,\"sha256\":\"" + std::string(64, 'b') + "\"}]"},
        minimumUpdaterVersion{"1"}, minimumWindowsVersion{"\"10.0.22000\""},
        publishedAt{"\"2026-12-01T00:00:00Z\""}, expiresAt{"\"2027-06-01T00:00:00Z\""},
        signingKeyId{"\"current\""}, sequence{"100"}, extra;
    std::string json() const {
        std::string result = "{";
        const auto add = [&](const char* name, const std::string& value) {
            if (value.empty()) return;
            if (result.size() > 1) result += ",";
            result += std::string("\"") + name + "\":" + value;
        };
        add("schemaVersion", schemaVersion); add("product", product); add("version", version);
        add("channel", channel); add("architecture", architecture); add("packageUrl", packageUrl);
        add("packageSize", packageSize); add("sha256", sha256); add("files", files);
        add("minimumUpdaterVersion", minimumUpdaterVersion); add("minimumWindowsVersion", minimumWindowsVersion);
        add("publishedAt", publishedAt); add("expiresAt", expiresAt); add("signingKeyId", signingKeyId);
        add("sequence", sequence);
        return result + extra + "}";
    }
};

// A directory of its own below the one the test was given, emptied first.
inline fs::path freshDirectory(const fs::path& root, const char* name) {
    const auto path = root / name;
    std::error_code error;
    fs::remove_all(path, error);
    fs::create_directories(path, error);
    CHECK(!error);
    return path;
}
}
