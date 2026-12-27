// A window that answers WM_GETOBJECT on its own thread, read and operated from another as UI automation tools do.
#include "app/accessibility.h"
#include <windows.h>
#include <initguid.h> // The app defines these GUIDs in weather_ui.cpp.
#include <oleacc.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <thread>

using Microsoft::WRL::ComPtr;
using namespace dx;

namespace {
constexpr int toggleId = 1, choiceId = 2, hiddenId = 3, plainId = 4, listId = 5, sliderId = 6;
constexpr wchar_t hostClass[] = L"LuardexAccessibilityScenario";
int failures = 0;
void check(bool passed, const char* what) {
    std::printf("%s %s\n", passed ? "ok  " : "FAIL", what);
    if (!passed) ++failures;
}

struct Host {
    HWND window{}, toggle{}, choice{}, hidden{}, plain{}, pane{}, cover{}, slider{}, sample{};
    bool on{}, chosen{};
    int position{};
    std::atomic<int> presses{}, reads{}, level{};
} host;

AccessibleReaders readers() {
    return {[](HWND control) -> AccessibleTraits {
                ++host.reads;
                if (control == host.toggle) return {L"トグル", ROLE_SYSTEM_CHECKBUTTON, host.on ? STATE_SYSTEM_CHECKED : 0};
                if (control == host.choice) return {{}, ROLE_SYSTEM_RADIOBUTTON, host.chosen ? STATE_SYSTEM_CHECKED : 0};
                return {};
            },
        [](HWND window) -> std::vector<AccessibleText> {
            // As the preview of a plugin in the settings: a picture whose words are only painted.
            if (window == host.sample) return {{L"見本の見出し", {4, 4, 120, 24}}, {L"見本の行", {4, 28, 120, 48}}};
            if (window != host.window) return {};
            return {{L"描画だけの文字", {10, 150, 180, 170}}};
        }};
}
LRESULT CALLBACK controlProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_GETOBJECT)
        if (const auto reply = answerAccessible(hwnd, w, l, readers())) return *reply;
    return DefSubclassProc(hwnd, msg, w, l);
}
LRESULT CALLBACK sliderProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_GETOBJECT)
        if (const auto reply = answerSlider(hwnd, w, l)) return *reply;
    if (msg == WM_NCDESTROY) nameControl(hwnd, {});
    return DefSubclassProc(hwnd, msg, w, l);
}
LRESULT CALLBACK hostProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_GETOBJECT) {
        if (hwnd == host.pane)
            return answerScroll(hwnd, w, l, {[](HWND) { return AccessibleScroll{host.position, 100, 300, 20}; },
                [](HWND, int position) { host.position = position; }}).value_or(0);
        if (hwnd == host.cover) return answerCover(hwnd, host.window, w, l).value_or(0);
        return answerAccessible(hwnd, w, l, readers()).value_or(0);
    }
    if (msg == WM_HSCROLL) {
        host.level = static_cast<int>(SendMessageW(reinterpret_cast<HWND>(l), TBM_GETPOS, 0, 0));
        return 0;
    }
    if (msg == WM_COMMAND && HIWORD(w) == BN_CLICKED) {
        ++host.presses;
        if (LOWORD(w) == toggleId) host.on = !host.on;
        if (LOWORD(w) == choiceId) host.chosen = true;
        return 0;
    }
    if (msg == WM_DESTROY && hwnd == host.window) PostQuitMessage(0);
    return DefWindowProcW(hwnd, msg, w, l);
}

void serve(HANDLE ready) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSW type{};
    type.lpfnWndProc = hostProc; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = hostClass;
    RegisterClassW(&type);
    const auto make = [&](const wchar_t* cls, const wchar_t* text, int id, RECT area, DWORD style) {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, area.left, area.top, area.right - area.left,
            area.bottom - area.top, host.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), type.hInstance, nullptr);
    };
    host.window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, hostClass, L"確認", WS_POPUP, 20, 20, 200, 300, nullptr,
        nullptr, type.hInstance, nullptr);
    host.toggle = make(L"BUTTON", L"トグル オフ", toggleId, {10, 10, 100, 40}, BS_OWNERDRAW);
    host.choice = make(L"BUTTON", L"選択肢", choiceId, {10, 50, 100, 80}, BS_OWNERDRAW);
    host.hidden = make(L"BUTTON", L"範囲外", hiddenId, {10, 400, 100, 430}, BS_OWNERDRAW);
    host.plain = make(L"BUTTON", L"ボタン", plainId, {10, 90, 100, 120}, BS_OWNERDRAW);
    host.pane = make(hostClass, L"一覧", listId, {110, 10, 190, 110}, 0);
    for (const auto control : {host.toggle, host.choice, host.hidden, host.plain}) SetWindowSubclass(control, controlProc, 1, 0);
    host.slider = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 60, 80, 30, host.pane,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(sliderId)), type.hInstance, nullptr);
    SendMessageW(host.slider, TBM_SETRANGE, FALSE, MAKELPARAM(8, 40));
    SendMessageW(host.slider, TBM_SETPOS, FALSE, 20);
    SetWindowSubclass(host.slider, sliderProc, 1, 0);
    nameControl(host.slider, L"大きさ");
    host.cover = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, hostClass, L"", WS_POPUP, 20, 20, 200, 300,
        nullptr, nullptr, type.hInstance, nullptr);
    host.sample = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"見本", WS_POPUP | WS_VISIBLE, 230, 20,
        180, 100, nullptr, nullptr, type.hInstance, nullptr);
    SetWindowSubclass(host.sample, controlProc, 1, 0);
    ShowWindow(host.window, SW_SHOWNOACTIVATE);
    SetEvent(ready);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    DestroyWindow(host.cover);
    DestroyWindow(host.sample);
    CoUninitialize();
}
std::wstring nameOf(IUIAutomationElement* element) {
    BSTR text{};
    if (!element || FAILED(element->get_CurrentName(&text)) || !text) return {};
    std::wstring value(text);
    SysFreeString(text);
    return value;
}
std::wstring nameOf(IAccessible* object) {
    VARIANT self{}; self.vt = VT_I4;
    BSTR text{};
    if (!object || FAILED(object->get_accName(self, &text)) || !text) return {};
    std::wstring value(text);
    SysFreeString(text);
    return value;
}
// Presses are posted; a round trip through the window's queue shows that they have arrived.
bool pressesReach(int wanted) {
    for (int i = 0; i < 100 && host.presses < wanted; ++i) Sleep(10);
    return host.presses == wanted;
}

// Lives as long as the process, so that it need not be counted.
struct ValueListener final : IUIAutomationPropertyChangedEventHandler {
    std::atomic<int> value{-1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        const bool known = id == __uuidof(IUnknown) || id == __uuidof(IUIAutomationPropertyChangedEventHandler);
        *object = known ? this : nullptr;
        return known ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE HandlePropertyChangedEvent(IUIAutomationElement*, PROPERTYID, VARIANT now) override {
        if (now.vt == VT_R8) value = static_cast<int>(now.dblVal);
        return S_OK;
    }
} listener;

void automation(IUIAutomation* client) {
    ComPtr<IUIAutomationElement> root, toggle, choice, hidden, plain, pane;
    check(SUCCEEDED(client->ElementFromHandle(host.window, &root)) && root, "the window is found");
    client->ElementFromHandle(host.toggle, &toggle); client->ElementFromHandle(host.choice, &choice);
    client->ElementFromHandle(host.hidden, &hidden); client->ElementFromHandle(host.plain, &plain);
    client->ElementFromHandle(host.pane, &pane);
    if (!root || !toggle || !choice || !hidden || !plain || !pane) { check(false, "every control is found"); return; }

    check(nameOf(toggle.Get()) == L"トグル", "a toggle has a name without its state");
    ComPtr<IUIAutomationTogglePattern> toggling;
    toggle->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&toggling));
    ToggleState state{};
    check(toggling && SUCCEEDED(toggling->get_CurrentToggleState(&state)) && state == ToggleState_Off, "a toggle reads as off");
    check(toggling && SUCCEEDED(toggling->Toggle()) && pressesReach(1), "a toggle can be switched");
    check(toggling && SUCCEEDED(toggling->get_CurrentToggleState(&state)) && state == ToggleState_On, "a toggle reads as on");

    ComPtr<IUIAutomationSelectionItemPattern> selecting;
    choice->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&selecting));
    BOOL selected{TRUE};
    check(selecting && SUCCEEDED(selecting->get_CurrentIsSelected(&selected)) && !selected, "a choice reads as not selected");
    check(selecting && SUCCEEDED(selecting->Select()) && pressesReach(2), "a choice can be selected");
    check(selecting && SUCCEEDED(selecting->get_CurrentIsSelected(&selected)) && selected, "a choice reads as selected");
    check(selecting && SUCCEEDED(selecting->Select()) && pressesReach(2), "a choice already made is left alone");

    ComPtr<IUIAutomationInvokePattern> invoking;
    plain->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoking));
    BSTR id{};
    plain->get_CurrentAutomationId(&id);
    check(id && std::wstring(id) == L"4" && nameOf(plain.Get()) == L"ボタン", "a button keeps its id and its text");
    SysFreeString(id);
    check(invoking && SUCCEEDED(invoking->Invoke()) && pressesReach(3), "a button can be pressed");
    EnableWindow(host.plain, FALSE);
    if (invoking) invoking->Invoke();
    SendMessageW(host.window, WM_NULL, 0, 0);
    Sleep(50);
    check(host.presses == 3, "a disabled button cannot be pressed");

    ComPtr<IUIAutomationElement> slider;
    ComPtr<IUIAutomationRangeValuePattern> range;
    client->ElementFromHandle(host.slider, &slider);
    if (slider) slider->GetCurrentPatternAs(UIA_RangeValuePatternId, IID_PPV_ARGS(&range));
    double level{}, most{};
    CONTROLTYPEID kind{};
    check(slider && SUCCEEDED(slider->get_CurrentControlType(&kind)) && kind == UIA_SliderControlTypeId &&
        nameOf(slider.Get()) == L"大きさ", "a slider keeps its type and the name it was given");
    check(range && SUCCEEDED(range->get_CurrentValue(&level)) && level == 20 &&
        SUCCEEDED(range->get_CurrentMaximum(&most)) && most == 40, "a slider reads in its own units");
    check(range && SUCCEEDED(range->SetValue(32)), "a slider can be set");
    for (int i = 0; i < 100 && host.level != 32; ++i) Sleep(10);
    check(host.level == 32, "the parent hears of the value that was set");
    check(range && FAILED(range->SetValue(41)) && SUCCEEDED(range->get_CurrentValue(&level)) && level == 32,
        "a value out of range is refused");

    PROPERTYID watched[]{UIA_RangeValueValuePropertyId};
    check(slider && SUCCEEDED(client->AddPropertyChangedEventHandlerNativeArray(slider.Get(), TreeScope_Element, nullptr,
        &listener, watched, 1)), "a client can listen to a slider");
    SendMessageW(host.slider, WM_KEYDOWN, VK_RIGHT, 0);
    for (int i = 0; i < 300 && listener.value != 33; ++i) Sleep(10);
    check(listener.value == 33, "a client hears of a value changed by the keyboard");
    client->RemoveAllEventHandlers();

    BOOL away{}, stop{};
    check(slider && SUCCEEDED(slider->get_CurrentIsKeyboardFocusable(&stop)) && stop &&
        SUCCEEDED(slider->get_CurrentIsOffscreen(&away)) && !away, "a slider can take the focus and is in sight");
    SetWindowPos(host.slider, nullptr, 0, 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    check(slider && SUCCEEDED(slider->get_CurrentIsOffscreen(&away)) && away, "a slider scrolled away is off screen");

    check(SUCCEEDED(hidden->get_CurrentIsOffscreen(&away)) && away, "a control scrolled out of its parent is off screen");
    check(SUCCEEDED(plain->get_CurrentIsOffscreen(&away)) && !away, "a control in sight is not");

    VARIANT text{}; text.vt = VT_BSTR; text.bstrVal = SysAllocString(L"描画だけの文字");
    ComPtr<IUIAutomationCondition> named;
    ComPtr<IUIAutomationElementArray> found;
    client->CreatePropertyCondition(UIA_NamePropertyId, text, &named);
    if (named) root->FindAll(TreeScope_Subtree, named.Get(), &found);
    VariantClear(&text);
    int count{};
    if (found) found->get_Length(&count);
    check(count == 1, "painted text is found once");
    ComPtr<IUIAutomationElement> painted;
    RECT area{};
    if (count) found->GetElement(0, &painted);
    check(painted && SUCCEEDED(painted->get_CurrentBoundingRectangle(&area)) && area.left == 30 && area.top == 170 &&
        area.right == 200 && area.bottom == 190, "painted text has its place on the screen");

    ComPtr<IUIAutomationScrollPattern> scrolling;
    pane->GetCurrentPatternAs(UIA_ScrollPatternId, IID_PPV_ARGS(&scrolling));
    double percent{}, view{};
    check(scrolling && SUCCEEDED(scrolling->get_CurrentVerticalViewSize(&view)) && view > 33 && view < 34, "a pane tells how much it shows");
    check(scrolling && SUCCEEDED(scrolling->SetScrollPercent(UIA_ScrollPatternNoScroll, 50)) && host.position == 100, "a pane scrolls to a place");
    check(scrolling && SUCCEEDED(scrolling->Scroll(ScrollAmount_NoAmount, ScrollAmount_LargeIncrement)) && host.position == 200 &&
        SUCCEEDED(scrolling->get_CurrentVerticalScrollPercent(&percent)) && percent == 100, "a pane scrolls by a page");
    check(scrolling && SUCCEEDED(scrolling->Scroll(ScrollAmount_NoAmount, ScrollAmount_SmallIncrement)) && host.position == 200, "a pane stops at its end");
    check(nameOf(pane.Get()) == L"一覧", "a pane keeps its title");
}

void sample(IUIAutomation* client) {
    ComPtr<IUIAutomationElement> root;
    client->ElementFromHandle(host.sample, &root);
    ComPtr<IUIAutomationCondition> any;
    client->CreateTrueCondition(&any);
    ComPtr<IUIAutomationElementArray> children;
    if (root) root->FindAll(TreeScope_Children, any.Get(), &children);
    int count{};
    if (children) children->get_Length(&count);
    check(root && nameOf(root.Get()) == L"見本" && count == 2, "a preview is named and hands out its words");
    bool words = count == 2, pressable = false;
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationElement> child;
        children->GetElement(i, &child);
        CONTROLTYPEID kind{};
        ComPtr<IUnknown> invoke;
        words &= child && SUCCEEDED(child->get_CurrentControlType(&kind)) && kind == UIA_TextControlTypeId &&
            nameOf(child.Get()).starts_with(L"見本の");
        if (child && SUCCEEDED(child->GetCurrentPattern(UIA_InvokePatternId, &invoke)) && invoke) pressable = true;
    }
    check(words && !pressable, "the words of a preview are text, and nothing in it is pressed");
    check(SendMessageW(host.sample, WM_NCHITTEST, 0, MAKELPARAM(240, 30)) == HTTRANSPARENT,
        "the pointer goes through a preview");
}

void msaa() {
    ComPtr<IAccessible> root;
    check(SUCCEEDED(AccessibleObjectFromWindow(host.window, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&root))) && root, "MSAA finds the window");
    if (!root) return;
    long count{};
    root->get_accChildCount(&count);
    check(count == 6, "MSAA counts the controls and the text");
    bool button = false, text = false;
    for (long i = 1; i <= count; ++i) {
        VARIANT at{}; at.vt = VT_I4; at.lVal = i;
        ComPtr<IDispatch> child;
        ComPtr<IAccessible> object;
        if (root->get_accChild(at, &child) != S_OK || !child || FAILED(child.As(&object))) continue;
        button |= nameOf(object.Get()) == L"ボタン";
        text |= nameOf(object.Get()) == L"描画だけの文字";
    }
    check(button && text, "MSAA hands out both by number");

    ComPtr<IAccessible> cover;
    AccessibleObjectFromWindow(host.cover, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&cover));
    const auto under = [&](long x, long y) {
        VARIANT hit{};
        ComPtr<IAccessible> object;
        if (cover && cover->accHitTest(x, y, &hit) == S_OK && hit.vt == VT_DISPATCH && hit.pdispVal)
            hit.pdispVal->QueryInterface(IID_PPV_ARGS(&object));
        VariantClear(&hit);
        return nameOf(object.Get());
    };
    check(under(50, 40) == L"トグル", "the control under a covering window is found");
    check(under(50, 180) == L"描画だけの文字", "the text under a covering window is found");
}
} // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread owner(serve, ready);
    WaitForSingleObject(ready, 10000);
    check(host.reads == 0, "nothing is read before a client asks");
    {
        ComPtr<IUIAutomation> client;
        CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&client));
        check(client != nullptr, "UI Automation is available");
        if (client) automation(client.Get());
        if (client) sample(client.Get());
        msaa();
        ComPtr<IAccessible> kept;
        AccessibleObjectFromWindow(host.toggle, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&kept));
        SendMessageW(host.window, WM_CLOSE, 0, 0);
        const int before = host.reads;
        VARIANT self{}; self.vt = VT_I4;
        BSTR name{};
        check(kept && FAILED(kept->get_accName(self, &name)) && host.reads == before, "an object outliving its window reads nothing");
        SysFreeString(name);
    }
    owner.join();
    CloseHandle(ready);
    CoUninitialize();
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
