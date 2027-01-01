// A window that answers WM_GETOBJECT on its own thread, read and operated from another as UI automation tools do.
#include "app/accessibility.h"
#include <windows.h>
#include <initguid.h> // The app defines these GUIDs in weather_ui.cpp.
#include <oleacc.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <psapi.h>
#include <string_view>
#include <memory>
#include <thread>

using Microsoft::WRL::ComPtr;
using namespace dx;

namespace {
constexpr int toggleId = 1, choiceId = 2, hiddenId = 3, plainId = 4, listId = 5, sliderId = 6, noticeId = 7;
constexpr wchar_t hostClass[] = L"LuardexAccessibilityScenario";
int failures = 0;
void check(bool passed, const char* what) {
    std::printf("%s %s\n", passed ? "ok  " : "FAIL", what);
    if (!passed) ++failures;
}

struct Host {
    HWND window{}, toggle{}, choice{}, hidden{}, plain{}, pane{}, cover{}, slider{}, scaled{}, sample{}, editHost{}, edit{}, notice{};
    bool on{}, chosen{};
    int position{};
    std::atomic<int> presses{}, reads{}, level{};
} host;

// Keep the UI thread alive throughout. An apartment shutdown can mask resources retained by a client.
constexpr UINT newPage = WM_APP + 1, closePage = WM_APP + 2;
HWND page{};
bool closeOnRead{}; // only accessed by the window thread
std::atomic<int> liveReaders{}, createdReaders{};
struct Reader {
    Reader() { ++liveReaders; ++createdReaders; }
    ~Reader() { --liveReaders; }
};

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
// As a slider that a plugin puts on its panel: the positions stand for values of its own.
LRESULT CALLBACK scaledProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_GETOBJECT) {
        if (const auto reply = answerSlider(hwnd, w, l)) return *reply;
        if (const auto reply = answerAccessible(hwnd, w, l, {[](HWND control) -> AccessibleTraits {
                return {L"温度", 0, 0, L"位置 " + std::to_wstring(SendMessageW(control, TBM_GETPOS, 0, 0))};
            }, nullptr})) return *reply;
    }
    return DefSubclassProc(hwnd, msg, w, l);
}
LRESULT CALLBACK hostProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == newPage) {
        closeOnRead = w != 0;
        page = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, hostClass, L"Page", WS_POPUP,
            0, 0, 160, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        return reinterpret_cast<LRESULT>(page);
    }
    if (msg == closePage) {
        const auto result = DestroyWindow(page);
        page = nullptr;
        return result;
    }
    if (msg == WM_GETOBJECT) {
        if (hwnd == page && static_cast<LONG>(l) == OBJID_CLIENT)
            return answerAccessible(hwnd, w, l, {{}, [reader = std::make_shared<Reader>()](HWND target) {
                if (closeOnRead) {
                    closeOnRead = false;
                    DestroyWindow(target);
                    page = nullptr;
                }
                return std::vector<AccessibleText>{{std::wstring(1024, L'x'), {0, 0, 100, 20}}};
            }}).value_or(0);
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

LRESULT CALLBACK editProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_GETOBJECT)
        if (const auto reply = answerEdit(hwnd, w, l, [](HWND) { return L"テストの入力欄"; })) return *reply;
    return DefSubclassProc(hwnd, msg, w, l);
}

LRESULT CALLBACK noticeProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_GETOBJECT) {
        if (const auto reply = answerButton(hwnd, w, l)) return *reply;
        if (const auto reply = answerAccessible(hwnd, w, l, readers())) return *reply;
    }
    return DefSubclassProc(hwnd, msg, w, l);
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
    // From -1 to 1.2 by 0.5: the last step is a short one.
    host.scaled = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 80, 60, 60, 30, host.pane,
        nullptr, GetModuleHandleW(nullptr), nullptr);
    rangeSlider(host.scaled, {0, 1, 1});
    rangeSlider(host.scaled, {-1, 1.2, .5});
    SendMessageW(host.scaled, TBM_SETRANGE, FALSE, MAKELPARAM(0, 5));
    SendMessageW(host.scaled, TBM_SETPOS, FALSE, 1);
    SetWindowSubclass(host.scaled, scaledProc, 1, 0);
    host.cover = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, hostClass, L"", WS_POPUP, 20, 20, 200, 300,
        nullptr, nullptr, type.hInstance, nullptr);
    // Once any fixture is visible, a desktop accessibility client can request its properties before our test client starts.
    check(host.reads == 0, "nothing is read before the fixture is visible");
    host.sample = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"見本", WS_POPUP | WS_VISIBLE, 230, 20,
        180, 100, nullptr, nullptr, type.hInstance, nullptr);
    SetWindowSubclass(host.sample, controlProc, 1, 0);
    host.editHost = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, hostClass, L"入力の確認",
        WS_POPUP | WS_VISIBLE, 230, 130, 180, 80, nullptr, nullptr, type.hInstance, nullptr);
    host.edit = CreateWindowExW(0, L"EDIT", L"入力済み", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        10, 10, 150, 28, host.editHost, nullptr, type.hInstance, nullptr);
    SetWindowSubclass(host.edit, editProc, 1, 0);
    host.notice = CreateWindowExW(0, L"BUTTON", L"通知をすべて表示",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 10, 42, 150, 28, host.editHost,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(noticeId)), type.hInstance, nullptr);
    SetWindowSubclass(host.notice, noticeProc, 1, 0);
    ShowWindow(host.window, SW_SHOWNOACTIVATE);
    SetEvent(ready);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    DestroyWindow(host.cover);
    DestroyWindow(host.sample);
    DestroyWindow(host.editHost);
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

void noticeButton(IUIAutomation* client) {
    ComPtr<IUIAutomationElement> element;
    CONTROLTYPEID role{};
    ComPtr<IUIAutomationInvokePattern> invoke;
    check(SUCCEEDED(client->ElementFromHandle(host.notice, &element)) && element &&
        SUCCEEDED(element->get_CurrentControlType(&role)) && role == UIA_ButtonControlTypeId &&
        nameOf(element.Get()) == L"通知をすべて表示" &&
        SUCCEEDED(element->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke))) && invoke,
        "a notice exposes its caption and an actionable button role");
    if (!invoke) return;
    const auto count = host.presses.load();
    check(SUCCEEDED(invoke->Invoke()) && pressesReach(count + 1), "invoking the notice posts its command");
    SetWindowTextW(host.notice, L"表示を減らす");
    check(nameOf(element.Get()) == L"表示を減らす", "the reused notice control exposes its current caption");
    EnableWindow(host.notice, FALSE);
    check(invoke->Invoke() == UIA_E_ELEMENTNOTENABLED, "a disabled notice cannot be invoked");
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

void editName(IUIAutomation* client) {
    ComPtr<IUIAutomationElement> edit;
    client->ElementFromHandle(host.edit, &edit);
    check(edit && nameOf(edit.Get()) == L"テストの入力欄", "the native edit reports the label as its UIA name");
    if (!edit) return;
    ComPtr<IUIAutomationValuePattern> value;
    edit->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value));
    BSTR text{};
    check(value && SUCCEEDED(value->get_CurrentValue(&text)) && text && std::wstring_view(text) == L"入力済み",
        "the native edit keeps its typed text in the value pattern");
    SysFreeString(text);
    const BSTR replacement = SysAllocString(L"編集値");
    check(value && replacement && SUCCEEDED(value->SetValue(replacement)), "the edit accepts a value through UIA");
    SysFreeString(replacement);
    text = nullptr;
    check(value && SUCCEEDED(value->get_CurrentValue(&text)) && text && std::wstring_view(text) == L"編集値" &&
        nameOf(edit.Get()) == L"テストの入力欄", "changing the value does not change the name");
    SysFreeString(text);

    const auto limit = SendMessageW(host.edit, EM_GETLIMITTEXT, 0, 0);
    SendMessageW(host.edit, EM_SETLIMITTEXT, 3, 0);
    const BSTR tooLong = SysAllocString(L"長すぎる");
    check(value && tooLong && value->SetValue(tooLong) == E_INVALIDARG, "a value over the edit's limit is refused");
    SysFreeString(tooLong);
    SendMessageW(host.edit, EM_SETLIMITTEXT, static_cast<WPARAM>(limit), 0);
    text = nullptr;
    check(value && SUCCEEDED(value->get_CurrentValue(&text)) && text && std::wstring_view(text) == L"編集値",
        "a refused value leaves the text as it was");
    SysFreeString(text);
}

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

    ComPtr<IUIAutomationElement> scaled;
    ComPtr<IUIAutomationRangeValuePattern> values;
    client->ElementFromHandle(host.scaled, &scaled);
    if (scaled) scaled->GetCurrentPatternAs(UIA_RangeValuePatternId, IID_PPV_ARGS(&values));
    double least{}, step{};
    check(values && SUCCEEDED(values->get_CurrentValue(&level)) && level == -.5 && SUCCEEDED(values->get_CurrentMinimum(&least)) &&
        least == -1 && SUCCEEDED(values->get_CurrentMaximum(&most)) && most == 1.2 &&
        SUCCEEDED(values->get_CurrentSmallChange(&step)) && step == .5, "a slider with a range speaks of its values");
    check(nameOf(scaled.Get()) == L"温度", "and keeps its name");
    host.level = -1;
    check(values && SUCCEEDED(values->SetValue(.4)), "it is set to a value");
    for (int i = 0; i < 100 && host.level != 3; ++i) Sleep(10);
    check(host.level == 3 && SUCCEEDED(values->get_CurrentValue(&level)) && level == .5, "and takes the nearest one it has");
    check(values && SUCCEEDED(values->SetValue(1.2)), "it is set to its last value");
    for (int i = 0; i < 100 && host.level != 5; ++i) Sleep(10);
    check(host.level == 5 && SUCCEEDED(values->get_CurrentValue(&level)) && level == 1.2, "which is no whole step away");
    check(values && FAILED(values->SetValue(2)), "a value out of its range is refused");
    ComPtr<IAccessible> spoken;
    VARIANT self{}; self.vt = VT_I4;
    BSTR words{};
    VARIANT part{};
    check(SUCCEEDED(AccessibleObjectFromWindow(host.scaled, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&spoken))) &&
        spoken->get_accValue(self, &words) == S_OK && words && std::wstring(words) == L"位置 5" &&
        SUCCEEDED(spoken->get_accRole(self, &part)) && part.vt == VT_I4 && part.lVal == ROLE_SYSTEM_SLIDER,
        "an older client reads the value that is shown, of a slider");
    SysFreeString(words);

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

// Process counters are diagnostics only. COM, UIA and heap caches also contribute to PrivateUsage.
void resources(int pages) {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    DWORD handles{};
    const auto process = GetCurrentProcess();
    if (!GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) ||
        !GetProcessHandleCount(process, &handles)) {
        check(false, "read process counters");
        return;
    }
    std::printf("sample pages=%d privateBytes=%zu handles=%lu gdi=%lu user=%lu\n",
        pages, memory.PrivateUsage, handles, GetGuiResources(process, GR_GDIOBJECTS), GetGuiResources(process, GR_USEROBJECTS));
}

void lifetime(IUIAutomation* client, int rounds) {
    VARIANT first{}; first.vt = VT_I4; first.lVal = 1;
    int staleNames{}, staleParents{}, staleHits{}, retained{}, peak{};
    for (int i = 0; i < rounds; ++i) {
        if (i % 100 == 0) resources(i);
        const auto target = reinterpret_cast<HWND>(SendMessageW(host.window, newPage, 0, 0));
        ComPtr<IUIAutomationElement> element;
        ComPtr<IAccessible> root, text;
        ComPtr<IDispatch> child;
        long count{};
        if (!target || FAILED(client->ElementFromHandle(target, &element)) || !element ||
            FAILED(AccessibleObjectFromWindow(target, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&root))) ||
            !root || root->get_accChildCount(&count) != S_OK || count != 1 ||
            root->get_accChild(first, &child) != S_OK || !child || FAILED(child.As(&text)) ||
            nameOf(text.Get()).size() != 1024 || liveReaders == 0) {
            check(false, "the lifetime fixture is readable before close");
            if (target) SendMessageW(host.window, closePage, 0, 0);
            return;
        }
        if (!SendMessageW(host.window, closePage, 0, 0)) {
            check(false, "the page closed");
            return;
        }
        peak = std::max(peak, liveReaders.load());
        if (liveReaders) ++retained;
        if (!nameOf(text.Get()).empty()) ++staleNames;
        ComPtr<IDispatch> parent;
        if (text->get_accParent(&parent) != CO_E_OBJNOTCONNECTED || parent) ++staleParents;
        VARIANT hit{};
        if (root->accHitTest(4, 4, &hit) != CO_E_OBJNOTCONNECTED) ++staleHits;
        VariantClear(&hit);
    }
    resources(rounds);
    std::printf("pages=%d created=%d retainedAtClose=%d peakLiveAfterClose=%d liveAtEnd=%d stale=%d/%d/%d\n",
        rounds, createdReaders.load(), retained, peak, liveReaders.load(), staleNames, staleParents, staleHits);
    check(!retained, "closing the page drops readers while clients still hold the elements");
    check(!staleNames && !staleParents, "a closed page exposes neither the old label nor its parent");
    check(!staleHits, "a closed page does not hit test a defunct handle");
}
// Destroying the window from the callback must not destroy the callback mid-call or publish its result.
void reentrantClose() {
    const auto target = reinterpret_cast<HWND>(SendMessageW(host.window, newPage, 1, 0));
    ComPtr<IAccessible> root;
    long count = -1;
    check(target && SUCCEEDED(AccessibleObjectFromWindow(target, static_cast<DWORD>(OBJID_CLIENT), IID_PPV_ARGS(&root))) &&
        root && root->get_accChildCount(&count) == CO_E_OBJNOTCONNECTED && count == 0 && !liveReaders,
        "a window closed during enumeration returns no children and drops its reader");
    if (IsWindow(target)) SendMessageW(host.window, closePage, 0, 0);
}
} // namespace

int main(int argc, char** argv) {
    int rounds = 8;
    if (argc > 2) return 2;
    if (argc == 2) {
        const std::string_view arg(argv[1]);
        const auto end = arg.data() + arg.size();
        const auto result = std::from_chars(arg.data(), end, rounds);
        if (result.ec != std::errc{} || result.ptr != end || rounds < 1 || rounds > 10000) return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread owner(serve, ready);
    WaitForSingleObject(ready, 10000);
    {
        ComPtr<IUIAutomation> client;
        CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&client));
        check(client != nullptr, "UI Automation is available");
        if (client) automation(client.Get());
        if (client) sample(client.Get());
        if (client) editName(client.Get());
        msaa();
        if (client) noticeButton(client.Get());
        if (client) lifetime(client.Get(), rounds);
        reentrantClose();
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
