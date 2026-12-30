#pragma once
// Installing, repairing and removing a per-user installation. Everything that lies outside the
// install directory is named in Places, so that tests never touch the user's own menus or registry.
#include "update/apply.h"
#include <optional>

namespace dx::setup {
struct Places {
    std::wstring product{L"Luardex"};                                   // In menus and the registry.
    std::wstring registry{L"Software\\Microsoft\\Windows\\CurrentVersion"}; // Below HKEY_CURRENT_USER.
    std::filesystem::path programs;                                     // Start menu "Programs".
    std::filesystem::path desktop;
    std::filesystem::path data;                                         // Settings and plugins.
    bool development{};
};
// What the installer carries: a stored ZIP and the list of what is in it. The stub launcher is the
// entry launcherEntry; every other entry belongs to the version directory.
inline constexpr wchar_t launcherEntry[] = L"launcher/Luardex.exe";
inline constexpr wchar_t setupName[] = L"LuardexSetup.exe";
inline constexpr wchar_t markerName[] = L"setup.marker";
struct Payload {
    std::filesystem::path archive;
    std::vector<update::PackageFile> files;
    std::wstring version;
};
// Unset choices keep what an existing installation has, and on a first install: a start menu entry,
// no desktop shortcut, no automatic start.
struct Choices {
    std::optional<bool> startMenu, desktopShortcut, autostart;
    bool allowDowngrade{};
    // Consent to give up the settings from before an unfinished update, when its record or its copy of
    // them is damaged. The record is set aside, and the settings stay as they are now.
    bool discardUpdate{};
};
enum class Outcome { ok = 0, failed = 1, usage = 2, running = 3, newer = 4 };
struct Report {
    Outcome outcome{Outcome::ok};
    std::wstring message; // Japanese.
};
// The path with 8.3 names expanded, as far as it exists. Shortcuts and process paths use long names, so
// an installation is only recognised as its own by the long form.
std::filesystem::path longForm(const std::filesystem::path& path);
// Whether a directory may be installed into: absolute, not a drive, apart from the data directory,
// and either empty or an installation of the same profile that holds nothing but its own files.
bool acceptableRoot(const Places& places, const std::filesystem::path& root, std::wstring& error);
// The directory registered for the product, if any.
std::optional<std::filesystem::path> registeredRoot(const Places& places);
// What the last update left behind, as the installer has to treat it.
struct UpdateState {
    enum class Kind {
        settled,       // No record, or a finished one.
        pending,       // Cut off, and a recovery can finish it.
        unreadable,    // The record or the settings copy cannot be read now: nothing is changed.
        damaged,       // The record holds no usable transaction.
        unrestorable   // Cut off, and the settings copy it needs is missing or altered.
    };
    Kind kind{Kind::settled};
    std::optional<update::Transaction> transaction; // Of pending and unrestorable.
};
UpdateState inspectUpdate(const update::Layout& layout);
// What the window can offer this version for an existing installation, and what choosing repair accepts.
struct RepairOffer {
    bool repair{};
    bool returning{};     // It is the version an unfinished update returns to: going back is accepted.
    bool discardUpdate{}; // Choices::discardUpdate is accepted, so the window has to say what is lost.
    std::wstring from;    // The one version that can repair an unfinished update that can still be finished.
    std::wstring installed;
    bool operator==(const RepairOffer&) const = default;
};
RepairOffer repairOffer(const std::filesystem::path& root, const std::wstring& version);
// The choices to install with after the window said `shown` and was answered with yes. An update may have
// finished or broken while it was open, so `now` is taken under the updater's mutex: nullopt when what was
// shown no longer holds. Only the repair button accepts going back; the question after the install window
// accepts no more than what is lost.
std::optional<Choices> acceptRepair(const RepairOffer& shown, const RepairOffer& now, Choices given, bool repairButton);
// self is copied into the directory, to repair and uninstall with later.
Report install(const Places& places, const std::filesystem::path& root, const Payload& payload, const Choices& choices,
    update::Platform& platform, const std::filesystem::path& self, const update::Fault& fault = {});
// Removes programs, menu entries and the registry entries. Settings and plugins stay unless deleteData. After a
// failure it can be run again, with the same choice or without deleting the data.
// self is left in place when it is the copy in the directory: the caller moves it away.
Report uninstall(const Places& places, const std::filesystem::path& root, bool deleteData, update::Platform& platform,
    const std::filesystem::path& self);
}
