#pragma once
#include "update/apply.h"
#include "update/shared.h"

namespace dx::update {
struct PlatformOptions {
    Layout layout;
    std::wstring windowClass; // The main window of the application.
    std::wstring mutex;       // Held while an instance runs.
    std::vector<std::wstring> arguments; // Put before the others, e.g. --dev-profile.
    unsigned healthTimeout{30000}, exitTimeout{10000};
    // Restores the taskbar and says whether it is restored; empty where there is none to restore.
    std::function<bool()> restoreShell;
    // Whether the running instance uses the same data profile.
    std::function<bool(void* window)> sameProfile;
};
class ProcessPlatform : public Platform {
public:
    explicit ProcessPlatform(PlatformOptions options) : options_(std::move(options)) {}
    bool stop(std::wstring& error) override;
    bool probe(const std::filesystem::path& program, std::wstring& error) override;
    bool launch(const std::filesystem::path& program) override;
private:
    PlatformOptions options_;
};
// Where Windows lists the installed applications, below HKEY_CURRENT_USER. The installer makes the entry.
std::wstring listedKey(bool development);
// Brings the version in that list up to date, which only the installer wrote before. Nothing happens when there is no
// entry or it belongs to an installation elsewhere. False when it could not be written.
bool listVersion(const std::wstring& key, const std::filesystem::path& root, const std::wstring& version);
// Processes other than this one whose program is below the directory.
std::vector<unsigned long> processesBelow(const std::filesystem::path& directory);
// Appends one argument, quoted as CommandLineToArgvW reads it.
void appendArgument(std::wstring& commandLine, const std::wstring& argument);
}
