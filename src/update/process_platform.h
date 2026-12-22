#pragma once
#include "update/apply.h"

namespace dx::update {
// The health signal: the updater creates the event, starts the program with its name's token after
// healthOption, and the program sets it once it has started up and its message loop answers.
inline constexpr wchar_t healthOption[] = L"--update-health";
std::wstring healthEventName(const std::wstring& token);
bool healthToken(const std::wstring& token); // 32 lower case hexadecimal digits.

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
// Processes other than this one whose program is below the directory.
std::vector<unsigned long> processesBelow(const std::filesystem::path& directory);
// Appends one argument, quoted as CommandLineToArgvW reads it.
void appendArgument(std::wstring& commandLine, const std::wstring& argument);
}
