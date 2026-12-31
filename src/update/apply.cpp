#include "update/apply.h"
#include "core/storage.h"
#include "update/files.h"
#include "update/signature.h"
#include <algorithm>
#include <windows.h>
#include <winrt/Windows.Data.Json.h>

namespace dx::update {
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
namespace {
constexpr const wchar_t* steps[] = {L"applying", L"health-checking", L"rolling-back", L"completed", L"failed"};
// The settings an update could rewrite. Histories, logs and the plugins themselves are not touched.
constexpr const wchar_t* settingFiles[] = {L"settings.json", L"settings.json.bak", L"update-settings.json"};
constexpr const wchar_t* settingFolders[] = {L"plugin-settings", L"plugin-approvals"};
// The settings as they were when the user asked for the last rollback.
constexpr wchar_t beforeRollback[] = L"before-rollback";

bool write(const Layout& layout, const Transaction& transaction) {
    return makeDirectories(layout.updates()) && writeRecord(layout.transactionState(),
        {{"from", transaction.from}, {"to", transaction.to}, {"step", steps[static_cast<size_t>(transaction.step)]},
         {"manual", transaction.manual ? L"1" : L"0"}, {"ran", transaction.ran ? L"1" : L"0"},
         {"earlier", transaction.earlier}, {"error", transaction.error},
         {"indexed", transaction.indexed ? L"1" : L"0"},
         {"profile", transaction.development ? L"development" : L"product"}});
}
// A record that the next start depends on: a brief hold by another program is waited out.
bool writeDurably(const Layout& layout, const Transaction& transaction) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (attempt) Sleep(200);
        if (write(layout, transaction)) return true;
    }
    log(L"Update: the transaction record could not be written");
    return false;
}
constexpr wchar_t inventory[] = L"snapshot.index";
constexpr size_t settingLimit = 4 * 1024 * 1024;
using Settings = std::vector<fs::path>;

// Enumerate only known settings. Never use a path supplied by the inventory for a read or write.
// unavailable is set when a failure is a matter of access, not of what is there.
std::optional<Settings> settingsIn(const fs::path& folder, bool* unavailable = nullptr) {
    Settings files;
    std::error_code error;
    const auto inaccessible = [&]() -> std::optional<Settings> {
        if (unavailable) *unavailable = true;
        return std::nullopt;
    };
    for (const auto* name : settingFiles) {
        if (fs::exists(folder / name, error)) files.emplace_back(name);
        if (error) return inaccessible();
    }
    for (const auto* name : settingFolders) {
        const auto path = folder / name;
        if (isReparsePoint(path)) return std::nullopt;
        if (!fs::exists(path, error) && !error) continue;
        if (error) return inaccessible();
        for (fs::directory_iterator it(path, error), end; !error && it != end; it.increment(error))
            if (it->path().extension() == L".json") files.push_back(fs::path(name) / it->path().filename());
        if (error) return inaccessible();
    }
    std::sort(files.begin(), files.end());
    return files;
}
// Snapshot creation records every file actually copied. A valid empty snapshot has just a header.
// On recovery, check the entire source before writing the first live setting.
std::optional<std::string> indexSettings(const fs::path& from, const Settings& files, const fs::path& saveTo = {},
    bool* unavailable = nullptr) {
    std::string index = "luardex-snapshot 1\n";
    for (const auto& file : files) {
        const auto name = utf8(file.generic_wstring());
        if (name.empty() || !noReparsePoints(from, from / file)) return std::nullopt;
        std::string bytes;
        const auto read = readFile(from / file, settingLimit, bytes);
        const auto hash = read == FileRead::ok ? sha256Hex(bytes) : std::wstring{};
        if (hash.empty()) {
            if (unavailable && (read == FileRead::ok || read == FileRead::unavailable)) *unavailable = true;
            return std::nullopt;
        }
        index += utf8(hash) + " " + name + "\n";
        if (index.size() > settingLimit) return std::nullopt;
        if (!saveTo.empty() && (!makeDirectories((saveTo / file).parent_path()) ||
                !atomicWrite(saveTo / file, bytes))) return std::nullopt;
    }
    return index;
}
std::optional<Settings> verifySnapshot(const Layout& layout, const fs::path& folder, bool indexed,
    bool* unavailable = nullptr) {
    std::error_code error;
    const auto inaccessible = [&]() -> std::optional<Settings> {
        if (unavailable) *unavailable = true;
        return std::nullopt;
    };
    if (!noReparsePoints(layout.root, folder / inventory)) return std::nullopt;
    if (!fs::is_directory(folder, error))
        return error && error != std::errc::no_such_file_or_directory ? inaccessible() : std::nullopt;
    auto files = settingsIn(folder, unavailable);
    if (!files) return std::nullopt;
    const auto actual = indexSettings(folder, *files, {}, unavailable);
    if (!actual) return std::nullopt;
    if (indexed || fs::exists(folder / inventory, error)) {
        std::string recorded;
        const auto read = readFile(folder / inventory, settingLimit, recorded);
        if (read == FileRead::unavailable) return inaccessible();
        if (read != FileRead::ok || recorded != *actual) return std::nullopt;
    } else if (error) return inaccessible();
    return files;
}
bool copySettings(const fs::path& from, const fs::path& to, const Settings& files) {
    for (const auto& file : files) {
        if (!noReparsePoints(from, from / file) || !noReparsePoints(to, to / file) ||
            !makeDirectories((to / file).parent_path())) return false;
        const auto bytes = readSmallFile(from / file, settingLimit);
        if (!bytes || !atomicWrite(to / file, *bytes)) return false;
    }
    return true;
}
// Settings that were not there when the copy was taken: the version being undone wrote them, and the one that
// returns would read them. Renamed rather than deleted, as they are nowhere else.
bool setAside(const fs::path& data, const fs::path& file, const std::wstring& version) {
    if (!fileExists(data / file)) return true;
    if (!noReparsePoints(data, data / file)) return false;
    auto name = data / file;
    name += L".undone-" + version;
    for (int number = 2; number < 100; ++number) {
        if (MoveFileExW((data / file).c_str(), name.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
        const auto error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) return false;
        name = data / file;
        name += L".undone-" + version + L"-" + std::to_wstring(number);
    }
    return false;
}
bool setAsideAdded(const fs::path& data, const Settings& before, const std::wstring& version) {
    const auto live = settingsIn(data);
    if (!live) return false;
    for (const auto& file : *live) {
        if (std::find(before.begin(), before.end(), file) != before.end()) continue;
        if (!setAside(data, file, version)) return false;
        // That of a plugin is read when the file is not there. The copies do not list it.
        auto spare = file;
        spare += L".bak";
        if (file.has_parent_path() && !setAside(data, spare, version)) return false;
    }
    return true;
}
bool takeSnapshot(const Environment& environment, const std::wstring& name) {
    return snapshotSettings(environment.layout, environment.data, name);
}
// The copy that undoing a transaction puts back.
fs::path restoreFolder(const Layout& layout, const Transaction& transaction) {
    return layout.snapshots() / (transaction.manual ? beforeRollback : transaction.to);
}
bool restoreSnapshot(const Environment& environment, const Transaction& transaction) {
    const auto folder = restoreFolder(environment.layout, transaction);
    const auto files = verifySnapshot(environment.layout, folder, transaction.indexed);
    if (!files || !copySettings(folder, environment.data, *files)) return false;
    // Without the inventory of a newer copy, a file missing from it may just as well have been lost there.
    std::error_code error;
    const bool complete = transaction.indexed || fs::exists(folder / inventory, error);
    return !error && (!complete || setAsideAdded(environment.data, *files, transaction.to));
}
double settingsSchema(const fs::path& file) {
    const auto bytes = readSmallFile(file, 4 * 1024 * 1024);
    JsonObject json;
    if (!bytes || !JsonObject::TryParse(wide(*bytes), json)) return 0;
    try {
        return json.GetNamedNumber(L"schemaVersion", 0);
    } catch (const winrt::hresult_error&) {
        return 0;
    }
}
fs::path program(const Layout& layout, const std::wstring& version) { return layout.version(version) / programName; }
bool usableVersion(const Layout& layout, const std::wstring& version, std::wstring& error) {
    const auto folder = layout.version(version);
    const auto files = noReparsePoints(layout.root, folder) ? readFileList(folder) : std::nullopt;
    if (!files) { error = L"版のファイル一覧がありません: " + version; return false; }
    return verifyFiles(folder, *files, error);
}
// Only the current and the previous version are kept.
void prune(const Layout& layout, const Installation& installation) {
    std::error_code error;
    std::vector<fs::path> old;
    for (const auto& entry : fs::directory_iterator(layout.versions(), error)) {
        const auto name = entry.path().filename().wstring();
        if (name != installation.current && name != installation.previous && versionName(name))
            old.push_back(entry.path());
    }
    for (const auto& path : old)
        if (!removeTree(path)) log(L"Update: an old version is still in use; kept");
    old.clear();
    for (const auto& entry : fs::directory_iterator(layout.snapshots(), error)) {
        const auto name = entry.path().filename().wstring();
        if (name != installation.current && name != beforeRollback) old.push_back(entry.path());
    }
    for (const auto& path : old) removeTree(path);
}
struct Run {
    Environment& environment;
    Platform& platform;
    Status status;
    Run(Environment& e, Platform& p) : environment(e), platform(p), status(loadStatus(e.data)) {
        status.message.clear();
        status.received = status.total = 0;
    }
    Status finish(State state, const std::wstring& message) {
        status.state = state;
        status.message = message;
        if (const auto installation = readInstallation(environment.layout)) {
            status.current = installation->current;
            status.previous = installation->previous;
        }
        publish(environment, status);
        return status;
    }
    Status refuse(const std::wstring& message) { return finish(State::failed, message); }
    // Ends a transaction that changed nothing.
    Status abandon(Transaction transaction, const std::wstring& reason) {
        transaction.step = Step::failed;
        transaction.error = reason;
        write(environment.layout, transaction);
        // Even after a failed stop: the application may already have left. A second copy exits by itself.
        platform.launch(program(environment.layout, transaction.from));
        return refuse(reason);
    }
    // Puts `from` back in use after a transaction that must not be kept. Safe to repeat.
    Status undo(Transaction transaction, const std::wstring& reason, bool launch) {
        const auto& layout = environment.layout;
        status.state = State::rollingBack;
        publish(environment, status);
        transaction.step = Step::rollingBack;
        transaction.error = reason;
        if (!write(layout, transaction)) return refuse(L"更新の記録を書けません");
        std::wstring error;
        if (!platform.stop(error)) return refuse(error);
        reach(environment.fault, "rollback");
        if (!usableVersion(layout, transaction.from, error)) {
            // Neither version can be trusted to run: the installer's repair is the way out.
            log(L"Update: the version to return to is damaged");
            return refuse(L"戻す先の版が壊れています。インストーラーの修復を実行してください");
        }
        // Only a version that ran can have changed them; the snapshot of one that did not may be stale.
        if (transaction.ran && !restoreSnapshot(environment, transaction)) {
            // Left unfinished, with the copy intact, for a later run to try again.
            log(L"Update: settings snapshot could not be restored");
            return refuse(L"設定を元に戻せません。控えの欠落、ファイルの使用状況と空き容量を確認してください");
        }
        const bool discard = !transaction.manual && transaction.to != transaction.from;
        Installation installation{transaction.from, transaction.earlier};
        if (discard && installation.previous == transaction.to) installation.previous.clear();
        if (!writeInstallation(layout, installation)) return refuse(L"現在の版を記録できません");
        // The settings are back: repeating this must not put the copy over what changes from now on.
        transaction.ran = false;
        if (!writeDurably(layout, transaction))
            return refuse(L"設定の復元を記録できません。ファイルを閉じてから起動し直してください");
        reach(environment.fault, "rollback-final");
        if (discard) removeTree(layout.version(transaction.to));
        transaction.step = Step::failed;
        if (!writeDurably(layout, transaction))
            return refuse(L"復旧の完了を記録できません。起動し直してください");
        if (launch) platform.launch(program(layout, transaction.from));
        return finish(State::failed, reason);
    }
    // The switch itself, then the health check. `to` is in versions already.
    Status activate(Transaction transaction) {
        const auto& layout = environment.layout;
        // Recorded before the switch: from there on `to` may be started, even if this run ends at once,
        // and what it did to the settings has to be undone.
        Transaction switching = transaction;
        switching.step = Step::healthChecking;
        switching.ran = true;
        if (!write(layout, switching)) return undo(transaction, L"更新の記録を書けません", true);
        transaction = switching;
        if (!writeInstallation(layout, {transaction.to, transaction.from}))
            return undo(transaction, L"現在の版を記録できません", true);
        reach(environment.fault, "switched");
        status.state = State::healthChecking;
        publish(environment, status);
        std::wstring error;
        if (!platform.probe(program(layout, transaction.to), error)) {
            log(L"Update: the new version did not report healthy");
            return undo(transaction, L"新しい版の起動を確認できなかったため、元の版に戻しました。" + error, true);
        }
        reach(environment.fault, "healthy");
        transaction.step = Step::completed;
        // Without this record the next start would undo the update over later changes; undo it now instead.
        if (!writeDurably(layout, transaction)) {
            reach(environment.fault, "unrecorded");
            return undo(transaction, L"更新の記録を書けないため、元の版に戻しました。", true);
        }
        prune(layout, {transaction.to, transaction.from});
        status.installable = false;
        return finish(State::completed, transaction.manual ? L"前の版に戻しました" : L"更新しました");
    }
};
}
bool snapshotSettings(const Layout& layout, const fs::path& data, const std::wstring& name) {
    const auto folder = layout.snapshots() / name;
    const auto files = settingsIn(data);
    if (!files || !noReparsePoints(layout.root, folder) || !removeTree(folder) || !makeDirectories(folder)) return false;
    const auto index = indexSettings(data, *files, folder);
    return index && atomicWrite(folder / inventory, *index);
}
SnapshotState rollbackSnapshot(const Layout& layout, const Transaction& transaction) {
    bool unavailable = false;
    if (verifySnapshot(layout, restoreFolder(layout, transaction), transaction.indexed, &unavailable))
        return SnapshotState::usable;
    return unavailable ? SnapshotState::unavailable : SnapshotState::damaged;
}
std::optional<Transaction> readTransaction(const Layout& layout) {
    const auto record = readRecord(layout.transactionState());
    if (record.state != RecordState::present) return std::nullopt;
    return parseTransaction(record.values);
}
std::optional<Transaction> parseTransaction(const Record& values) {
    const auto value = [&](const char* key) {
        const auto found = values.find(key);
        return found == values.end() ? std::wstring{} : found->second;
    };
    Transaction transaction;
    transaction.from = value("from");
    transaction.to = value("to");
    transaction.manual = value("manual") == L"1";
    transaction.ran = value("ran") == L"1";
    transaction.indexed = value("indexed") == L"1";
    transaction.earlier = value("earlier");
    transaction.development = value("profile") == L"development";
    transaction.error = value("error");
    bool known = false;
    for (size_t i = 0; i < std::size(steps); ++i)
        if (value("step") == steps[i]) { transaction.step = static_cast<Step>(i); known = true; }
    if (!known || !versionName(transaction.from) || !versionName(transaction.to) ||
        (!transaction.earlier.empty() && !versionName(transaction.earlier))) return std::nullopt;
    return transaction;
}
namespace {
// Why no update may be started: the record of the last one has the last word on what is still to be put back, so
// one that cannot be read counts as well. Empty when nothing stands in the way. As the installer's inspectUpdate().
std::wstring updateInTheWay(const Layout& layout) {
    const auto record = readRecord(layout.transactionState());
    if (record.state == RecordState::missing) return {};
    const auto transaction = record.state == RecordState::present ? parseTransaction(record.values) : std::nullopt;
    if (!transaction)
        return L"更新の記録を読めません。もう一度実行しても続くときは、インストーラーで修復してください";
    return interrupted(*transaction) ? L"前の更新が終わっていません。復旧を先に実行します" : std::wstring{};
}
}
bool interrupted(const Transaction& transaction) {
    return transaction.step != Step::completed && transaction.step != Step::failed;
}
bool interrupted(const Layout& layout) {
    const auto transaction = readTransaction(layout);
    return transaction && interrupted(*transaction);
}
std::optional<std::wstring> settledVersion(const Layout& layout) {
    const auto installation = readInstallation(layout);
    if (!installation || !updateInTheWay(layout).empty()) return std::nullopt;
    return installation->current;
}
Status applyUpdate(Environment& environment, Platform& platform) {
    Run run(environment, platform);
    const auto& layout = environment.layout;
    const auto installation = readInstallation(layout);
    if (!installation) return run.refuse(L"インストールの状態を読めません");
    if (const auto why = updateInTheWay(layout); !why.empty()) return run.refuse(why);
    const auto offered = storedOffer(environment);
    if (!offered.accepted()) return run.refuse(refusalText(offered.refusal));
    const auto to = offered.manifest->version.text();
    const auto staged = layout.staging() / to;
    std::wstring error;
    // The staged files are not believed for being there: they are checked against the signed list.
    if (!versionName(to) || to == installation->current || !noReparsePoints(layout.root, staged) ||
        !verifyFiles(staged, offered.manifest->files, error))
        return run.refuse(L"更新の準備ができていません。もう一度ダウンロードしてください");
    if (!usableVersion(layout, installation->current, error)) return run.refuse(error);
    Transaction transaction;
    transaction.from = installation->current;
    transaction.to = to;
    transaction.step = Step::applying;
    transaction.earlier = installation->previous;
    transaction.development = environment.development;
    if (!write(layout, transaction)) return run.refuse(L"更新の記録を書けません");
    reach(environment.fault, "applying");
    run.status.state = State::applying;
    publish(environment, run.status);
    if (!platform.stop(error)) return run.abandon(transaction, error);
    if (!takeSnapshot(environment, to))
        return run.abandon(transaction, L"設定の控えを作れないため中止しました");
    transaction.indexed = true;
    reach(environment.fault, "snapshot");
    const auto target = layout.version(to);
    if (!makeDirectories(layout.versions()) || !noReparsePoints(layout.root, target) || !removeTree(target) ||
        !MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
        return run.abandon(transaction, L"新しい版を配置できないため中止しました");
    reach(environment.fault, "placed");
    return run.activate(transaction);
}
Status rollbackUpdate(Environment& environment, Platform& platform) {
    Run run(environment, platform);
    const auto& layout = environment.layout;
    const auto installation = readInstallation(layout);
    if (!installation || installation->previous.empty()) return run.refuse(L"戻せる版がありません");
    if (const auto why = updateInTheWay(layout); !why.empty()) return run.refuse(why);
    std::wstring error;
    if (!usableVersion(layout, installation->previous, error)) return run.refuse(error);
    Transaction transaction;
    transaction.from = installation->current;
    transaction.to = installation->previous;
    transaction.step = Step::applying;
    transaction.manual = true;
    transaction.earlier = installation->previous;
    transaction.development = environment.development;
    if (!write(layout, transaction)) return run.refuse(L"更新の記録を書けません");
    run.status.state = State::applying;
    publish(environment, run.status);
    if (!platform.stop(error)) return run.abandon(transaction, error);
    // For the case that the older version does not start, and for the user to recover newer settings from.
    if (!takeSnapshot(environment, beforeRollback))
        return run.abandon(transaction, L"設定の控えを作れないため中止しました");
    transaction.indexed = true;
    // Settings stay as they are, unless the version returned to could not read them: then the copy
    // taken before the update goes back.
    const auto before = layout.snapshots() / transaction.from;
    std::error_code code;
    std::optional<Settings> files;
    const bool present = fs::exists(before, code);
    if (present) files = verifySnapshot(layout, before, false);
    if (code || (present && !files))
        return run.abandon(transaction, L"更新前の設定の控えを確認できないため中止しました");
    const auto oldSchema = files ? settingsSchema(before / L"settings.json") : 0;
    if (oldSchema && settingsSchema(environment.data / L"settings.json") > oldSchema) {
        // Recorded before the live settings are touched, so that a cut here puts them back.
        transaction.ran = true;
        if (!write(layout, transaction)) return run.abandon(transaction, L"更新の記録を書けないため中止しました");
        if (!files || !copySettings(before, environment.data, *files))
            return run.undo(transaction, L"設定を戻せないため中止しました", true);
        reach(environment.fault, "restored");
    }
    return run.activate(transaction);
}
Status recoverUpdate(Environment& environment, Platform& platform, bool launch) {
    Run run(environment, platform);
    const auto& layout = environment.layout;
    const auto transaction = readTransaction(layout);
    if (!transaction || transaction->step == Step::completed || transaction->step == Step::failed) {
        const auto installation = readInstallation(layout);
        if (launch && installation) platform.launch(program(layout, installation->current));
        return run.status;
    }
    // The settings copies belong to one profile; the other one's must not be overwritten with them.
    if (transaction->development != environment.development)
        return run.refuse(L"別のプロファイルの更新が途中です");
    log(L"Update: recovering an interrupted transaction");
    return run.undo(*transaction, L"更新が途中で止まったため、元の版に戻しました。", launch);
}
}
