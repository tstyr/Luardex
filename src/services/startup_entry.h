#pragma once
// Whether Windows starts Luardex after the sign-in: the entry that the installer makes as well (src/setup/setup.cpp), so
// that either can change what the other wrote and an uninstall takes it along.
#include <filesystem>
#include <string>

namespace dx {
struct StartupPlace {
    std::wstring registry{L"Software\\Microsoft\\Windows\\CurrentVersion"}; // Below HKEY_CURRENT_USER.
    std::wstring name;    // Of the entry. Of a package it is empty: Windows keeps those elsewhere, and there is none here.
    std::wstring command;
};
enum class StartupEntry {
    off, on,
    stopped,     // It is there, but the user switched it off in the settings of Windows, which is for them alone to undo.
    elsewhere,   // The entry starts another copy.
    unavailable  // Of a package, or it cannot be read.
};
std::wstring startupCommand(const std::filesystem::path& program,bool development);
// program: what an installation is started by, or this program itself where it was only unpacked.
StartupPlace startupPlace(const std::filesystem::path& program,bool development);
StartupEntry readStartup(const StartupPlace& place);
// Only on a choice of the user. Off removes nothing but the entry of this copy. False when Windows refused.
bool writeStartup(const StartupPlace& place,bool on);
} // namespace dx
