// Builds what a release carries. Signing is done by packaging/Sign-UpdateManifest.ps1.
//
//   LuardexPackageTool pack <archive> <name>=<file>...
//   LuardexPackageTool payload <folder> <name>=<file>...   what the installer carries, and payload.rc to embed it
//   LuardexPackageTool manifest <out.json> <archive> <url> <version> <channel> <keyId> <sequence>
//       <publishedAt> <expiresAt> <name>=<file>...
//   LuardexPackageTool verify <manifest> <signature> <archive> <publicKey> <keyId> <urlPrefix>
//       checks a release as an updater would, with an earlier version installed
//   LuardexPackageTool keys
//       lists the production public keys built in: "<keyId> <generation> <base64 X and Y>"; fails if none
//   LuardexPackageTool verify-registry <index> <signature>
#include "update/files.h"
#include "update/package.h"
#include "update/policy.h"
#include "update/trusted_keys.h"
#include "core/storage.h"
#include "plugins/registry_keys.h"
#include <windows.h>
#include <wincrypt.h>
#include <algorithm>
#include <cstdio>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace {
using namespace dx::update;
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;

int fail(const std::wstring& message) {
    std::fputws((message + L"\n").c_str(), stderr);
    return 1;
}
bool sources(const std::vector<std::wstring>& arguments, size_t first, std::vector<PackSource>& result) {
    for (size_t i = first; i < arguments.size(); ++i) {
        const auto equals = arguments[i].find(L'=');
        if (equals == std::wstring::npos || !equals) return false;
        result.push_back({arguments[i].substr(0, equals), arguments[i].substr(equals + 1)});
    }
    return !result.empty();
}
int manifest(const std::vector<std::wstring>& a) {
    std::vector<PackSource> parts;
    if (a.size() < 11 || !sources(a, 10, parts)) return fail(L"manifest: missing arguments");
    const auto archive = describeFile(L"package", a[2]);
    if (!archive) return fail(L"cannot read the package");
    JsonObject json;
    const auto text = [&](JsonObject& object, const wchar_t* key, const std::wstring& value) {
        object.SetNamedValue(key, JsonValue::CreateStringValue(value));
    };
    const auto number = [&](JsonObject& object, const wchar_t* key, double value) {
        object.SetNamedValue(key, JsonValue::CreateNumberValue(value));
    };
    number(json, L"schemaVersion", 1);
    text(json, L"product", L"luardex");
    text(json, L"version", a[4]);
    text(json, L"channel", a[5]);
    text(json, L"architecture", L"x64");
    text(json, L"packageUrl", a[3]);
    number(json, L"packageSize", static_cast<double>(archive->size));
    text(json, L"sha256", archive->sha256);
    JsonArray files;
    for (const auto& part : parts) {
        const auto file = describeFile(part.name, part.file);
        if (!file) return fail(L"cannot read " + part.name);
        JsonObject entry;
        text(entry, L"path", file->path);
        number(entry, L"size", static_cast<double>(file->size));
        text(entry, L"sha256", file->sha256);
        files.Append(entry);
    }
    json.SetNamedValue(L"files", files);
    number(json, L"minimumUpdaterVersion", updaterProtocol);
    text(json, L"minimumWindowsVersion", L"10.0.22000");
    text(json, L"publishedAt", a[8]);
    text(json, L"expiresAt", a[9]);
    text(json, L"signingKeyId", a[6]);
    number(json, L"sequence", static_cast<double>(_wtoi64(a[7].c_str())));
    const auto bytes = utf8(std::wstring{json.Stringify()});
    // What is written has to be what a client accepts.
    const auto parsed = parseManifest(bytes);
    if (!parsed.manifest) return fail(L"not a valid manifest: " + parsed.error);
    return dx::atomicWrite(a[1], bytes) ? 0 : fail(L"cannot write the manifest");
}
int listKeys() {
    const auto keys = productionKeys();
    if (keys.empty()) return fail(L"no production signing key is built in (src/update/trusted_keys.h)");
    // Releases are signed with the newest key. An earlier one cannot revoke it, so one signed with that would look
    // right and leave the leaked key trusted wherever it still is.
    if (std::max_element(keys.begin(), keys.end(), [](const PublicKey& a, const PublicKey& b) {
            return a.generation < b.generation; })->retired())
        return fail(L"the newest signing key is retired: add one of a later generation (src/update/trusted_keys.h)");
    for (const auto& key : keys) {
        if (key.retired()) continue; // Nothing is signed with it any more.
        std::array<std::uint8_t, 64> point{};
        std::copy(key.x.begin(), key.x.end(), point.begin());
        std::copy(key.y.begin(), key.y.end(), point.begin() + 32);
        wchar_t encoded[96]{};
        DWORD size = static_cast<DWORD>(std::size(encoded));
        if (!CryptBinaryToStringW(point.data(), static_cast<DWORD>(point.size()),
                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded, &size)) return fail(L"cannot encode a key");
        std::fputws((key.id + L" " + std::to_wstring(key.generation) + L" " + encoded + L"\n").c_str(), stdout);
    }
    return 0;
}
int verify(const std::vector<std::wstring>& a) {
    if (a.size() != 7) return fail(L"verify: wrong arguments");
    const auto bytes = readSmallFile(a[1], manifestBytesLimit);
    const auto signature = readSmallFile(a[2], 8 * 1024);
    const auto encoded = readSmallFile(a[4], 1024);
    if (!bytes || !signature || !encoded) return fail(L"cannot read an input");
    std::uint8_t raw[64]{};
    DWORD size = sizeof(raw);
    if (!CryptStringToBinaryA(encoded->c_str(), static_cast<DWORD>(encoded->size()), CRYPT_STRING_BASE64, raw, &size,
            nullptr, nullptr) || size != sizeof(raw)) return fail(L"the public key is not 64 base64 bytes");
    PublicKey key{a[5], 1};
    std::copy(raw, raw + 32, key.x.begin());
    std::copy(raw + 32, raw + 64, key.y.begin());
    const std::vector<PublicKey> keys{key};
    Request request{*parseVersion(L"0.0.0"), Channel::nightly, keys, {a[6]}};
    // Judged as on a supported Windows 11: build machines may be older than the release requires.
    auto host = currentHost();
    host.windows = {10, 0, 26100};
    const auto offer = evaluateOffer(*bytes, *signature, request, host, TrustState{});
    if (!offer.accepted()) return fail(L"refused: " + refusalText(offer.refusal) + L" " + offer.detail);
    const auto archive = describeFile(L"package", a[3]);
    if (!archive || archive->size != offer.manifest->packageSize || archive->sha256 != offer.manifest->sha256)
        return fail(L"the package is not the one the manifest names");
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    const auto folder = fs::path(temp) / (L"luardex-verify-" + std::to_wstring(GetCurrentProcessId()));
    std::wstring error;
    removeTree(folder);
    const bool ok = extractPackage(a[3], offer.manifest->files, folder, error);
    removeTree(folder);
    if (!ok) return fail(L"the package does not unpack: " + error);
    std::fputws((offer.manifest->version.text() + L" verified\n").c_str(), stdout);
    return 0;
}

int verifyRegistry(const std::vector<std::wstring>& a) {
    if(a.size()!=3)return fail(L"verify-registry: wrong arguments");
    const auto keys=dx::pluginRegistryKeys();
    if(keys.empty())return fail(L"no production registry signing key is built in");
    const auto index=readSmallFile(a[1],2*1024*1024);
    const auto detached=readSmallFile(a[2],8*1024);
    if(!index||!detached)return fail(L"cannot read the registry files");
    try{
        const auto document=JsonObject::Parse(winrt::to_hstring(*index));
        std::vector<std::wstring> revoked;
        if(document.HasKey(L"revokedKeyIds"))
            for(const auto& name:document.GetNamedArray(L"revokedKeyIds"))revoked.emplace_back(name.GetString());
        const auto verified=verifyManifest(*index,*detached,keys,revoked);
        return verified.valid?0:fail(L"invalid registry signature: "+verified.error);
    }catch(const winrt::hresult_error&){return fail(L"registry index is invalid");}
}
}

int wmain(int argc, wchar_t** argv) {
    const std::vector<std::wstring> arguments(argv + 1, argv + argc);
    winrt::init_apartment();
    if (arguments.empty()) return fail(L"usage: pack | payload | manifest | verify | verify-registry | keys");
    if (arguments[0] == L"keys") return listKeys();
    if (arguments[0] == L"pack") {
        std::vector<PackSource> parts;
        std::wstring error;
        if (arguments.size() < 3 || !sources(arguments, 2, parts)) return fail(L"pack: missing arguments");
        return writePackage(arguments[1], parts, error) ? 0 : fail(error);
    }
    if (arguments[0] == L"payload") {
        std::vector<PackSource> parts;
        std::wstring error;
        if (arguments.size() < 3 || !sources(arguments, 2, parts)) return fail(L"payload: missing arguments");
        const fs::path folder = arguments[1];
        std::vector<PackageFile> files;
        for (const auto& part : parts) {
            const auto file = describeFile(part.name, part.file);
            if (!file) return fail(L"cannot read " + part.name);
            files.push_back(*file);
        }
        if (!writePackage(folder / L"payload.zip", parts, error)) return fail(error);
        if (!writeFileList(folder, files)) return fail(L"cannot write the file list");
        // Compiled into the installer (ids in src/setup/resource.h). Writing it anew makes the build do so.
        const auto entry = [&](int id, const wchar_t* name) {
            return std::to_string(id) + " RCDATA \"" + utf8((fs::absolute(folder) / name).generic_wstring()) + "\"\r\n";
        };
        return dx::atomicWrite(folder / L"payload.rc", "#pragma code_page(65001)\r\n" + entry(201, L"payload.zip") +
            entry(202, L"files.list")) ? 0 : fail(L"cannot write the resource script");
    }
    if (arguments[0] == L"manifest") return manifest(arguments);
    if (arguments[0] == L"verify") return verify(arguments);
    if (arguments[0] == L"verify-registry") return verifyRegistry(arguments);
    return fail(L"unknown command");
}
