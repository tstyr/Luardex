// Read only buttons in the development instance started by Measure-SettingsLifetime.ps1.
// Never invoke a button or record the text, titles or settings of the application.
#include "app/app_ids.h"
#include <uiautomation.h>
#include <psapi.h>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <string_view>

namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
bool owned(HWND window, DWORD pid) {
    DWORD found{};
    return GetWindowThreadProcessId(window, &found) && found == pid;
}
bool development(HWND bar, DWORD pid) {
    return owned(bar, pid) && GetPropW(bar, dx::developmentBarProperty);
}

struct Page {
    HWND viewport{};
    std::vector<HWND> buttons;
};
Page settings(DWORD pid) {
    Page result;
    for (HWND panel{}; (panel = FindWindowExW(nullptr, panel, dx::panelClass, nullptr));) {
        if (!owned(panel, pid) || !IsWindowVisible(panel)) continue;
        for (HWND pane{}; (pane = FindWindowExW(panel, pane, dx::settingsPaneClass, nullptr));) {
            result.viewport = pane;
            for (HWND button{}; (button = FindWindowExW(pane, button, L"Button", nullptr));)
                if (owned(button, pid)) result.buttons.push_back(button);
        }
    }
    return result;
}

bool sample(HANDLE process, unsigned turn, size_t buttons, long long transitionUs) {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    DWORD handles{};
    if (!GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) ||
        !GetProcessHandleCount(process, &handles)) return false;
    const auto gdi = GetGuiResources(process, GR_GDIOBJECTS);
    const auto user = GetGuiResources(process, GR_USEROBJECTS);
    if (!gdi || !user) return false;
    std::printf("%u,%zu,%lld,%zu,%zu,%lu,%lu,%lu\n", turn, buttons, transitionUs, memory.PrivateUsage,
        memory.WorkingSetSize, handles, gdi, user);
    std::fflush(stdout);
    return true;
}

int measure(HANDLE process, DWORD pid, unsigned rounds, unsigned pause, std::string_view mode) {
    const auto bar = FindWindowW(dx::barClass, nullptr);
    if (!development(bar, pid)) return 3;
    ComPtr<IUIAutomation> client;
    if (mode != "none" && FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&client)))) return 4;

    const unsigned routes[]{dx::routeNumber(L"settings-appearance"), dx::routeNumber(L"settings-general")};
    if (!routes[0] || !routes[1]) return 5;
    std::puts("turn,buttons,transitionUs,privateBytes,workingSetBytes,handles,gdi,user");
    for (unsigned turn = 1; turn <= rounds; ++turn) {
        if (WaitForSingleObject(process, pause) != WAIT_TIMEOUT || !development(bar, pid)) return 6;
        const auto page = settings(pid);
        if (!page.viewport || page.buttons.empty()) return 7;
        std::vector<ComPtr<IUIAutomationElement>> held;
        if (client) {
            for (const auto button : page.buttons) {
                ComPtr<IUIAutomationElement> element;
                CONTROLTYPEID type{};
                if (!owned(button, pid) || FAILED(client->ElementFromHandle(button, &element)) || !element ||
                    FAILED(element->get_CurrentControlType(&type))) return 8;
                held.push_back(std::move(element));
            }
        }
        if (mode == "release") held.clear();
        if (!development(bar, pid)) return 9;
        const auto start = Clock::now();
        DWORD_PTR result{};
        if (!SendMessageTimeoutW(bar, dx::openSurface, routes[(turn - 1) % 2], 0,
            SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT | SMTO_BLOCK, 10000, &result)) return 10;
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
        held.clear();
        // A successful message alone cannot show that the application rebuilt the page.
        if (IsWindow(page.viewport) || settings(pid).buttons.empty()) return 11;
        if (!sample(process, turn, page.buttons.size(), elapsed)) return 12;
    }
    return 0;
}

bool number(std::string_view text, DWORD& value) {
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    DWORD pid{}, rounds{}, pause{};
    const std::string_view mode = argv[4];
    if (!number(argv[1], pid) || !pid || !number(argv[2], rounds) || !rounds || rounds > 10000 ||
        !number(argv[3], pause) || pause > 10000 || (mode != "none" && mode != "release" && mode != "hold")) return 2;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 3;
    const auto process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE, FALSE, pid);
    const int status = process ? measure(process, pid, rounds, pause, mode) : 3;
    if (process) CloseHandle(process);
    CoUninitialize();
    return status;
}
