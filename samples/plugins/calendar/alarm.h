#pragma once
// Wakes at one moment of the clock, and whenever Windows says that the clock or the time zone was changed or that
// the PC has woken. Nothing looks at the time in between. Its thread runs only between start() and stop().
#include "luardex_plugin.h"
#include <windows.h>
#include <atomic>
#include <functional>
#include <thread>

namespace monthview {
class Alarm {
public:
    // due: the next moment to wake at, in the units of a FILETIME (UTC). wake: what to do then. Both run on the
    // thread of the alarm.
    Alarm(std::function<unsigned long long()> due, std::function<void()> wake)
        : due_(std::move(due)), wake_(std::move(wake)), end_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~Alarm() {
        stop();
        if (end_) CloseHandle(end_);
    }
    Alarm(const Alarm&) = delete;
    Alarm& operator=(const Alarm&) = delete;

    // start() and stop() are called from one thread.
    void start() {
        if (thread_.joinable() || !end_) return;
        ResetEvent(end_);
        thread_ = std::thread([this] { run(); });
    }
    void stop() {
        if (!thread_.joinable()) return;
        SetEvent(end_);
        thread_.join();
    }
    bool running() const { return thread_.joinable(); }
    HWND window() const { return window_; } // Null until the thread has made it, and after stop().

private:
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM word, LPARAM data) {
        if (message == WM_TIMECHANGE || (message == WM_POWERBROADCAST && word == PBT_APMRESUMEAUTOMATIC))
            if (auto* changed = reinterpret_cast<bool*>(GetWindowLongPtrW(window, GWLP_USERDATA))) *changed = true;
        return DefWindowProcW(window, message, word, data);
    }
    void run() {
        winrt::init_apartment();
        // A window that is never shown: Windows tells only top-level windows that the time was changed.
        WNDCLASSW kind{};
        kind.lpfnWndProc = proc;
        kind.hInstance = GetModuleHandleW(nullptr);
        kind.lpszClassName = L"LuardexCalendarAlarm";
        RegisterClassW(&kind); // Fails when it is there already.
        bool changed = false;
        const HWND window = CreateWindowExW(0, kind.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
            kind.hInstance, nullptr);
        if (window) SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&changed));
        window_ = window;
        const HANDLE timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        try {
            if (!window || !timer) luardex::log(L"The calendar cannot follow every change of the clock");
            bool armed = false;
            const HANDLE waits[]{end_, timer};
            const DWORD count = timer ? 2 : 1;
            for (;;) {
                if (timer && !armed) {
                    // A moment of the clock, not a span: it stays right when the clock is set forward and over sleep.
                    LARGE_INTEGER at{};
                    at.QuadPart = static_cast<LONGLONG>(due_());
                    armed = SetWaitableTimer(timer, &at, 0, nullptr, nullptr, FALSE) != FALSE;
                }
                const DWORD result = MsgWaitForMultipleObjects(count, waits, FALSE, INFINITE, QS_ALLINPUT);
                if (result == WAIT_OBJECT_0 || result > WAIT_OBJECT_0 + count) break;
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
                const bool fired = timer && result == WAIT_OBJECT_0 + 1;
                if (!fired && !changed) continue;
                changed = false;
                armed = false; // The next moment is found anew.
                wake_();
            }
        } catch (...) {
            // The host is gone, and there is nothing left to tell.
        }
        window_ = nullptr;
        if (timer) CloseHandle(timer);
        if (window) DestroyWindow(window);
        winrt::uninit_apartment();
    }
    std::function<unsigned long long()> due_;
    std::function<void()> wake_;
    HANDLE end_;
    std::atomic<HWND> window_{};
    std::thread thread_;
};
}
