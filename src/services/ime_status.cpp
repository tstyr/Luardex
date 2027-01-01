#include "services/ime_status.h"

#include <imm.h>
#include <uiautomation.h>
#include <chrono>

namespace dx {
namespace {
std::wstring_view shellImeName(std::wstring_view name) {
    for (const std::wstring_view prefix : {L"トレイ入力インジケーター ", L"Tray input indicator "})
        if (name.starts_with(prefix)) return name.substr(prefix.size());
    return {};
}

bool shellUsesMeltype(std::wstring_view name) {
    const auto label = shellImeName(name);
    return label.starts_with(L"Meltype:") || label.find(L"\nMeltype\r\n") != label.npos ||
        label.find(L"\nMeltype\n") != label.npos;
}

std::optional<bool> immJapaneseMode(ImeFocus focus) {
    if (!ImmIsIME(focus.keyboard)) return std::nullopt;
    GUITHREADINFO gui{sizeof(gui)};
    const auto thread = GetWindowThreadProcessId(focus.window, nullptr);
    const auto target = GetGUIThreadInfo(thread, &gui) && gui.hwndFocus ? gui.hwndFocus : focus.window;
    const auto ime = ImmGetDefaultIMEWnd(target);
    if (!ime) return std::nullopt;

    constexpr WPARAM getConversionMode = 0x0001, getOpenStatus = 0x0005;
    constexpr auto flags = SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT;
    DWORD_PTR open{}, conversion{};
    if (!SendMessageTimeoutW(ime, WM_IME_CONTROL, getOpenStatus, 0, flags, 24, &open) ||
        (open && !SendMessageTimeoutW(ime, WM_IME_CONTROL, getConversionMode, 0, flags, 24, &conversion)))
        return std::nullopt;
    return open != 0 && (conversion & IME_CMODE_NATIVE) != 0;
}

struct InputPace {
    // Without an answer from Windows, keep reading as if there was input.
    bool recent{true};
    std::chrono::milliseconds wake{imeWakeMs};
};
InputPace inputPace() {
    LASTINPUTINFO last{sizeof(last)};
    if (!GetLastInputInfo(&last)) return {};
    const auto now = GetTickCount();
    return {imeInputRecent(now, last.dwTime), std::chrono::milliseconds(imeWakeInterval(now, last.dwTime))};
}

HWND trayBridge() {
    const auto taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    DWORD explorer{}, owner{};
    GetWindowThreadProcessId(GetShellWindow(), &explorer);
    GetWindowThreadProcessId(taskbar, &owner);
    if (!explorer || owner != explorer) return nullptr;
    HWND bridge{};
    EnumChildWindows(taskbar, [](HWND child, LPARAM data) -> BOOL {
        if (windowClassName(child) != L"Windows.UI.Composition.DesktopWindowContentBridge") return TRUE;
        *reinterpret_cast<HWND*>(data) = child;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&bridge));
    return bridge;
}

class ShellImeMode {
public:
    ShellImeMode() {
        if (FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation_)))) return;
        ComPtr<IUIAutomation2> options;
        if (SUCCEEDED(automation_.As(&options))) {
            options->put_ConnectionTimeout(160);
            options->put_TransactionTimeout(240);
        }
        VARIANT value{};
        value.vt = VT_BSTR;
        value.bstrVal = SysAllocString(L"SystemTrayIcon");
        if (value.bstrVal) automation_->CreatePropertyCondition(UIA_AutomationIdPropertyId, value, &trayIcons_);
        VariantClear(&value);
        if (SUCCEEDED(automation_->CreateCacheRequest(&names_))) names_->AddProperty(UIA_NamePropertyId);
    }

    std::optional<bool> read(ImeFocus focus, bool input) {
        if (focus_ != focus) {
            focus_ = focus;
            scannedAt_ = 0;
        }

        // Finding Explorer's input-mode element is costlier than reading the retained element.
        const auto now = ticks();
        if (!scannedAt_ || now - scannedAt_ >= (input ? imeRescanMs : imeIdleRescanMs)) {
            scannedAt_ = now;
            if (const auto mode = shellMode()) return mode;
        } else if (modeElement_) {
            BSTR name{};
            modeElement_->get_CurrentName(&name);
            const auto mode = name ? shellJapaneseMode({name, SysStringLen(name)}) : std::nullopt;
            SysFreeString(name);
            if (mode) return mode;
            modeElement_.Reset();
            scannedAt_ = 0;
        }

        // Meltype may keep its IMM context open regardless of the mode shown in Explorer.
        return meltype_ ? std::nullopt : immJapaneseMode(focus);
    }

private:
    std::optional<bool> shellMode() {
        modeElement_.Reset();
        meltype_ = false;
        if (!trayIcons_ || !names_) return std::nullopt;
        if (!root_ || !IsWindow(bridge_)) {
            bridge_ = trayBridge();
            root_.Reset();
            if (!bridge_ || FAILED(automation_->ElementFromHandle(bridge_, &root_))) return std::nullopt;
        }
        ComPtr<IUIAutomationElementArray> entries;
        if (FAILED(root_->FindAllBuildCache(TreeScope_Descendants, trayIcons_.Get(), names_.Get(), &entries)) || !entries) {
            root_.Reset();
            return std::nullopt;
        }
        int count{};
        if (FAILED(entries->get_Length(&count))) return std::nullopt;
        std::optional<bool> mode;
        for (int index = 0; index < std::min(count, 24); ++index) {
            ComPtr<IUIAutomationElement> element;
            if (FAILED(entries->GetElement(index, &element)) || !element) continue;
            BSTR text{};
            element->get_CachedName(&text);
            const auto label = text ? std::wstring_view{text, SysStringLen(text)} : std::wstring_view{};
            const auto status = shellJapaneseMode(label);
            meltype_ |= shellUsesMeltype(label);
            SysFreeString(text);
            if (!status) continue;
            if (mode && *mode != *status) {
                modeElement_.Reset();
                return std::nullopt;
            }
            mode = status;
            modeElement_ = std::move(element);
        }
        return mode;
    }

    ComPtr<IUIAutomation> automation_;
    ComPtr<IUIAutomationCondition> trayIcons_;
    ComPtr<IUIAutomationCacheRequest> names_;
    ComPtr<IUIAutomationElement> root_, modeElement_;
    HWND bridge_{};
    std::optional<ImeFocus> focus_;
    ULONGLONG scannedAt_{};
    bool meltype_{};
};
}

ImeFocus foregroundIme() {
    const auto window = GetForegroundWindow();
    const auto thread = window ? GetWindowThreadProcessId(window, nullptr) : 0;
    if (!thread) return {};
    return {window, GetKeyboardLayout(thread)};
}

std::optional<bool> shellJapaneseMode(std::wstring_view name) {
    name = shellImeName(name);
    if (name.empty()) return std::nullopt;

    // The provider-branding item also starts with the indicator prefix. Only read recognized mode labels.
    const auto isMode = [name](std::wstring_view value) {
        if (!name.starts_with(value)) return false;
        const auto tail = name.substr(value.size());
        return tail.empty() || std::wstring_view(L" \r\n(（").find(tail.front()) != std::wstring_view::npos;
    };
    for (const auto value : {L"Meltype: 日本語", L"Meltype: Japanese", L"ひらがな", L"全角カタカナ",
            L"半角カタカナ", L"Hiragana", L"あ", L"ア", L"ｶ"})
        if (isMode(value)) return true;
    for (const auto value : {L"Meltype: 英数", L"Meltype: Alphanumeric", L"半角英数", L"全角英数", L"直接入力",
            L"Alphanumeric", L"Direct Input", L"A", L"Ａ"})
        if (isMode(value)) return false;
    return std::nullopt;
}

ImeStatusReader::ImeStatusReader(HWND owner, UINT changed)
    : worker_([this, owner, changed](std::stop_token stop) { run(stop, owner, changed); }) {}

void ImeStatusReader::request(ImeFocus focus) {
    std::lock_guard lock(mutex_);
    pending_ = focus;
    wake_.notify_one();
}

ImeReading ImeStatusReader::reading(ImeFocus focus) {
    std::lock_guard lock(mutex_);
    if (!result_ || result_->focus != focus) return ImeReading::unknown;
    if (!result_->mode) return ImeReading::unreadable;
    return *result_->mode ? ImeReading::japanese : ImeReading::alphanumeric;
}

void ImeStatusReader::run(std::stop_token stop, HWND owner, UINT changed) {
    const auto japaneseFocus = [owner]() -> std::optional<ImeFocus> {
        const auto focus = IsWindowVisible(owner) ? foregroundIme() : ImeFocus{};
        return focus.japanese() ? std::optional{focus} : std::nullopt;
    };
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    {
        ShellImeMode reader;
        std::unique_lock lock(mutex_);
        const auto requested = [this] { return pending_.has_value(); };
        bool active = false;
        auto interval = std::chrono::milliseconds(imeWakeMs);
        std::optional<ImeFocus> readFocus; // What the last read was for.
        while (!stop.stop_requested()) {
            if (active) wake_.wait_for(lock, stop, interval, requested);
            else wake_.wait(lock, stop, requested);
            if (stop.stop_requested()) break;
            const bool asked = requested();
            pending_.reset();

            lock.unlock();
            const auto focus = japaneseFocus();
            const auto [input, wake] = inputPace();
            interval = wake;
            if (!asked && !input && focus == readFocus) {
                lock.lock();
                active = focus.has_value();
                continue;
            }
            const auto status = focus ? reader.read(*focus, input) : std::nullopt;
            const auto current = japaneseFocus();
            lock.lock();

            active = current.has_value();
            if (current != focus || stop.stop_requested()) continue;
            readFocus = focus;
            const auto next = focus ? std::optional{Result{*focus, status}} : std::nullopt;
            if (result_ == next) continue;
            result_ = next;
            PostMessageW(owner, changed, 0, 0);
        }
    }
    CoUninitialize();
}
} // namespace dx
