// LuardexUpdater.exe [--dev-profile] check | download | apply | rollback | recover [--launch]
//
// Started when needed and gone when done. It writes what it is doing to update-status.json in the data
// directory, and an event named below cancels a running download. It never replaces its own files:
// the next version brings its own updater in its own directory.
#include "app/app_ids.h"
#include "core/storage.h"
#include "recovery/recovery.h"
#include "update/process_platform.h"
#include "update/trusted_keys.h"
#include "update/files.h"
#include "luardex_version.h"
#include <winrt/base.h>

namespace {
using namespace dx;
using namespace dx::update;

fs::path ownPath() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}
int run(std::vector<std::wstring>& arguments) {
    const auto profile = takeDataProfile(arguments);
    if (!profile || arguments.empty()) return 2;
    const auto command = arguments[0];
    const bool launch = command == L"recover" && arguments.size() == 2 && arguments[1] == L"--launch";
    if (arguments.size() != (launch ? 2u : 1u) || (command != L"check" && command != L"download" &&
            command != L"apply" && command != L"rollback" && command != L"recover")) return 2;

    // Before the record is looked at: another updater or the installer may be about to change it.
    const HANDLE single = CreateMutexW(nullptr, TRUE, updaterMutex);
    if (!single || GetLastError() == ERROR_ALREADY_EXISTS) return 4;

    // An interrupted update is recovered in the profile it was made in, whatever this run was given: its
    // settings copies belong to that one.
    bool development = *profile == DataProfile::development;
    const auto root = installRootOf(ownPath());
    if (command == L"recover" && root)
        if (const auto transaction = readTransaction(Layout{*root}); transaction && interrupted(*transaction))
            development = transaction->development;
    setDataProfile(development ? DataProfile::development : DataProfile::product);

    const HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, cancelEvent);
    if (cancel) ResetEvent(cancel);

    WinHttpTransport transport;
    Environment environment;
    if (root) environment.layout.root = *root;
    environment.data = dataPath();
    environment.development = development;
    environment.installed = *parseVersion(LUARDEX_VERSION_WIDE);
    environment.keys = productionKeys();
    environment.transport = &transport;
    environment.host = currentHost();
    environment.cancel = cancel;
    if (environment.data.empty()) return 1;

    PlatformOptions options;
    options.layout = environment.layout;
    options.windowClass = barClass;
    options.mutex = instanceMutex;
    if (development) options.arguments.push_back(developmentProfileOption);
    options.restoreShell = [] { return restoreTaskbar(false, 10000, false); };
    options.sameProfile = [development](void* window) {
        return (GetPropW(static_cast<HWND>(window), developmentBarProperty) != nullptr) == development;
    };
    ProcessPlatform platform(std::move(options));

    Status status;
    if (command == L"check") {
        status = checkForUpdate(environment);
        if (status.state == State::available && status.installable && loadPreferences(environment.data).autoDownload)
            status = downloadUpdate(environment);
    } else if (environment.layout.root.empty()) {
        status = loadStatus(environment.data);
        status.state = State::failed;
        status.message = L"インストールした版でだけ使えます";
        publish(environment, status);
    } else if (command == L"download") status = downloadUpdate(environment);
    else if (command == L"apply") status = applyUpdate(environment, platform);
    else if (command == L"rollback") status = rollbackUpdate(environment, platform);
    else status = recoverUpdate(environment, platform, launch);
    log(L"Updater " + command + L": " + wide(stateName(status.state)) + L" " + status.message);
    // After any command, so that an entry left behind by an earlier updater is corrected by the next check as well.
    // The update itself does not fail for it.
    if (root)
        if (const auto installation = readInstallation(environment.layout);
            installation && !listVersion(listedKey(development), *root, installation->current))
            log(L"The version in the list of applications could not be changed");
    return status.state == State::failed ? 1 : 0;
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc{};
    const auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
    if (argv) LocalFree(argv);
    try {
        winrt::init_apartment();
        return run(arguments);
    } catch (const winrt::hresult_error& error) {
        dx::log(L"Updater failed " + dx::errorHex(error.code()));
    } catch (...) {
        dx::log(L"Updater failed");
    }
    return 1;
}
