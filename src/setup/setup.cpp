#include "setup/setup.h"
#include "core/storage.h"
#include "update/files.h"
#include <windows.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <winrt/base.h>

namespace dx::setup {
namespace fs = std::filesystem;
using namespace dx::update;
namespace {
// The entries an installation consists of. Nothing else in the directory is ever removed.
constexpr const wchar_t* ownEntries[] = {L"versions", L"updates", L"install.state", L"Luardex.exe", setupName,
    markerName};
// What a run that was cut off while writing one of them leaves behind.
bool leftover(const std::wstring& name) {
    const auto starts = [&](const std::wstring& prefix) {
        return name.size() > prefix.size() &&
            CompareStringOrdinal(name.c_str(), static_cast<int>(prefix.size()), prefix.c_str(), -1, TRUE) == CSTR_EQUAL;
    };
    return starts(L"install.state.tmp-") || starts(std::wstring(markerName) + L".tmp-") ||
        CompareStringOrdinal(name.c_str(), -1, L"LuardexSetup.exe.new", -1, TRUE) == CSTR_EQUAL;
}
void removeLeftovers(const fs::path& root) {
    std::error_code code;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(root, code))
        if (leftover(entry.path().filename().wstring())) files.push_back(entry.path());
    for (const auto& file : files) DeleteFileW(file.c_str());
}
// The marker the installer writes before anything else. It tells its own directory from one that
// merely holds the same names, and says which profile the installation belongs to.
std::string markerText(bool development) {
    return std::string("luardex-setup 1\nprofile=") + (development ? "development" : "release") + "\n";
}
std::optional<bool> markedProfile(const fs::path& root) {
    const auto text = readSmallFile(root / markerName, 256);
    if (text == markerText(false)) return false;
    if (text == markerText(true)) return true;
    return std::nullopt;
}
// An installation of the other profile is never repaired or removed: its menu entries, registry values
// and settings are others than the ones in Places.
bool otherProfile(const Places& places, const fs::path& root, std::wstring& error) {
    const auto marked = markedProfile(root);
    if (!marked || *marked == places.development) return false;
    error = *marked ? L"開発版のインストールです。--dev-profile を付けて実行してください"
                    : L"製品版のインストールです。--dev-profile を付けずに実行してください";
    return true;
}

bool same(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}
// Whether path is directory or lies below it.
bool within(const fs::path& path, const fs::path& directory) {
    auto part = path.begin();
    for (const auto& wanted : directory) {
        if (wanted.empty()) continue;
        if (part == path.end() || !same(part->wstring(), wanted.wstring())) return false;
        ++part;
    }
    return true;
}
std::wstring quoted(const fs::path& path) { return L"\"" + path.wstring() + L"\""; }
std::wstring profileArguments(const Places& places) { return places.development ? L"--dev-profile" : L""; }

struct Key {
    HKEY value{};
    ~Key() { if (value) RegCloseKey(value); }
};
std::optional<std::wstring> readValue(const std::wstring& key, const wchar_t* name) {
    wchar_t text[2048]{};
    DWORD size = sizeof(text);
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, text, &size) != ERROR_SUCCESS)
        return std::nullopt;
    return std::wstring(text);
}
bool setText(HKEY key, const wchar_t* name, const std::wstring& value) {
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
bool setNumber(HKEY key, const wchar_t* name, DWORD value) {
    return RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) ==
        ERROR_SUCCESS;
}
bool createKey(const std::wstring& path, Key& key) {
    return RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key.value,
        nullptr) == ERROR_SUCCESS;
}
std::wstring uninstallKey(const Places& places) { return places.registry + L"\\Uninstall\\" + places.product; }
std::wstring runKey(const Places& places) { return places.registry + L"\\Run"; }
std::wstring runCommand(const Places& places, const fs::path& root) {
    auto command = quoted(root / L"Luardex.exe");
    if (places.development) command += L" " + profileArguments(places);
    return command;
}
bool removeRunValue(const Places& places) {
    Key key;
    return RegOpenKeyExW(HKEY_CURRENT_USER, runKey(places).c_str(), 0, KEY_SET_VALUE, &key.value) == ERROR_SUCCESS &&
        RegDeleteValueW(key.value, places.product.c_str()) == ERROR_SUCCESS;
}
// Whether the automatic start entry starts this installation.
bool startsThis(const Places& places, const fs::path& root) {
    const auto command = readValue(runKey(places), places.product.c_str());
    return command && same(*command, runCommand(places, root));
}

bool saveLink(const fs::path& link, const fs::path& target, const std::wstring& arguments) {
    winrt::com_ptr<IShellLinkW> shell;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shell.put()))) ||
        FAILED(shell->SetPath(target.c_str())) || FAILED(shell->SetArguments(arguments.c_str())) ||
        FAILED(shell->SetWorkingDirectory(target.parent_path().c_str()))) return false;
    const auto file = shell.try_as<IPersistFile>();
    return file && makeDirectories(link.parent_path()) && SUCCEEDED(file->Save(link.c_str(), TRUE));
}
// Whether the shortcut at link leads into this installation: another one of the same name is left alone.
bool linksHere(const fs::path& link, const fs::path& root) {
    if (!fileExists(link)) return false;
    winrt::com_ptr<IShellLinkW> shell;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(shell.put()))))
        return false;
    const auto file = shell.try_as<IPersistFile>();
    wchar_t target[MAX_PATH]{};
    if (!file || FAILED(file->Load(link.c_str(), STGM_READ)) ||
        FAILED(shell->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH))) return false;
    return same(target, (root / L"Luardex.exe").wstring());
}
fs::path linkIn(const fs::path& folder, const Places& places) { return folder / (places.product + L".lnk"); }
// Also one that was made read-only.
bool removeLink(const fs::path& link) {
    return DeleteFileW(link.c_str()) ||
        (SetFileAttributesW(link.c_str(), FILE_ATTRIBUTE_NORMAL) && DeleteFileW(link.c_str()));
}

bool replaceFile(const fs::path& from, const fs::path& to) {
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}
bool copyOver(const fs::path& from, const fs::path& to) {
    const fs::path temporary = to.wstring() + L".new";
    if (!CopyFileW(from.c_str(), temporary.c_str(), FALSE)) return false;
    if (replaceFile(temporary, to)) return true;
    DeleteFileW(temporary.c_str());
    return false;
}
Report failed(const std::wstring& message) { return {Outcome::failed, message}; }
// Moves the settings copies that cannot be used out of the way of later rollbacks, kept under the same
// suffix as the record. Not below snapshots: every update removes what it does not know there.
bool setAsideCopies(const Layout& layout, const UpdateState& update, const std::wstring& suffix) {
    // A junction there is left alone: what it leads to is not part of the installation.
    if (!noReparsePoints(layout.root, layout.snapshots())) return true;
    std::error_code code;
    std::vector<fs::path> copies;
    for (const auto& entry : fs::directory_iterator(layout.snapshots(), code)) copies.push_back(entry.path());
    for (const auto& copy : copies) {
        const auto name = copy.filename().wstring();
        if (!versionName(name) && name != L"before-rollback") continue;
        Transaction check;
        check.to = name;
        if (const auto& needed = update.transaction;
                needed && name == (needed->manual ? std::wstring(L"before-rollback") : needed->to))
            check.indexed = needed->indexed;
        if (rollbackSnapshot(layout, check) == SnapshotState::damaged &&
            !MoveFileExW(copy.c_str(), (layout.updates() / (L"snapshot-" + name + suffix)).c_str(),
                MOVEFILE_WRITE_THROUGH)) return false;
    }
    return true;
}
}

fs::path longForm(const fs::path& path) {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetLongPathNameW(path.c_str(), buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length && length < buffer.size()) {
        buffer.resize(length);
        return buffer;
    }
    // Not there (yet): expand what does exist.
    const auto parent = path.parent_path();
    return parent.empty() || parent == path ? path : longForm(parent) / path.filename();
}

bool acceptableRoot(const Places& places, const fs::path& root, std::wstring& error) {
    const auto text = root.wstring();
    if (!root.is_absolute() || !root.has_relative_path() || text.size() > 180 || text.starts_with(L"\\\\") ||
        text.find_first_of(L"\"%") != std::wstring::npos || root != root.lexically_normal()) {
        error = L"インストール先には、ドライブ内のフォルダーを絶対パスで指定してください";
        return false;
    }
    if (places.data.empty() || within(root, places.data) || within(places.data, root)) {
        error = L"インストール先は、設定の保存先と別のフォルダーにしてください";
        return false;
    }
    std::error_code code;
    if (!fs::exists(root, code)) return true;
    if (!fs::is_directory(root, code) || isReparsePoint(root)) {
        error = L"インストール先がフォルダーではありません";
        return false;
    }
    bool empty = true, foreign = false;
    for (const auto& entry : fs::directory_iterator(root, code)) {
        const auto name = entry.path().filename().wstring();
        empty = false;
        if (!leftover(name) && std::none_of(std::begin(ownEntries), std::end(ownEntries),
                [&](const wchar_t* own) { return same(name, own); })) foreign = true;
    }
    if (code) { error = L"インストール先を読めません"; return false; }
    // The names alone are not enough: a portable copy or a folder of the user's own may have the same ones.
    if (!empty && (foreign || (!markedProfile(root) && !readInstallation(Layout{root})))) {
        error = L"インストール先に別のファイルがあります。空のフォルダーを指定してください";
        return false;
    }
    return !otherProfile(places, root, error);
}
UpdateState inspectUpdate(const Layout& layout) {
    using Kind = UpdateState::Kind;
    // Judged from one read: a file that is let go in between must not pass for a damaged one.
    std::string bytes;
    switch (readFile(layout.transactionState(), recordLimit, bytes)) {
    case FileRead::missing: return {Kind::settled};
    case FileRead::unavailable: return {Kind::unreadable};
    case FileRead::unusable: return {Kind::damaged};
    case FileRead::ok: break;
    }
    const auto record = parseRecord(bytes);
    const auto transaction = record.state == RecordState::present ? parseTransaction(record.values) : std::nullopt;
    if (!transaction) return {Kind::damaged};
    if (transaction->step == Step::completed || transaction->step == Step::failed) return {Kind::settled};
    // Only a version that ran makes a recovery put the copy back.
    if (transaction->ran) switch (rollbackSnapshot(layout, *transaction)) {
    case SnapshotState::unavailable: return {Kind::unreadable};
    case SnapshotState::damaged: return {Kind::unrestorable, transaction};
    case SnapshotState::usable: break;
    }
    return {Kind::pending, transaction};
}
RepairOffer repairOffer(const fs::path& root, const std::wstring& version) {
    using Kind = UpdateState::Kind;
    const Layout layout{root};
    const auto installation = readInstallation(layout);
    const auto have = installation ? parseVersion(installation->current) : std::nullopt;
    const auto own = parseVersion(version);
    const auto update = inspectUpdate(layout);
    RepairOffer offer;
    if (installation) offer.installed = installation->current;
    if (update.kind == Kind::pending) offer.from = update.transaction->from;
    offer.returning = update.transaction && update.transaction->from == version;
    // An older installer cannot repair what is newer than itself, unless an update is to return to it.
    offer.repair = offer.returning || !(have && own && compareVersions(*have, *own) > 0);
    offer.discardUpdate = offer.repair && (update.kind == Kind::damaged || update.kind == Kind::unrestorable);
    return offer;
}
std::optional<Choices> acceptRepair(const RepairOffer& shown, const RepairOffer& now, Choices given, bool repairButton) {
    if (shown != now) return std::nullopt;
    if (repairButton && now.returning) given.allowDowngrade = true;
    if (now.discardUpdate) given.discardUpdate = true;
    return given;
}
std::optional<fs::path> registeredRoot(const Places& places) {
    const auto location = readValue(uninstallKey(places), L"InstallLocation");
    if (!location || location->empty()) return std::nullopt;
    return fs::path(*location);
}

Report install(const Places& places, const fs::path& given, const Payload& payload, const Choices& choices,
    Platform& platform, const fs::path& self, const Fault& fault) {
    const auto root = longForm(given);
    std::wstring error;
    if (!acceptableRoot(places, root, error)) return failed(error);
    const auto version = parseVersion(payload.version);
    if (!version || !versionName(payload.version)) return failed(L"インストーラーの版が不正です");
    const Layout layout{root};
    auto installation = readInstallation(layout);
    // The setup entry point holds the updater mutex. Never switch versions over a recoverable transaction.
    if (!noReparsePoints(root, layout.transactionState())) return failed(L"更新の記録を確認できません");
    using Kind = UpdateState::Kind;
    const auto update = inspectUpdate(layout);
    const auto& transaction = update.transaction;
    if (update.kind == Kind::unreadable)
        return failed(L"更新の記録か設定の控えを読めません。使用中のファイルを閉じてから、もう一度実行してください");
    const bool pending = update.kind == Kind::pending;
    if (transaction && (transaction->development != places.development ||
            (pending && transaction->from != payload.version)))
        return failed(L"前の更新が途中です。Luardex を起動して復旧してください。戻す版が壊れている場合は " +
            transaction->from + L" のインストーラーで修復してください");
    // No recovery can finish these. They are given up only with consent, and the record is kept.
    const bool discardRecord = update.kind == Kind::damaged || update.kind == Kind::unrestorable;
    if (discardRecord && !choices.discardUpdate)
        return failed((update.kind == Kind::damaged
            ? std::wstring(L"更新の記録が壊れています。")
            : std::wstring(L"設定の控えが欠けているか変わっているため、前の更新を復旧できません。"
                           L"保全していた控えがあれば戻してください。")) +
            L"更新前の設定へ戻さず、今の設定のまま修復するには、--discard-update-record を付けて実行してください");
    if (installation && !choices.allowDowngrade) {
        const auto current = parseVersion(installation->current);
        if (current && compareVersions(*current, *version) > 0)
            return {Outcome::newer, L"新しい版（" + installation->current + L"）がインストールされています"};
    }
    const bool existing = installation.has_value();
    const auto startLink = linkIn(places.programs, places);
    const auto desktopLink = linkIn(places.desktop, places);
    const bool startMenu = choices.startMenu.value_or(existing ? linksHere(startLink, root) : true);
    const bool desktop = choices.desktopShortcut.value_or(existing && linksHere(desktopLink, root));
    const bool autostart = choices.autostart.value_or(existing && startsThis(places, root));

    // Everything is unpacked and checked before anything of an existing installation is touched.
    const auto staging = layout.staging() / L"setup";
    // Checked first: creating the folders would already write through a junction.
    if (!noReparsePoints(root, staging) || !makeDirectories(root) ||
        !dx::atomicWrite(root / markerName, markerText(places.development)))
        return failed(L"インストール先に書き込めません");
    removeLeftovers(root);
    if (!makeDirectories(layout.staging()) || !removeTree(staging)) return failed(L"インストール先に書き込めません");
    const auto discard = [&](Report report) {
        removeTree(staging);
        return report;
    };
    if (!extractPackage(payload.archive, payload.files, staging, error, fault)) return discard(failed(error));
    std::vector<PackageFile> programs;
    bool launcher = false;
    for (const auto& file : payload.files) {
        if (file.path == launcherEntry) launcher = true;
        else programs.push_back(file);
    }
    if (!launcher) return discard(failed(L"インストーラーの中身が不足しています"));
    reach(fault, "staged");

    std::error_code code;
    if (fs::exists(layout.versions(), code) && !platform.stop(error)) return discard({Outcome::running, error});
    // So that a later rollback has the settings as they were before this version ran. While a record is
    // being given up the copy waits under another name: under its own it could pass for the one the record
    // needs, and a run cut off here would then look like one that a recovery can finish.
    const auto waiting = layout.snapshots() / (payload.version + L"~new");
    const bool switching = !pending && existing && installation->current != payload.version;
    // One that an earlier run left is out of date once a run takes another copy, or a recovery can use the
    // record again; it must not take the place of a newer one later.
    if (!discardRecord && (pending || switching) && (!noReparsePoints(root, waiting) || !removeTree(waiting)))
        return discard(failed(L"設定の控えを作れないため中止しました"));
    if (switching &&
        !snapshotSettings(layout, places.data, discardRecord ? waiting.filename().wstring() : payload.version))
        return discard(failed(L"設定の控えを作れないため中止しました"));

    const auto launcherPath = layout.staging() / L"launcher.exe";
    if (!replaceFile(staging / launcherEntry, launcherPath) || !removeTree(staging / L"launcher"))
        return discard(failed(L"ファイルを配置できません"));
    const auto target = layout.version(payload.version);
    if (!makeDirectories(layout.versions()) || !noReparsePoints(root, target))
        return discard(failed(L"インストール先に書き込めません"));
    if (!fs::exists(target, code)) {
        if (!writeFileList(staging, programs) || !MoveFileExW(staging.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
            return discard(failed(L"ファイルを配置できません"));
    } else {
        // Repair: file by file, so that the version that install.state names is never missing.
        for (const auto& file : programs) {
            const auto destination = target / file.path;
            if (!noReparsePoints(root, destination) || !makeDirectories(destination.parent_path()) ||
                !replaceFile(staging / file.path, destination))
                return discard(failed(L"ファイルを置き換えられません。Luardex を終了してから再試行してください"));
        }
        if (!writeFileList(target, programs)) return discard(failed(L"ファイルの一覧を書けません"));
    }
    reach(fault, "placed");
    if (pending) {
        // Repairing 'from' is how recovery can proceed if that version or its updater was missing.
        // Do not discard its settings copy, or adopt a half-switched 'current' as the previous version.
        Environment environment{};
        environment.layout = layout;
        environment.data = places.data;
        environment.development = places.development;
        const auto result = recoverUpdate(environment, platform, false);
        const auto finished = readTransaction(layout);
        installation = readInstallation(layout);
        if (!finished || finished->step != Step::failed || !installation || installation->current != payload.version)
            return discard(failed(L"前の更新を復旧できません。" + result.message));
    }
    if (!replaceFile(launcherPath, root / L"Luardex.exe")) return discard(failed(L"起動用のファイルを置き換えられません"));
    const auto setup = root / setupName;
    if (!fs::equivalent(self, setup, code) && !copyOver(self, setup))
        return discard(failed(L"インストーラーを保存できません"));

    Installation next{payload.version, {}};
    if (installation) next.previous = installation->current != payload.version ? installation->current : installation->previous;
    // As a recovery would: a version that never reported healthy is not the one to return to.
    if (update.kind == Kind::unrestorable && !transaction->manual && next.previous == transaction->to)
        next.previous = next.current == transaction->from ? transaction->earlier : transaction->from;
    if (next.previous == next.current || (!next.previous.empty() &&
            !fileExists(layout.version(next.previous) / programName))) next.previous.clear();
    if (!writeInstallation(layout, next)) return discard(failed(L"現在の版を記録できません"));
    // Only once the repaired version is in place: until then the record keeps the launcher from starting.
    // The copies go first: cut off in between, the record still asks for this to be run again.
    if (discardRecord) {
        const auto suffix = L".invalid-" + std::to_wstring(GetTickCount64());
        if (!setAsideCopies(layout, update, suffix))
            return discard(failed(L"壊れた設定の控えを退避できません。使用中のファイルを閉じてから、もう一度実行してください"));
        reach(fault, "copies-aside");
        auto aside = layout.transactionState();
        aside += suffix;
        if (!MoveFileExW(layout.transactionState().c_str(), aside.c_str(), MOVEFILE_WRITE_THROUGH))
            return discard(failed(L"壊れた更新の記録を退避できません。使用中のファイルを閉じてから、もう一度実行してください"));
    }
    // The copy that waited takes its place once the record is out of the way, in this run or in one that
    // finishes it. Only a complete one: the list of its files is written last.
    if (fileExists(waiting / L"snapshot.index")) {
        const auto copy = layout.snapshots() / payload.version;
        if (!noReparsePoints(root, copy) || !removeTree(copy) ||
            !MoveFileExW(waiting.c_str(), copy.c_str(), MOVEFILE_WRITE_THROUGH))
            return discard(failed(L"設定の控えを置けません。使用中のファイルを閉じてから、もう一度実行してください"));
    }
    reach(fault, "switched");

    // Terminal records cannot trigger recovery. The next update replaces them.
    removeTree(layout.staging());
    removeTree(layout.download());
    std::vector<fs::path> old;
    for (const auto& entry : fs::directory_iterator(layout.versions(), code)) {
        const auto name = entry.path().filename().wstring();
        if (name != next.current && name != next.previous && versionName(name)) old.push_back(entry.path());
    }
    for (const auto& path : old) removeTree(path);
    // A damaged record of seen releases stops updates until it is reset; installing by hand resets it.
    const auto trust = places.data / L"update-trust.state";
    if (!loadTrustState(trust)) DeleteFileW(trust.c_str());

    // Listed among the apps before anything optional: a blocked shortcut must still leave a way to remove it.
    const auto program = root / L"Luardex.exe";
    const auto arguments = profileArguments(places);
    {
        Key key;
        // The profile switch is only accepted as the first argument.
        auto uninstaller = quoted(setup);
        if (places.development) uninstaller += L" " + profileArguments(places);
        uninstaller += L" --uninstall";
        unsigned long long bytes = 0;
        for (const auto& file : payload.files) bytes += file.size;
        if (!createKey(uninstallKey(places), key) || !setText(key.value, L"DisplayName", places.product) ||
            !setText(key.value, L"DisplayVersion", payload.version) || !setText(key.value, L"Publisher", L"tstyr") ||
            !setText(key.value, L"InstallLocation", root.wstring()) || !setText(key.value, L"DisplayIcon", program.wstring()) ||
            !setText(key.value, L"UninstallString", uninstaller) ||
            !setText(key.value, L"QuietUninstallString", uninstaller + L" --silent") ||
            !setNumber(key.value, L"EstimatedSize", static_cast<DWORD>(bytes / 1024)) ||
            !setNumber(key.value, L"NoModify", 1) || !setNumber(key.value, L"NoRepair", 1))
            return failed(L"インストールしましたが、アプリの一覧に登録できません");
    }

    if (startMenu ? !saveLink(startLink, program, arguments) : linksHere(startLink, root) && !removeLink(startLink))
        return failed(L"インストールしましたが、スタートメニューの登録を変更できません");
    if (desktop ? !saveLink(desktopLink, program, arguments)
                : linksHere(desktopLink, root) && !removeLink(desktopLink))
        return failed(L"インストールしましたが、デスクトップのショートカットを変更できません");
    if (autostart) {
        Key key;
        if (!createKey(runKey(places), key) || !setText(key.value, places.product.c_str(), runCommand(places, root)))
            return failed(L"インストールしましたが、自動起動を設定できません");
    } else if (startsThis(places, root) && !removeRunValue(places))
        return failed(L"インストールしましたが、自動起動を解除できません");

    return {Outcome::ok, L"インストールしました（" + payload.version + L"）"};
}

Report uninstall(const Places& places, const fs::path& given, bool deleteData, Platform& platform, const fs::path& self) {
    const auto root = longForm(given);
    const Layout layout{root};
    const auto registered = registeredRoot(places);
    const bool isRegistered = registered && same(registered->wstring(), root.wstring());
    std::wstring error;
    // Nothing is removed from a directory that does not show itself to be an installation. A registration
    // whose directory is gone is only an entry left to clean up; names alone prove nothing.
    std::error_code missing;
    if (!root.is_absolute() || !root.has_relative_path() || isReparsePoint(root) ||
        (!markedProfile(root) && !readInstallation(layout) && !(isRegistered && !fs::exists(root, missing))))
        return failed(L"このフォルダーには Luardex がインストールされていません");
    if (otherProfile(places, root, error)) return failed(error);
    if (!platform.stop(error)) return {Outcome::running, error};

    for (const auto& path : {layout.versions(), layout.updates()})
        if (!removeTree(path)) return failed(L"使用中のファイルがあります。閉じてから、もう一度アンインストールしてください");
    removeLeftovers(root);
    const auto blocked = [&](std::initializer_list<const wchar_t*> names) -> const wchar_t* {
        for (const auto* name : names) {
            const auto file = root / name;
            std::error_code code;
            if (fileExists(file) && !fs::equivalent(file, self, code) && !DeleteFileW(file.c_str())) return name;
        }
        return nullptr;
    };
    if (const auto* name = blocked({L"install.state", L"Luardex.exe"}))
        return failed(L"ファイルを削除できません: " + std::wstring(name));
    // Before what a second run starts from: the entry among the apps, the installer it names and the marker.
    if (deleteData && !places.data.empty() && !removeTree(places.data))
        return failed(L"設定の一部を削除できません。使用中のファイルを閉じてから、設定の削除を選んでもう一度アンインストールしてください");
    // The marker goes last: as long as it is there, a removal that failed part way can be run again.
    if (const auto* name = blocked({setupName, markerName}))
        return failed(L"ファイルを削除できません: " + std::wstring(name));
    // The programs are gone by now, so what cannot be removed any more does not undo the removal: it is told.
    std::wstring left;
    const auto leave = [&](const wchar_t* what) { left += (left.empty() ? L"" : L"、") + std::wstring(what); };
    for (const auto& [folder, what] : {std::pair{places.programs, L"スタートメニューのショートカット"},
            std::pair{places.desktop, L"デスクトップのショートカット"}}) {
        const auto link = linkIn(folder, places);
        // The target is gone by now; the shortcut still names it.
        if (linksHere(link, root) && !removeLink(link)) leave(what);
    }
    if (startsThis(places, root) && !removeRunValue(places)) leave(L"自動起動の設定");
    if (isRegistered) {
        const auto removed = RegDeleteKeyW(HKEY_CURRENT_USER, uninstallKey(places).c_str());
        if (removed != ERROR_SUCCESS && removed != ERROR_FILE_NOT_FOUND) leave(L"アプリの一覧の項目");
    }
    RemoveDirectoryW(root.c_str()); // Only when empty.

    std::wstring message = deleteData ? L"アンインストールし、設定とプラグインを削除しました"
                                      : L"アンインストールしました。設定とプラグインは残しています";
    if (!left.empty()) message += L"\n次の項目は削除できませんでした。手動で削除してください: " + left;
    return {Outcome::ok, message};
}
}
