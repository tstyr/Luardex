#pragma once
#include <windows.h>
#include <utility>

namespace dx {
// What wWinMain acquires before App. Declare it outside the try block and App inside, so App is destroyed
// first and a caught WinRT error is released while its apartment still exists. A field is set only after its
// acquisition succeeded; release order is GDI+, the single-instance mutex, then the apartment. Before that,
// the threads that nobody joins get their last chance to end: they use what goes here, and the static objects
// that go after it. result is what the program ends with if one of them does not.
template<class Platform> struct StartupResources {
    bool apartment{};
    HANDLE single{};
    ULONG_PTR graphics{};
    int result{1};
    StartupResources()=default;
    StartupResources(const StartupResources&)=delete;
    StartupResources& operator=(const StartupResources&)=delete;
    ~StartupResources() {
        if(graphics)Platform::endThreads(result);
        if(graphics)Platform::stopGraphics(graphics);
        if(single)Platform::closeHandle(single);
        if(apartment)Platform::leaveApartment();
    }
};

// The start waits many times, for the graphics driver, the Shell and its own threads. While other programs keep
// every processor busy, as after signing in, each of these waits also queues behind them, which made a start of
// 0.3 seconds last more than one. One step above normal until the first answer avoids that queue. A priority that
// somebody else has chosen is left alone, and child processes begin with the normal one.
class StartPriority {
public:
    StartPriority():raised_(GetPriorityClass(GetCurrentProcess())==NORMAL_PRIORITY_CLASS&&
        SetPriorityClass(GetCurrentProcess(),ABOVE_NORMAL_PRIORITY_CLASS)){}
    StartPriority(const StartPriority&)=delete;
    StartPriority& operator=(const StartPriority&)=delete;
    ~StartPriority(){end();}
    // False: Windows refused, and the program keeps the higher priority.
    bool end(){return !std::exchange(raised_,false)||SetPriorityClass(GetCurrentProcess(),NORMAL_PRIORITY_CLASS);}
private:
    bool raised_{};
};

// Asks the running instance to close and waits for it to finish, so that an immediate relaunch finds the
// single-instance mutex free. Returns 0 when no instance remains, 3 when that cannot be confirmed within the
// timeout, and 4 when the window belongs to the other data profile. Never terminates a process.
template<class Matches>
int requestExit(const wchar_t* windowClass,const wchar_t* mutexName,Matches matches,DWORD timeout) {
    const ULONGLONG deadline=GetTickCount64()+timeout;
    for(;;){
        if(const HWND window=FindWindowW(windowClass,nullptr)){
            if(!matches(window))return 4;
            DWORD id{};GetWindowThreadProcessId(window,&id);
            const HANDLE owner=OpenProcess(SYNCHRONIZE,FALSE,id); // Before posting, while the ID cannot be reused.
            const bool posted=PostMessageW(window,WM_CLOSE,0,0)!=FALSE;
            const ULONGLONG now=GetTickCount64();
            const bool finished=posted&&owner&&
                WaitForSingleObject(owner,now<deadline?static_cast<DWORD>(deadline-now):0)==WAIT_OBJECT_0;
            if(owner)CloseHandle(owner);
            if(posted||IsWindow(window))return finished?0:3;
        }
        // No window: an instance that holds the mutex is still starting or already closing.
        const HANDLE single=OpenMutexW(SYNCHRONIZE,FALSE,mutexName);
        if(!single)return GetLastError()==ERROR_FILE_NOT_FOUND?0:3;
        CloseHandle(single);
        if(GetTickCount64()>=deadline)return 3;
        Sleep(50);
    }
}
}
