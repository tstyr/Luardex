#pragma once
#include <windows.h>
#include <optional>
#include <string>
#include <thread>
#include <utility>

// Threads that nobody joins: what they wait for, a server, the Shell or a driver, may take longer than the window
// that asked. They keep their own data alive, but not that of the program. So they are counted, and the end of the
// program does not take anything from under one that is still running.
namespace dx {
namespace background {
// None of these has a destructor: they are used until the process is gone.
inline SRWLOCK lock=SRWLOCK_INIT;
inline CONDITION_VARIABLE ended=CONDITION_VARIABLE_INIT;
inline int running{};
inline bool abandoned{};
inline const wchar_t* names[24]{}; // Of the running ones, for the log. Beyond these they are only counted.

inline size_t enter(const wchar_t* name) {
    AcquireSRWLockExclusive(&lock);
    ++running;
    size_t place=0;
    while(place<std::size(names)&&names[place])++place;
    if(place<std::size(names))names[place]=name;
    ReleaseSRWLockExclusive(&lock);
    return place;
}
inline void leave(size_t place) {
    AcquireSRWLockExclusive(&lock);
    --running;
    if(place<std::size(names))names[place]=nullptr;
    ReleaseSRWLockExclusive(&lock);
    WakeAllConditionVariable(&ended);
}
}

// False when no thread could be started: work was not run, and the caller answers for it. name is a literal.
template<class Work> [[nodiscard]] bool runInBackground(const wchar_t* name,Work work) {
    const auto place=background::enter(name);
    try{
        std::thread([place,kept=std::optional<Work>(std::move(work))]() mutable {
            (*kept)();
            kept.reset(); // What it holds goes before it counts as ended.
            background::leave(place);
        }).detach();
    }catch(...){background::leave(place);return false;}
    return true;
}
inline std::wstring runningInBackground() {
    std::wstring result;
    AcquireSRWLockShared(&background::lock);
    for(const auto* name:background::names)if(name)result+=(result.empty()?L"":L", ")+std::wstring(name);
    ReleaseSRWLockShared(&background::lock);
    return result;
}

// For a thread that was waited for in vain: it may go on for any length of time.
template<class Thread> void abandon(Thread& worker) {
    worker.detach();
    AcquireSRWLockExclusive(&background::lock);
    background::abandoned=true;
    ReleaseSRWLockExclusive(&background::lock);
}

// False when a thread is still running after that time, or was abandoned before.
inline bool backgroundEnded(DWORD milliseconds) {
    const auto due=GetTickCount64()+milliseconds;
    AcquireSRWLockExclusive(&background::lock);
    while(background::running&&!background::abandoned){
        const auto now=GetTickCount64();
        if(now>=due||!SleepConditionVariableSRW(&background::ended,&background::lock,static_cast<DWORD>(due-now),0))break;
    }
    const bool none=!background::running&&!background::abandoned;
    ReleaseSRWLockExclusive(&background::lock);
    return none;
}

// Before the program takes apart what its threads may use. With one still running it does not return: report is
// called and the process ends at once, with result. Nothing may be left to save by then.
template<class Report> void endAroundBackground(int result,DWORD milliseconds,Report report) {
    if(backgroundEnded(milliseconds))return;
    report();
    TerminateProcess(GetCurrentProcess(),static_cast<UINT>(result));
}
}
