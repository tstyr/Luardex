#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace dx::update {
// The small state files of an installation: a header, "key value" lines in UTF-8, then "end".
using Record = std::map<std::string, std::wstring>;
enum class RecordState { present, missing, damaged };
struct ReadRecord {
    RecordState state{RecordState::missing};
    Record values;
};
ReadRecord readRecord(const std::filesystem::path& path);
inline constexpr size_t recordLimit = 64 * 1024;
// What bytes that were already read hold: present or damaged.
ReadRecord parseRecord(const std::string& bytes);
bool writeRecord(const std::filesystem::path& path, const Record& values);

// An installed copy. Programs live in one directory per version and are never overwritten in place;
// install.state names the one in use. User data lives elsewhere (the data profile directory).
struct Layout {
    std::filesystem::path root;
    std::filesystem::path versions() const { return root / L"versions"; }
    std::filesystem::path version(const std::wstring& name) const { return versions() / name; }
    std::filesystem::path updates() const { return root / L"updates"; }
    std::filesystem::path download() const { return updates() / L"download"; }
    std::filesystem::path staging() const { return updates() / L"staging"; }
    std::filesystem::path snapshots() const { return updates() / L"snapshots"; }
    std::filesystem::path installState() const { return root / L"install.state"; }
    std::filesystem::path transactionState() const { return updates() / L"transaction.state"; }
};
struct Installation {
    std::wstring current;
    std::wstring previous; // The version to fall back to; empty after a first install.
};
// nullopt unless both names are versions that can be directory names.
std::optional<Installation> readInstallation(const Layout& layout);
bool writeInstallation(const Layout& layout, const Installation& installation);
// A normal launch could let the user edit settings that the next recovery overwrites.
bool settingsRestorePending(const Layout& layout, bool healthProbe = false);
// A version written the way its directory is named: SemVer without 'v' or build metadata.
bool versionName(const std::wstring& name);
// <root> for a program at <root>\versions\<version>\name.exe that has an install.state; else nullopt.
std::optional<std::filesystem::path> installRootOf(const std::filesystem::path& executable);
}
