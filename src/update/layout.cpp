#include "update/layout.h"
#include "core/storage.h"
#include "update/files.h"
#include "update/semver.h"
#include <windows.h>
#include <sstream>

namespace dx::update {
namespace {
constexpr char header[] = "luardex-record 1";
}
ReadRecord readRecord(const std::filesystem::path& path) {
    const auto bytes = readSmallFile(path, 64 * 1024);
    if (!bytes) {
        const bool missing = !fileExists(path) &&
            (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND);
        return {missing ? RecordState::missing : RecordState::damaged, {}};
    }
    ReadRecord result{RecordState::damaged, {}};
    std::istringstream input(*bytes);
    std::string line;
    if (!std::getline(input, line) || line != header) return result;
    while (std::getline(input, line)) {
        if (line == "end") { result.state = RecordState::present; return result; }
        const auto space = line.find(' ');
        if (space == std::string::npos || !space) break;
        result.values[line.substr(0, space)] = wide(line.substr(space + 1));
    }
    result.values.clear(); // Cut off or malformed.
    return result;
}
bool writeRecord(const std::filesystem::path& path, const Record& values) {
    std::string bytes = std::string(header) + '\n';
    for (const auto& [key, value] : values) {
        std::wstring line = value;
        for (auto& c : line) if (c == L'\n' || c == L'\r') c = L' ';
        bytes += key + ' ' + utf8(line) + '\n';
    }
    bytes += "end\n";
    return atomicWrite(path, bytes);
}
bool settingsRestorePending(const Layout& layout, bool healthProbe) {
    const auto record = readRecord(layout.transactionState());
    if (record.state != RecordState::present) return record.state == RecordState::damaged;
    const auto ran = record.values.find("ran");
    if (ran == record.values.end() || ran->second != L"1") return false;
    const auto step = record.values.find("step");
    if (step == record.values.end()) return true;
    return step->second != L"failed" && step->second != L"completed" &&
        !(healthProbe && step->second == L"health-checking");
}
bool versionName(const std::wstring& name) {
    const auto version = parseVersion(name);
    return version && version->text() == name && name.size() <= 64;
}
std::optional<Installation> readInstallation(const Layout& layout) {
    const auto record = readRecord(layout.installState());
    if (record.state != RecordState::present) return std::nullopt;
    Installation result;
    const auto value = [&](const char* key) {
        const auto found = record.values.find(key);
        return found == record.values.end() ? std::wstring{} : found->second;
    };
    result.current = value("current");
    result.previous = value("previous");
    if (!versionName(result.current) || (!result.previous.empty() && !versionName(result.previous)))
        return std::nullopt;
    return result;
}
bool writeInstallation(const Layout& layout, const Installation& installation) {
    if (!versionName(installation.current) ||
        (!installation.previous.empty() && !versionName(installation.previous))) return false;
    Record values{{"current", installation.current}};
    if (!installation.previous.empty()) values["previous"] = installation.previous;
    return writeRecord(layout.installState(), values);
}
std::optional<std::filesystem::path> installRootOf(const std::filesystem::path& executable) {
    const auto versionDirectory = executable.parent_path();
    const auto versions = versionDirectory.parent_path();
    if (versions.filename() != L"versions" || !versionName(versionDirectory.filename().wstring()))
        return std::nullopt;
    Layout layout{versions.parent_path()};
    if (!fileExists(layout.installState())) return std::nullopt;
    return layout.root;
}
}
