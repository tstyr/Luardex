// LuardexSetup.exe [--dev-profile] [--silent] [--dir <folder>] [install options]
// LuardexSetup.exe [--dev-profile] --uninstall [--silent] [--delete-data] [--dir <folder>]
//
// Install options: --[no-]start-menu, --[no-]desktop-shortcut, --[no-]autostart, --allow-downgrade,
// --discard-update-record, --launch. Running it over an existing installation updates or repairs it.
// --discard-update-record repairs over a damaged record of an unfinished update, or a damaged copy of the
// settings from before it: they are not restored, and the record is set aside.
// Exit codes: 0 done, 1 failed, 2 wrong arguments, 3 Luardex or its updater still running,
// 4 a newer version is installed.
#include "app/app_ids.h"
#include "core/storage.h"
#include "recovery/recovery.h"
#include "setup/resource.h"
#include "setup/setup.h"
#include "update/files.h"
#include "update/process_platform.h"
#include "luardex_version.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winrt/base.h>

namespace {
using namespace dx;
using namespace dx::update;
using namespace dx::setup;
namespace fs = std::filesystem;

struct Arguments {
    bool silent{}, uninstall{}, deleteData{}, launch{};
    Choices choices;
    fs::path directory;
};
std::optional<Arguments> parse(const std::vector<std::wstring>& list) {
    Arguments result;
    for (size_t i = 0; i < list.size(); ++i) {
        const auto& argument = list[i];
        if (argument == L"--silent") result.silent = true;
        else if (argument == L"--uninstall") result.uninstall = true;
        else if (argument == L"--delete-data") result.deleteData = true;
        else if (argument == L"--launch") result.launch = true;
        else if (argument == L"--start-menu") result.choices.startMenu = true;
        else if (argument == L"--no-start-menu") result.choices.startMenu = false;
        else if (argument == L"--desktop-shortcut") result.choices.desktopShortcut = true;
        else if (argument == L"--no-desktop-shortcut") result.choices.desktopShortcut = false;
        else if (argument == L"--autostart") result.choices.autostart = true;
        else if (argument == L"--no-autostart") result.choices.autostart = false;
        else if (argument == L"--allow-downgrade") result.choices.allowDowngrade = true;
        else if (argument == L"--discard-update-record") result.choices.discardUpdate = true;
        else if (argument == L"--dir" && i + 1 < list.size()) {
            result.directory = fs::path(list[++i]).make_preferred().lexically_normal();
            if (!result.directory.has_filename()) result.directory = result.directory.parent_path();
        } else return std::nullopt;
    }
    if (result.deleteData && !result.uninstall) return std::nullopt; // Never a side effect of installing.
    return result;
}
fs::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR text{};
    fs::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &text))) result = text;
    CoTaskMemFree(text);
    return result;
}
fs::path ownPath() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}
fs::path temporaryFolder() {
    wchar_t path[MAX_PATH + 1]{};
    return GetTempPathW(MAX_PATH + 1, path) ? fs::path(path) : fs::path();
}
// The payload, written out of the program's resources into a folder of its own.
struct Unpacked {
    fs::path folder;
    std::optional<Payload> payload;
    Unpacked() {
        folder = temporaryFolder() / (L"LuardexSetup-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
            std::to_wstring(GetTickCount64()));
        if (!CreateDirectoryW(folder.c_str(), nullptr)) return;
        if (!write(IDR_PAYLOAD, folder / L"payload.zip") || !write(IDR_PAYLOAD_LIST, folder / L"files.list")) return;
        if (auto files = readFileList(folder))
            payload = Payload{folder / L"payload.zip", std::move(*files), LUARDEX_VERSION_WIDE};
    }
    ~Unpacked() { removeTree(folder); }
    static bool write(int resource, const fs::path& file) {
        const HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(resource), RT_RCDATA);
        const HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
        const void* bytes = loaded ? LockResource(loaded) : nullptr;
        const DWORD size = found ? SizeofResource(nullptr, found) : 0;
        if (!bytes) return false;
        const HANDLE output = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (output == INVALID_HANDLE_VALUE) return false;
        DWORD written{};
        const bool ok = WriteFile(output, bytes, size, &written, nullptr) && written == size;
        CloseHandle(output);
        return ok;
    }
};
ProcessPlatform platformFor(const fs::path& root, bool development, bool uninstalling) {
    PlatformOptions options;
    options.layout.root = root;
    options.windowClass = barClass;
    options.mutex = instanceMutex;
    // Removing shows the taskbar even when the record of having hidden it is gone.
    options.restoreShell = [uninstalling] { return restoreTaskbar(uninstalling, 10000, false); };
    options.sameProfile = [development](void* window) {
        return (GetPropW(static_cast<HWND>(window), developmentBarProperty) != nullptr) == development;
    };
    return ProcessPlatform(std::move(options));
}
// A running program cannot delete its own file, but it can move it out of the directory.
void removeSelf(const fs::path& self, const fs::path& root) {
    const auto away = temporaryFolder() / (L"LuardexSetup-removed-" + std::to_wstring(GetTickCount64()) + L".exe");
    if (MoveFileExW(self.c_str(), away.c_str(), 0)) {
        RemoveDirectoryW(root.c_str());
        return;
    }
    // Another drive: a command that waits for this process to end. The paths hold no quote or %.
    if (self.wstring().find_first_of(L"\"%") != std::wstring::npos) return;
    wchar_t system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system, MAX_PATH)) return;
    const auto shell = fs::path(system) / L"cmd.exe";
    std::wstring command = L"\"" + shell.wstring() + L"\" /d /q /s /c \"ping -n 4 127.0.0.1 >nul & del /f /q \"" +
        self.wstring() + L"\" & rmdir \"" + root.wstring() + L"\"\"";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if (CreateProcessW(shell.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
            temporaryFolder().c_str(), &startup, &child)) {
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
    }
}
void startInstalled(const fs::path& root, bool development) {
    const auto program = root / L"Luardex.exe";
    ShellExecuteW(nullptr, L"open", program.c_str(), development ? L"--dev-profile" : nullptr, root.c_str(),
        SW_SHOWNORMAL);
}
void show(const Report& report) {
    MessageBoxW(nullptr, report.message.c_str(), L"Luardex",
        MB_OK | (report.outcome == Outcome::ok ? MB_ICONINFORMATION : MB_ICONERROR));
}

struct Dialog {
    Arguments* arguments;
    fs::path suggested;
};
void browse(HWND dialog) {
    winrt::com_ptr<IFileOpenDialog> picker;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(picker.put()))))
        return;
    DWORD options{};
    picker->GetOptions(&options);
    picker->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    winrt::com_ptr<IShellItem> item;
    PWSTR text{};
    if (FAILED(picker->Show(dialog)) || FAILED(picker->GetResult(item.put())) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &text))) return;
    fs::path chosen = text;
    CoTaskMemFree(text);
    std::error_code error;
    // A folder with other things in it gets one of its own inside.
    if (!fs::is_empty(chosen, error) && !fileExists(chosen / L"install.state")) chosen /= L"Luardex";
    SetDlgItemTextW(dialog, IDC_DIRECTORY, chosen.c_str());
}
INT_PTR CALLBACK installDialog(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(window, DWLP_USER, lParam);
        const auto& dialog = *reinterpret_cast<Dialog*>(lParam);
        const auto& choices = dialog.arguments->choices;
        SetDlgItemTextW(window, IDC_DIRECTORY, dialog.suggested.c_str());
        CheckDlgButton(window, IDC_START_MENU, choices.startMenu.value_or(true));
        CheckDlgButton(window, IDC_DESKTOP, choices.desktopShortcut.value_or(false));
        CheckDlgButton(window, IDC_AUTOSTART, choices.autostart.value_or(false));
        CheckDlgButton(window, IDC_LAUNCH, TRUE);
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;
    if (LOWORD(wParam) == IDC_BROWSE) { browse(window); return TRUE; }
    if (LOWORD(wParam) == IDCANCEL) { EndDialog(window, IDCANCEL); return TRUE; }
    if (LOWORD(wParam) != IDOK) return FALSE;
    auto& arguments = *reinterpret_cast<Dialog*>(GetWindowLongPtrW(window, DWLP_USER))->arguments;
    wchar_t text[1024]{};
    GetDlgItemTextW(window, IDC_DIRECTORY, text, static_cast<int>(std::size(text)));
    arguments.directory = fs::path(text).make_preferred().lexically_normal();
    if (!arguments.directory.has_filename()) arguments.directory = arguments.directory.parent_path();
    arguments.choices.startMenu = IsDlgButtonChecked(window, IDC_START_MENU) == BST_CHECKED;
    arguments.choices.desktopShortcut = IsDlgButtonChecked(window, IDC_DESKTOP) == BST_CHECKED;
    arguments.choices.autostart = IsDlgButtonChecked(window, IDC_AUTOSTART) == BST_CHECKED;
    arguments.launch = IsDlgButtonChecked(window, IDC_LAUNCH) == BST_CHECKED;
    EndDialog(window, IDOK);
    return TRUE;
}
// For an existing installation: repair (or update), or remove. 0 for neither.
int chooseForExisting(const RepairOffer& offer) {
    const std::wstring own = LUARDEX_VERSION_WIDE;
    const auto& installed = offer.installed;
    std::wstring content = L"バージョン " + installed + L" がインストールされています。";
    // An automatic update leaves the older installer behind, which cannot repair what is newer than itself.
    if (!offer.repair) content += offer.from.empty()
        ? std::wstring(L"\n修復するには、同じ版か新しい版の LuardexSetup.exe をダウンロードしてください。")
        : L"\n前の更新が途中です。修復するには、" + offer.from + L" の LuardexSetup.exe を実行してください。";
    if (offer.discardUpdate) content += L"\n前の更新の記録か設定の控えが壊れています。";
    const auto action = installed == own ? std::wstring(L"修復する") : own + L" にする";
    std::wstring repair = action + (installed == own
        ? L"\nプログラムのファイルを入れ直します。設定は変わりません。" : L"\n設定は引き継ぎます。");
    if (offer.discardUpdate)
        repair = action + L"\n更新前の設定へは戻せません。壊れた記録を退避し、今の設定のまま入れ直します。";
    else if (offer.returning)
        repair = L"修復する\n途中で止まった更新を取り消して " + own + L" に戻します。設定も更新前に戻ることがあります。";
    const TASKDIALOG_BUTTON buttons[]{{100, repair.c_str()},
        {101, L"アンインストールする\n標準のタスクバーを戻して、プログラムを削除します。"}};
    TASKDIALOGCONFIG config{sizeof(config)};
    config.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
    config.pszWindowTitle = L"Luardex";
    config.pszMainInstruction = L"Luardex のセットアップ";
    config.pszContent = content.c_str();
    config.pButtons = offer.repair ? buttons : buttons + 1;
    config.cButtons = offer.repair ? 2 : 1;
    config.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    int pressed{};
    if (FAILED(TaskDialogIndirect(&config, &pressed, nullptr, nullptr))) return 0;
    return pressed == 100 || pressed == 101 ? pressed : 0;
}
// For a folder chosen in the install window that holds a damaged record of an unfinished update.
bool confirmDiscard() {
    TASKDIALOGCONFIG config{sizeof(config)};
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    config.pszWindowTitle = L"Luardex";
    config.pszMainInstruction = L"前の更新の記録か設定の控えが壊れています";
    config.pszContent = L"更新前の設定へは戻せません。壊れた記録を退避し、今の設定のまま修復しますか。";
    config.dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
    config.nDefaultButton = IDCANCEL;
    int pressed{};
    return SUCCEEDED(TaskDialogIndirect(&config, &pressed, nullptr, nullptr)) && pressed == IDOK;
}
bool confirmUninstall(bool& deleteData) {
    TASKDIALOGCONFIG config{sizeof(config)};
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    config.pszWindowTitle = L"Luardex";
    config.pszMainInstruction = L"Luardex をアンインストールしますか";
    config.pszContent = L"実行中の Luardex は終了し、標準のタスクバーを戻します。";
    config.pszVerificationText = L"設定とプラグインも削除する（元に戻せません）";
    config.dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
    config.nDefaultButton = IDCANCEL;
    int pressed{};
    BOOL checked = deleteData;
    if (FAILED(TaskDialogIndirect(&config, &pressed, nullptr, &checked)) || pressed != IDOK) return false;
    deleteData = checked != FALSE;
    return true;
}

int run(std::vector<std::wstring>& list) {
    const auto profile = takeDataProfile(list);
    if (!profile) return static_cast<int>(Outcome::usage);
    setDataProfile(*profile);
    auto arguments = parse(list);
    if (!arguments) return static_cast<int>(Outcome::usage);
    const bool development = *profile == DataProfile::development;

    Places places;
    places.development = development;
    if (development) places.product = L"Luardex Dev";
    places.programs = knownFolder(FOLDERID_Programs);
    places.desktop = knownFolder(FOLDERID_Desktop);
    places.data = dataPath();
    if (places.programs.empty() || places.desktop.empty() || places.data.empty())
        return static_cast<int>(Outcome::failed);

    const auto self = ownPath();
    fs::path root = arguments->directory;
    // Started from an installation directory, it works on that installation.
    if (root.empty() && readInstallation(Layout{self.parent_path()})) root = self.parent_path();
    if (root.empty()) root = registeredRoot(places).value_or(fs::path());
    const bool installed = !root.empty() && readInstallation(Layout{root}).has_value();
    if (root.empty()) root = knownFolder(FOLDERID_UserProgramFiles) / (development ? L"LuardexDev" : L"Luardex");
    root = longForm(root);

    // What the window said when its repair or its question was answered with yes; judged again below.
    std::optional<RepairOffer> shown;
    bool repairButton = false;
    if (!arguments->silent && !arguments->uninstall && installed && arguments->directory.empty()) {
        const auto offer = repairOffer(root, LUARDEX_VERSION_WIDE);
        const int chosen = chooseForExisting(offer);
        if (!chosen) return 0;
        arguments->uninstall = chosen == 101;
        repairButton = chosen == 100;
        if (repairButton) shown = offer;
    } else if (!arguments->silent && !arguments->uninstall) {
        Dialog dialog{&*arguments, root};
        if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_INSTALL), nullptr, installDialog,
                reinterpret_cast<LPARAM>(&dialog)) != IDOK) return 0;
        root = longForm(arguments->directory);
        const auto offer = repairOffer(root, LUARDEX_VERSION_WIDE);
        if (!arguments->choices.discardUpdate && offer.discardUpdate) {
            if (!confirmDiscard()) return 0;
            shown = offer;
        }
    }
    if (!arguments->silent && arguments->uninstall && !confirmUninstall(arguments->deleteData)) return 0;

    // The updater's mutex: neither starts while the other changes the installation.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\Luardex.Updater");
    const bool owned = single && GetLastError() != ERROR_ALREADY_EXISTS;
    const auto release = [&] {
        if (!single) return;
        if (owned) ReleaseMutex(single);
        CloseHandle(single);
        single = nullptr;
    };
    Report report;
    bool removeOwnCopy = false;
    if (!owned) {
        report = {Outcome::running, L"更新かインストールが実行中です。終わってから実行してください"};
    } else {
        const auto wait = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        auto platform = platformFor(root, development, arguments->uninstall);
        if (arguments->uninstall) {
            std::error_code error;
            const bool ownCopy = fs::equivalent(self, root / setupName, error);
            report = uninstall(places, root, arguments->deleteData, platform, self);
            removeOwnCopy = report.outcome == Outcome::ok && ownCopy;
        } else {
            std::optional<Choices> choices = arguments->choices;
            if (shown) choices = acceptRepair(*shown, repairOffer(root, LUARDEX_VERSION_WIDE), *choices, repairButton);
            if (!choices) {
                report = {Outcome::failed, L"画面を開いている間に、インストールの状態が変わりました。何も変更していません。"
                                           L"LuardexSetup.exe を開き直してください"};
            } else {
                const Unpacked unpacked;
                report = unpacked.payload
                    ? install(places, root, *unpacked.payload, *choices, platform, self)
                    : Report{Outcome::failed, L"インストーラーの中身を取り出せません"};
            }
        }
        SetCursor(wait);
    }
    // Not after deleting the data: the log would bring the folder back.
    if (!(arguments->uninstall && arguments->deleteData && report.outcome == Outcome::ok))
        log(L"Setup: " + report.message);
    // Nothing changes any more. Luardex started while the result is shown, as the message may ask, or by
    // --launch must not wait for the mutex. An installer that is to move itself away keeps it until then.
    if (!removeOwnCopy) release();
    if (!arguments->silent) show(report);
    // Only now: the command for another drive deletes this program shortly after it is started.
    if (removeOwnCopy) removeSelf(self, root);
    if (report.outcome == Outcome::ok && arguments->launch && !arguments->uninstall) startInstalled(root, development);
    return static_cast<int>(report.outcome);
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Whatever Windows loads for this program later is not looked for beside it either.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    // Do not hold the installation directory open as the working directory.
    SetCurrentDirectoryW(temporaryFolder().c_str());
    int argc{};
    const auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> arguments;
    for (int i = 1; argv && i < argc; ++i) arguments.emplace_back(argv[i]);
    if (argv) LocalFree(argv);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    try {
        return run(arguments);
    } catch (const winrt::hresult_error& error) {
        log(L"Setup failed: " + std::wstring{error.message()});
    } catch (const std::exception&) {
        log(L"Setup failed");
    }
    return static_cast<int>(Outcome::failed);
}
