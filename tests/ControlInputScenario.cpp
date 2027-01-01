#include <windows.h>
#include <commctrl.h>
#include "graphics/control_input.h"
#include "services/ime_status.h"
#include "graphics/glass.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

// Drives real common controls with sent messages. Their parent is a message-only window, so
// nothing is shown, except for the glass check, which needs a shown window and keeps it off-screen.
namespace {
std::vector<int> buttonCodes;
std::vector<int> scrollCodes;
HWND contextTarget{};

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

LRESULT CALLBACK parentProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_COMMAND && l) {
        buttonCodes.push_back(HIWORD(w));
        return 0;
    }
    if (message == WM_HSCROLL && l) {
        scrollCodes.push_back(LOWORD(w));
        return 0;
    }
    if (message == WM_CONTEXTMENU) {
        contextTarget = reinterpret_cast<HWND>(w);
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

void checkButtonPresses(HWND parent) {
    const auto button = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_NOTIFY,
        0, 0, 40, 40, parent, reinterpret_cast<HMENU>(1), GetModuleHandleW(nullptr), nullptr);
    require(button != nullptr, "button creation failed");
    const auto presses = [] {
        return std::count_if(buttonCodes.begin(), buttonCodes.end(), dx::buttonPressed);
    };
    const auto mouse = [&](UINT down) {
        buttonCodes.clear();
        SendMessageW(button, down, MK_LBUTTON, MAKELPARAM(10, 10));
        SendMessageW(button, WM_LBUTTONUP, 0, MAKELPARAM(10, 10));
        return presses();
    };
    require(mouse(WM_LBUTTONDOWN) == 1, "a click must be one press");
    require(mouse(WM_LBUTTONDBLCLK) == 1, "the second press of a double-click must be one press");

    buttonCodes.clear();
    SendMessageW(button, WM_KEYDOWN, VK_SPACE, 0);
    SendMessageW(button, WM_KEYUP, VK_SPACE, 0);
    require(presses() == 1, "Space must be one press");

    buttonCodes.clear();
    SendMessageW(button, WM_SETFOCUS, 0, 0);
    SendMessageW(button, WM_KILLFOCUS, 0, 0);
    require(!buttonCodes.empty() && presses() == 0, "focus notifications must not press the button");
    DestroyWindow(button);
}

void checkChildAtPoint(HWND parent) {
    const auto make = [&](int x, int id) {
        const auto child = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
            x, 0, 40, 40, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        require(child != nullptr, "button creation failed");
        return child;
    };
    const auto left = make(0, 11), right = make(100, 12), cover = make(0, 13);
    require(SetWindowPos(cover, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != FALSE,
        "z-order change failed");
    const auto centre = [](HWND child) {
        RECT bounds{};
        require(GetWindowRect(child, &bounds) != FALSE, "button bounds unavailable");
        return POINT{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
    };
    require(dx::childAt(parent, centre(right)) == right, "a point inside a child must find it");
    require(dx::childAt(parent, centre(left)) == cover, "the topmost child must win");
    ShowWindow(cover, SW_HIDE);
    require(dx::childAt(parent, centre(left)) == left, "a hidden child must be skipped");
    EnableWindow(left, FALSE);
    require(dx::childAt(parent, centre(left)) == nullptr, "a disabled child must be skipped");
    POINT outside = centre(right);
    outside.x += 200;
    require(dx::childAt(parent, outside) == nullptr, "a point outside every child must find nothing");
    // A scrolled view holds its controls, and the pointer is over those rather than over the view.
    const auto holder = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 200, 0, 80, 40, parent, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    require(holder != nullptr, "holder creation failed");
    const auto held = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 40, 40, holder,
        nullptr, GetModuleHandleW(nullptr), nullptr);
    require(held != nullptr, "button creation failed");
    require(dx::childAt(parent, centre(held)) == holder, "an ordinary child keeps what is inside it");
    SetPropW(holder, dx::inputContainer, reinterpret_cast<HANDLE>(1));
    require(dx::childAt(parent, centre(held)) == held, "a control inside a container must be found");
    POINT beside = centre(held);
    beside.x += 40;
    require(dx::childAt(parent, beside) == holder, "a point beside them finds the container");
    RemovePropW(holder, dx::inputContainer);
    for (const auto child : {left, right, cover, holder}) DestroyWindow(child);
}

// Capture the actual premultiplied pixels before the overlay is drawn. Moving a hover veil should
// give the same frame as repainting from scratch, including clipped corners and repeated plates.
void checkGlassRepaint(HWND content) {
    using namespace dx::ui;
    const Material material{RGB(63, 80, 110), RGB(20, 30, 40), RGB(220, 180, 190), RGB(50, 100, 255)};
    const auto frame = [&](GlassSurface& surface, const std::vector<Plate>& plates) {
        std::vector<DWORD> pixels;
        surface.setOverlay([&](const OverlayPixels& view) {
            for (int y = 0; y < view.shape.height; ++y) {
                const auto* row = view.pixels + y * view.stride;
                pixels.insert(pixels.end(), row, row + view.shape.width);
            }
        });
        surface.setPlates(plates);
        require(surface.sync(content, 8, 4, material), "glass frame unavailable");
        surface.setOverlay({});
        require(!pixels.empty(), "glass frame was not drawn");
        return pixels;
    };
    const Plate card{{2, 3, 198, 37}, 10, RGB(235, 210, 195), 68};
    const Plate edge{{-1, 0, 24, 25}, 8, RGB(255, 255, 255), 35};
    const Plate middle{{45, 6, 140, 32}, 12, RGB(255, 255, 255), 24};
    GlassSurface updated;
    for (const auto& plates : std::vector<std::vector<Plate>>{
        {card}, {card, middle}, {card, edge}, {card, card, edge}, {edge, card}, {}}) {
        GlassSurface fresh;
        require(frame(updated, plates) == frame(fresh, plates), "partial and full glass frames must agree");
    }
}

// The glass input window stands in for a button under the pointer, so a double-click on it must
// report what the button itself would. Needs a shown window, which is kept off-screen.
void checkGlassPresses(const wchar_t* className) {
    const auto content = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, className, L"", WS_POPUP,
        -4000, -4000, 200, 40, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(content != nullptr, "content window creation failed");
    const auto make = [&](int x, int id) {
        const auto child = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_NOTIFY,
            x, 0, 40, 40, content, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        require(child != nullptr, "button creation failed");
        return child;
    };
    const auto first = make(0, 21), second = make(40, 22);
    ShowWindow(content, SW_SHOWNOACTIVATE);
    checkGlassRepaint(content);
    for (const auto mode : {dx::ui::SurfaceInput::behindContent, dx::ui::SurfaceInput::aboveContent}) {
        dx::ui::GlassSurface surface;
        require(surface.sync(content, 8, 4, dx::ui::Material{}, mode), "glass surface creation failed");
        HWND input{};
        struct Search { dx::ui::GlassSurface* surface; HWND* found; } search{&surface, &input};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
            const auto& wanted = *reinterpret_cast<Search*>(data);
            if (!wanted.surface->isInputWindow(window)) return TRUE;
            *wanted.found = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&search));
        require(input != nullptr, "glass input window not found");
        // The codes posted to the content for one press and release at the centre of a button.
        const auto press = [&](HWND button, UINT down) {
            RECT bounds{};
            require(GetWindowRect(button, &bounds) != FALSE, "button bounds unavailable");
            POINT point{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
            ScreenToClient(input, &point);
            buttonCodes.clear();
            SendMessageW(input, down, MK_LBUTTON, MAKELPARAM(point.x, point.y));
            SendMessageW(input, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y));
            MSG message{};
            while (PeekMessageW(&message, content, WM_COMMAND, WM_COMMAND, PM_REMOVE)) DispatchMessageW(&message);
            return buttonCodes;
        };
        const std::vector<int> click{BN_CLICKED}, again{BN_DOUBLECLICKED};
        require((GetClassLongPtrW(input, GCL_STYLE) & CS_DBLCLKS) != 0, "the glass must see double-clicks");
        require(press(first, WM_LBUTTONDOWN) == click, "a press on the glass must click the button under it");
        // A bar click has always counted each release, because its glass lies above every control.
        const auto repeated = mode == dx::ui::SurfaceInput::behindContent ? again : click;
        require(press(first, WM_LBUTTONDBLCLK) == repeated, "the second press of a double-click is reported once");
        require(press(second, WM_LBUTTONDBLCLK) == click, "a quick press on another button is a click");

        // A real control's WM_CONTEXTMENU names the control; the Dock picks its item menu by it.
        const auto context = [&](int x, int y) {
            contextTarget = nullptr;
            SendMessageW(input, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(input), MAKELPARAM(x, y));
            MSG message{};
            while (PeekMessageW(&message, content, WM_CONTEXTMENU, WM_CONTEXTMENU, PM_REMOVE)) DispatchMessageW(&message);
            return contextTarget;
        };
        RECT bounds{};
        require(GetWindowRect(second, &bounds) != FALSE, "button bounds unavailable");
        require(context(bounds.left + 2, bounds.top + 2) == second, "a right-click on the glass must name the button under it");
        require(context(bounds.right + 70, bounds.top + 2) == content, "a right-click beside every button names the content");
    }
    DestroyWindow(content);
}

void checkImeLabels() {
    require(dx::shellJapaneseMode(L"トレイ入力インジケーター Meltype: 日本語 (クリックで英数)") == true,
        "Meltype Japanese mode must use the shell status");
    require(dx::shellJapaneseMode(L"トレイ入力インジケーター Meltype: 英数 (クリックで日本語)") == false,
        "Meltype alphanumeric mode must override the IMM status");
    require(dx::shellJapaneseMode(L"トレイ入力インジケーター ひらがな") == true,
        "hiragana from the Windows indicator is Japanese input");
    require(dx::shellJapaneseMode(L"トレイ入力インジケーター 直接入力") == false,
        "direct input from the Windows indicator is alphanumeric input");
    require(!dx::shellJapaneseMode(L"トレイ入力インジケーター 日本語\r\nMeltype\r\n"),
        "the profile branding item must not be read as a mode");
    require(!dx::shellJapaneseMode(L"Meltype: 日本語"),
        "ordinary tray applications must not be read as the system indicator");
}

void checkImeInputTimes() {
    require(dx::imeInputRecent(5000, 5000) && dx::imeInputRecent(5999, 5000),
        "input within the last second keeps the quick reading");
    require(!dx::imeInputRecent(6000, 5000), "a second without input ends the quick reading");
    require(dx::imeInputRecent(200, 0xFFFFFF00u), "the tick counter may wrap between the input and now");
    require(!dx::imeInputRecent(1000, 0xFFFFFF00u), "old input stays old across the wrap");
    require(dx::imeWakeInterval(9999, 5000) == dx::imeWakeMs, "a short pause keeps the quick pace");
    require(dx::imeWakeInterval(10000, 5000) == dx::imeIdleWakeMs, "a longer pause wakes the reader less often");
    require(dx::imeWakeInterval(200, 0xFFFFFF00u) == dx::imeWakeMs, "the pace is right across the wrap");
}

void checkImeIndicatorState() {
    using enum dx::ImeReading;
    constexpr auto hold = dx::imeUnreadableHoldMs;
    dx::ImeIndicatorState state;
    state.update(unknown, 1000);
    require(!state.mode, "nothing is shown before the first mode is read");
    state.update(japanese, 1000);
    require(state.mode == true, "a read mode is shown at once");
    state.update(unknown, 1000 + hold * 10);
    require(state.mode == true, "switching windows keeps the last mode, and with it the width of the bar");
    state.update(alphanumeric, 1000 + hold * 10);
    require(state.mode == false, "the new window's mode replaces the kept one");

    state.update(unreadable, 50000);
    state.update(unreadable, 50000 + hold - 1);
    require(state.mode == false, "a window that is still being built keeps the last mode");
    state.update(alphanumeric, 50000 + hold - 1);
    state.update(unreadable, 50000 + hold);
    require(state.mode == false, "an answer in between starts the wait again");
    state.update(unreadable, 50000 + hold * 2);
    require(!state.mode, "a mode that stays unreadable is hidden");

    state.update(japanese, 90000);
    state.update(notJapanese, 90000);
    require(!state.mode, "another keyboard layout hides the indicator at once");
}

void checkControlSliderWheel() {
    int volume{},brightness{};
    require(dx::controlSliderWheelStep(12,volume)==0,"a fractional notch waits");
    require(dx::controlSliderWheelStep(12,brightness)==0,"another slider starts with its own remainder");
    require(dx::controlSliderWheelStep(12,volume)==1&&volume==0,"two fractional events add up to one step");
    require(dx::controlSliderWheelStep(-12,brightness)==0&&brightness==0,"opposite input cancels the remainder");
    require(dx::controlSliderWheelStep(-WHEEL_DELTA,volume)==-5&&volume==0,"a full notch is five points");
}

void checkSliderPoints() {
    struct Range { int low, high; };
    for (const auto [low, high] : {Range{16, 32}, Range{6, 16}, Range{75, 100}, Range{460, 1300}}) {
        require(dx::sliderPositionAt(10, 910, low, high, 10) == low, "the line starts at the lowest value");
        require(dx::sliderPositionAt(10, 910, low, high, 910) == high, "the line ends at the highest value");
        require(dx::sliderPositionAt(10, 910, low, high, -500) == low &&
            dx::sliderPositionAt(10, 910, low, high, 5000) == high, "a drag past the line stays in range");
        for (int value = low; value <= high; ++value) {
            const int knob = dx::sliderKnobX(10, 910, low, high, value);
            require(dx::sliderPositionAt(10, 910, low, high, knob) == value, "a point on the knob is its value");
            for (const int x : {knob - 14, knob - 1, knob, knob + 14})
                require(dx::sliderPositionAt(10, 910, low, high, x - dx::sliderGrabOffset(x, knob, 14)) == value,
                    "a press near the knob must not change the value");
        }
    }
    require(dx::sliderGrabOffset(200, 100, 14) == 0 && dx::sliderGrabOffset(0, 100, 14) == 0,
        "a press away from the knob brings the knob to the pointer");
    require(dx::sliderPositionAt(10, 10, 16, 32, 50) == 16 && dx::sliderPositionAt(10, 910, 5, 5, 50) == 5 &&
        dx::sliderKnobX(10, 10, 16, 32, 20) == 10 && dx::sliderKnobX(10, 910, 5, 5, 5) == 10,
        "an empty line or range must not divide by zero");
}

void checkSliderDirections(HWND parent) {
    require(dx::sliderStyle(TBS_VERT | TBS_NOTICKS) == (TBS_VERT | TBS_NOTICKS), "a scroll bar keeps its direction");
    const auto slider = CreateWindowExW(0, TRACKBAR_CLASSW, L"", dx::sliderStyle(WS_CHILD | WS_VISIBLE | TBS_NOTICKS),
        0, 0, 280, 31, parent, reinterpret_cast<HMENU>(3), GetModuleHandleW(nullptr), nullptr);
    require(slider != nullptr, "trackbar creation failed");
    SendMessageW(slider, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
    const auto moved = [&](UINT message, WPARAM w) {
        SendMessageW(slider, TBM_SETPOS, TRUE, 50);
        SendMessageW(slider, message, w, 0);
        return SendMessageW(slider, TBM_GETPOS, 0, 0) - 50;
    };
    for (const WPARAM key : {VK_UP, VK_RIGHT, VK_PRIOR, VK_END})
        require(moved(WM_KEYDOWN, key) > 0, "Up, Right, Page Up and End must raise the value");
    for (const WPARAM key : {VK_DOWN, VK_LEFT, VK_NEXT, VK_HOME})
        require(moved(WM_KEYDOWN, key) < 0, "Down, Left, Page Down and Home must lower the value");
    require(moved(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA)) > 0, "a wheel turned up must raise the value");
    require(moved(WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA)) < 0, "a wheel turned down must lower the value");
    DestroyWindow(slider);
}

void checkSeekRequests(HWND parent) {
    const auto slider = CreateWindowExW(0, TRACKBAR_CLASSW, L"", dx::sliderStyle(WS_CHILD | WS_VISIBLE | TBS_NOTICKS),
        0, 0, 280, 31, parent, reinterpret_cast<HMENU>(2), GetModuleHandleW(nullptr), nullptr);
    require(slider != nullptr, "trackbar creation failed");
    SendMessageW(slider, TBM_SETRANGE, FALSE, MAKELPARAM(0, 1000));
    SendMessageW(slider, TBM_SETLINESIZE, 0, 10);
    SendMessageW(slider, TBM_SETPAGESIZE, 0, 100);
    // Returns how many seeks one input asks for, starting from the middle of the track.
    const auto seeks = [&](auto input) {
        SendMessageW(slider, TBM_SETPOS, TRUE, 500);
        scrollCodes.clear();
        input();
        require(SendMessageW(slider, TBM_GETPOS, 0, 0) != 500, "the input must move the thumb");
        return std::count_if(scrollCodes.begin(), scrollCodes.end(), dx::seekRequested);
    };
    for (const int notch : {WHEEL_DELTA, -WHEEL_DELTA})
        require(seeks([&] { SendMessageW(slider, WM_MOUSEWHEEL, MAKEWPARAM(0, notch), 0); }) == 1,
            "one wheel notch must seek once");
    for (const WPARAM key : {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_PRIOR, VK_NEXT, VK_HOME, VK_END})
        require(seeks([&] {
            SendMessageW(slider, WM_KEYDOWN, key, 0);
            SendMessageW(slider, WM_KEYUP, key, 0);
        }) == 1, "one key press must seek once");
    DestroyWindow(slider);
}
}

int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    require(InitCommonControlsEx(&controls) != FALSE, "common controls are unavailable");
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpfnWndProc = parentProc;
    type.lpszClassName = L"DesktopExtension.Test.ControlInput";
    require(RegisterClassW(&type) != 0, "window class registration failed");
    const auto parent = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, type.hInstance, nullptr);
    require(parent != nullptr, "message-only window creation failed");
    checkButtonPresses(parent);
    checkSliderDirections(parent);
    checkSeekRequests(parent);
    checkControlSliderWheel();
    checkSliderPoints();
    checkImeLabels();
    checkImeInputTimes();
    checkImeIndicatorState();
    checkChildAtPoint(parent);
    DestroyWindow(parent);
    checkGlassPresses(type.lpszClassName);
    return 0;
}
