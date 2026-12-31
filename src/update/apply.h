#pragma once
// Switching the installed version, and going back. Every step is recorded before it is taken, so that
// a run cut short by a crash or a power failure is finished or undone by the next one.
#include "update/engine.h"

namespace dx::update {
// What applying does to the running system.
class Platform {
public:
    virtual ~Platform() = default;
    // The application and its guard of this installation are gone and the taskbar is restored.
    virtual bool stop(std::wstring& error) = 0;
    // Starts a program and waits for its health signal. On failure nothing of it is left running.
    virtual bool probe(const std::filesystem::path& program, std::wstring& error) = 0;
    virtual bool launch(const std::filesystem::path& program) = 0;
};
inline constexpr wchar_t programName[] = L"Luardex.exe";
enum class Step { applying, healthChecking, rollingBack, completed, failed };
struct Transaction {
    std::wstring from, to;
    Step step{Step::completed};
    bool manual{};        // A rollback the user asked for, not an update.
    bool ran{};           // `to` has been started, so it may have rewritten settings.
    std::wstring earlier; // The previous version before this transaction.
    bool development{};   // The data profile it works on; recovery has to use the same one.
    std::wstring error;
    bool indexed{};      // The snapshot must contain an inventory. Absent in older transactions.
};
std::optional<Transaction> readTransaction(const Layout& layout);
// The transaction a record holds; nullopt when a field it needs is missing or wrong.
std::optional<Transaction> parseTransaction(const Record& values);
// Whether the settings copy that undoing this transaction puts back can be used. unavailable: part of
// it cannot be read now, which says nothing about what it holds.
enum class SnapshotState { usable, unavailable, damaged };
SnapshotState rollbackSnapshot(const Layout& layout, const Transaction& transaction);
// A transaction was started and did not reach its end.
bool interrupted(const Transaction& transaction);
bool interrupted(const Layout& layout);
// The version to name outside of Luardex: the current one, unless an update has yet to show that it stays.
std::optional<std::wstring> settledVersion(const Layout& layout);
// Copies the settings an update could rewrite to updates\snapshots\<name>, replacing an older copy.
bool snapshotSettings(const Layout& layout, const std::filesystem::path& data, const std::wstring& name);
// Applies the staged version of the stored offer. The application is started again either way: the
// new version if it reports healthy, else the one that was running.
Status applyUpdate(Environment& environment, Platform& platform);
// Returns to the previous version that is kept on disk, after checking its files again.
Status rollbackUpdate(Environment& environment, Platform& platform);
// Undoes an interrupted transaction: a version that never reported healthy is not kept. With launch,
// the version that is current afterwards is started.
Status recoverUpdate(Environment& environment, Platform& platform, bool launch);
}
