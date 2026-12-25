#pragma once
// Asks an Everything that the user runs, through its window. Nothing of Everything is loaded or shipped.
// Looked for at each search, never in between.
#include "everything.h"
#include "query.h"
#include "search.h"
#include <atomic>

struct EverythingWait {
    UINT send = 1000;  // For one message to be taken, in milliseconds.
    DWORD reply = 2000; // For the results, after the query was taken.
};

// One question and its reply window. The window lives only while the answer is awaited: a window on a thread
// that does not read its messages would hold up whoever sends to it, and a late reply finds it gone.
class EverythingReply {
public:
    EverythingReply(DWORD owner, DWORD data) : owner_(owner), data_(data) {
        static const wchar_t* name = L"LuardexFileSearchReply";
        static const ATOM registered = [] {
            WNDCLASSEXW type{sizeof(type)};
            type.lpfnWndProc = proc;
            type.hInstance = GetModuleHandleW(nullptr);
            type.lpszClassName = name;
            return RegisterClassExW(&type);
        }();
        if (registered)
            window_ = CreateWindowExW(0, name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), this);
    }
    ~EverythingReply() {
        if (window_) DestroyWindow(window_);
    }
    EverythingReply(const EverythingReply&) = delete;
    EverythingReply& operator=(const EverythingReply&) = delete;

    HWND window() const { return window_; }
    bool arrived() const { return arrived_; }
    bool foreign() const { return foreign_; }
    const std::vector<std::byte>& bytes() const { return bytes_; }

private:
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            SetWindowLongPtrW(window, GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams));
        }
        auto* self = reinterpret_cast<EverythingReply*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self && message == WM_COPYDATA) {
            const auto* copy = reinterpret_cast<const COPYDATASTRUCT*>(lparam);
            return copy && self->take(reinterpret_cast<HWND>(wparam), *copy);
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    // Any program can send here: only what comes from the process of the Everything window that was asked.
    bool take(HWND sender, const COPYDATASTRUCT& copy) {
        if (arrived_ || copy.dwData != data_) return false;
        DWORD process = 0;
        if (!sender || !GetWindowThreadProcessId(sender, &process) || process != owner_) {
            foreign_ = true;
            return false;
        }
        if (!copy.lpData || copy.cbData > replyBytes) return false;
        const auto* from = static_cast<const std::byte*>(copy.lpData);
        try {
            bytes_.assign(from, from + copy.cbData); // The sender's memory is gone once this returns.
        } catch (...) {
            return false;
        }
        arrived_ = true;
        return true;
    }
    const DWORD owner_, data_;
    HWND window_{};
    bool arrived_ = false, foreign_ = false;
    std::vector<std::byte> bytes_;
};

// windowClass is everythingClass; the tests stand in a window of their own. cancel is an event that ends the wait.
inline EverythingAnswer askEverything(const std::vector<std::wstring>& words, HANDLE cancel,
    const wchar_t* windowClass = everythingClass, EverythingWait wait = {}) {
    using State = EverythingState;
    const HWND target = FindWindowW(windowClass, nullptr);
    if (!target) return {State::notRunning, {}};
    DWORD owner = 0;
    GetWindowThreadProcessId(target, &owner);
    State failure = State::notResponding;
    const auto send = [&](UINT message, WPARAM wparam, LPARAM lparam, DWORD_PTR& result) {
        SetLastError(ERROR_SUCCESS);
        if (SendMessageTimeoutW(target, message, wparam, lparam, SMTO_ABORTIFHUNG, wait.send, &result)) return true;
        // Windows refuses messages to a program that runs with more rights than this one.
        failure = GetLastError() == ERROR_ACCESS_DENIED ? State::denied : State::notResponding;
        return false;
    };
    DWORD_PTR major = 0, minor = 0, revision = 0, loaded = 0, dated = 0;
    if (!send(WM_USER, everythingMajor, 0, major) || !send(WM_USER, everythingMinor, 0, minor) ||
        !send(WM_USER, everythingRevision, 0, revision)) return {failure, {}};
    if (major < 1 || (major == 1 && (minor < 4 || (minor == 4 && revision < 1)))) return {State::tooOld, {}};
    if (!send(WM_USER, everythingLoaded, 0, loaded)) return {failure, {}};
    if (!loaded) return {State::loading, {}};
    // Without an index of the dates, sorting by them would read every match from the disk.
    if (!send(WM_USER, everythingIndexed, everythingModifiedIndexed, dated)) return {failure, {}};

    static std::atomic<DWORD> number{0}; // The panel and the widget may ask at the same time.
    const DWORD replyData = 0x4C460000u | (++number & 0xFFFF); // Told apart from the reply to an earlier query.
    EverythingReply reply(owner, replyData);
    if (!reply.window()) return {State::refused, {}};
    auto query = everythingQuery(reply.window(), replyData, everythingSearch(words), dated ? sortByNewest : sortByName);
    COPYDATASTRUCT copy{everythingQueryData, static_cast<DWORD>(query.size()), query.data()};
    DWORD_PTR accepted = 0;
    // The reply may arrive while this waits: messages that are sent here are handled during the wait.
    if (!send(WM_COPYDATA, reinterpret_cast<WPARAM>(reply.window()), reinterpret_cast<LPARAM>(&copy), accepted))
        return {failure, {}};
    if (!accepted && !reply.arrived()) return {State::refused, {}};

    const ULONGLONG until = GetTickCount64() + wait.reply;
    while (!reply.arrived()) {
        if (WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0) return {State::cancelled, {}};
        const ULONGLONG now = GetTickCount64();
        if (now >= until) return {reply.foreign() ? State::badReply : State::noReply, {}};
        const DWORD woke = MsgWaitForMultipleObjectsEx(1, &cancel, static_cast<DWORD>(until - now), QS_ALLINPUT,
            MWMO_INPUTAVAILABLE);
        if (woke == WAIT_FAILED) return {State::noReply, {}};
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    auto items = readEverythingReply(reply.bytes().data(), reply.bytes().size());
    if (!items) return {State::badReply, {}};
    return {State::used, std::move(*items)};
}
