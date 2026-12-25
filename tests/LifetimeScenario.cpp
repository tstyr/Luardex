#include "app/lifetime.h"
#include "core/background.h"

#include <shellapi.h>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <type_traits>

namespace {
void require(bool condition,const char* message) {
    if(!condition){
        std::fprintf(stderr,"%s\n",message);
        std::exit(1);
    }
}

std::string released;
struct Recorder {
    static void endThreads(int result){released+=result==1?"threads ":"threads-of-another-result ";}
    static void stopGraphics(ULONG_PTR){released+="graphics ";}
    static void closeHandle(HANDLE){released+="mutex ";}
    static void leaveApartment(){released+="apartment ";}
};
using Resources=dx::StartupResources<Recorder>;
static_assert(!std::is_copy_constructible_v<Resources>&&!std::is_move_constructible_v<Resources>,
    "a second owner would release twice");

// The acquisition order of wWinMain, with a failure injected before one of its steps.
std::string startAndFail(int failAt) {
    released.clear();
    {
        Resources resources;
        try{
            if(failAt==0)throw failAt;
            resources.apartment=true;
            if(failAt==1)throw failAt;
            resources.single=reinterpret_cast<HANDLE>(1);
            if(failAt==2)throw failAt;
            resources.graphics=1;
            struct App{~App(){released+="app ";}} app;
            if(failAt==3)throw failAt;
        }catch(int){released+="handled ";}
    }
    return released;
}

void releaseOrder() {
    require(startAndFail(0)=="handled threads ","nothing was acquired, so nothing may be released");
    require(startAndFail(1)=="handled threads apartment ","only the apartment was acquired");
    require(startAndFail(2)=="handled threads mutex apartment ","the mutex must be closed before the apartment is left");
    require(startAndFail(3)=="app handled threads graphics mutex apartment ",
        "App goes first, and the error is handled while the apartment still exists");
    require(startAndFail(4)=="app threads graphics mutex apartment ","wrong order on a normal exit");
}

// A stand-in for a running instance. It holds the mutex, owns a hidden window and keeps working for a while
// after that window is gone, as the app does while it shuts down.
bool ignoreClose{};
LRESULT CALLBACK instanceProc(HWND window,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_CLOSE&&ignoreClose)return 0;
    if(message==WM_TIMER){DestroyWindow(window);return 0;} // Never outlive the test.
    if(message==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProcW(window,message,w,l);
}

int runInstance(const std::wstring& mode,const std::wstring& name,const std::wstring& signal) {
    const HANDLE single=CreateMutexW(nullptr,TRUE,(L"Local\\"+name).c_str());
    const HANDLE ready=OpenEventW(EVENT_MODIFY_STATE,FALSE,signal.c_str());
    if(!single||!ready)return 2;
    if(mode==L"closing"){SetEvent(ready);Sleep(500);return 0;}
    if(mode==L"starting"){SetEvent(ready);Sleep(500);}
    ignoreClose=mode==L"stuck";
    WNDCLASSW type{};
    type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=name.c_str();type.lpfnWndProc=instanceProc;
    RegisterClassW(&type);
    const HWND window=CreateWindowExW(0,name.c_str(),L"",WS_POPUP,0,0,0,0,nullptr,nullptr,type.hInstance,nullptr);
    if(!window||!SetTimer(window,1,20000,nullptr))return 2;
    SetEvent(ready);
    MSG message{};
    while(GetMessageW(&message,nullptr,0,0)>0)DispatchMessageW(&message);
    Sleep(500);
    CloseHandle(single);
    return 0;
}

struct Instance {
    std::wstring name;
    PROCESS_INFORMATION process{};
    explicit Instance(const std::wstring& mode) {
        static int count{};
        name=L"DesktopExtension.LifetimeScenario."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(++count);
        const auto signal=L"Local\\"+name+L".ready";
        const HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,signal.c_str());
        wchar_t self[32768]{};
        GetModuleFileNameW(nullptr,self,32768);
        auto command=L"\""+std::wstring(self)+L"\" instance "+mode+L" "+name+L" "+signal;
        STARTUPINFOW startup{sizeof(startup)};
        require(ready&&CreateProcessW(self,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process),
            "the stand-in instance did not start");
        require(WaitForSingleObject(ready,10000)==WAIT_OBJECT_0,"the stand-in instance did not get ready");
        CloseHandle(ready);
    }
    Instance(const Instance&)=delete;
    Instance& operator=(const Instance&)=delete;
    bool running() const{return WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT;}
    bool holdsMutex() const {
        const HANDLE single=OpenMutexW(SYNCHRONIZE,FALSE,(L"Local\\"+name).c_str());
        if(single)CloseHandle(single);
        return single!=nullptr;
    }
    int exit(DWORD timeout,bool sameProfile=true) const {
        return dx::requestExit(name.c_str(),(L"Local\\"+name).c_str(),[=](HWND){return sameProfile;},timeout);
    }
    ~Instance() {
        if(running()){TerminateProcess(process.hProcess,0);WaitForSingleObject(process.hProcess,5000);}
        CloseHandle(process.hThread);CloseHandle(process.hProcess);
    }
};

void exitWait() {
    require(dx::requestExit(L"DesktopExtension.LifetimeScenario.none",L"Local\\DesktopExtension.LifetimeScenario.none",
        [](HWND){return true;},5000)==0,"with no instance there is nothing to wait for");
    {
        const Instance instance(L"running");
        require(instance.exit(10000)==0,"a running instance must accept the request");
        require(!instance.running(),"success was reported while the instance was still running");
    }
    {
        const Instance instance(L"starting");
        require(instance.exit(10000)==0,"an instance that has no window yet must still be closed");
        require(!instance.running(),"a starting instance was left running");
    }
    {
        const Instance instance(L"closing");
        require(instance.exit(10000)==0,"an instance that has no window any more must be waited for");
        require(!instance.holdsMutex(),"success was reported while the instance was still closing");
    }
    {
        const Instance instance(L"running");
        require(instance.exit(10000,false)==4,"the other profile must be refused");
        Sleep(700);
        require(instance.running(),"the other profile must not be asked to close");
    }
    {
        const Instance instance(L"stuck");
        require(instance.exit(300)==3,"an instance that does not finish must be reported");
        require(instance.running(),"a slow instance must never be terminated");
    }
}
}

namespace {
// What a program started by this one ends with.
DWORD childResult(const std::wstring& arguments) {
    wchar_t self[32768]{};
    GetModuleFileNameW(nullptr,self,32768);
    auto command=L"\""+std::wstring(self)+L"\" "+arguments;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    require(CreateProcessW(self,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&child)!=FALSE,
        "the child did not start");
    DWORD result{};
    require(WaitForSingleObject(child.hProcess,10000)==WAIT_OBJECT_0&&GetExitCodeProcess(child.hProcess,&result),
        "the child did not end");
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return result;
}
// The priority it begins with.
DWORD childPriority() {return childResult(L"own-priority");}

// Ends as wWinMain does, with 7. Its static object ends the process with 99, so the result tells whether static
// objects were destroyed.
DWORD endLimit=200;
struct EndPlatform : Recorder {
    static void endThreads(int result){dx::endAroundBackground(result,endLimit,[]{});}
};
int endWith(const std::wstring& thread) {
    if(thread==L"short")endLimit=8000; // It ends in time even on a busy PC.
    static const struct Last{~Last(){TerminateProcess(GetCurrentProcess(),99);}} last;
    dx::StartupResources<EndPlatform> resources;
    resources.graphics=1;
    if(thread==L"stuck")require(dx::runInBackground(L"stuck",[]{Sleep(INFINITE);}),"the thread did not start");
    if(thread==L"short")require(dx::runInBackground(L"short",[]{Sleep(20);}),"the thread did not start");
    if(thread==L"abandoned"){
        std::jthread late([]{Sleep(INFINITE);});
        dx::abandon(late);
    }
    return resources.result=7;
}
void backgroundThreads() {
    const HANDLE go=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    require(go!=nullptr,"no event");
    require(dx::backgroundEnded(0),"nothing was started, and something is running");
    const std::shared_ptr<int> held=std::make_shared<int>(1); // Captured as a const member, which cannot be moved from.
    require(dx::runInBackground(L"held",[held,go]{WaitForSingleObject(go,INFINITE);})&&
        dx::runInBackground(L"other",[go]{WaitForSingleObject(go,INFINITE);}),"the threads did not start");
    require(dx::runningInBackground()==L"held, other","the running threads were not named");
    const auto began=GetTickCount64();
    require(!dx::backgroundEnded(100)&&GetTickCount64()-began>=80,"a running thread was not waited for");
    SetEvent(go);
    require(dx::backgroundEnded(10000)&&dx::runningInBackground().empty(),"a thread that ended still counts");
    require(held.use_count()==1,"a thread counts as ended before it let go of what it holds");
    CloseHandle(go);
    // As when Windows gives no more threads: the caller is told, and nothing is left to wait for.
    struct Unstartable {
        Unstartable()=default;
        Unstartable(const Unstartable&){throw 1;}
        void operator()(){}
    };
    require(!dx::runInBackground(L"none",Unstartable{})&&dx::runningInBackground().empty(),
        "a thread that could not start was reported as started");
    require(dx::backgroundEnded(0),"a thread that never started is waited for");
    require(childResult(L"end none")==99&&childResult(L"end short")==99,"an ordinary end left static objects behind");
    require(childResult(L"end stuck")==7,"static objects were destroyed under a running thread, or the result changed");
    require(childResult(L"end abandoned")==7,"static objects were destroyed under an abandoned thread");
}
void startPriority() {
    const auto process=GetCurrentProcess();
    const auto is=[process](DWORD priority){return GetPriorityClass(process)==priority;};
    require(SetPriorityClass(process,NORMAL_PRIORITY_CLASS)!=FALSE,"could not begin with the normal priority");
    {
        dx::StartPriority start;
        require(is(ABOVE_NORMAL_PRIORITY_CLASS),"the start did not raise its priority");
        require(childPriority()==NORMAL_PRIORITY_CLASS,"a child process began with the raised priority");
        require(start.end()&&is(NORMAL_PRIORITY_CLASS),"the priority stayed raised after the start");
        require(start.end()&&is(NORMAL_PRIORITY_CLASS),"a second end changed the priority");
    }
    {dx::StartPriority failed;}
    require(is(NORMAL_PRIORITY_CLASS),"a start that broke off left its priority raised");
    require(SetPriorityClass(process,BELOW_NORMAL_PRIORITY_CLASS)!=FALSE,"could not choose a lower priority");
    {
        dx::StartPriority start;
        require(is(BELOW_NORMAL_PRIORITY_CLASS)&&start.end()&&is(BELOW_NORMAL_PRIORITY_CLASS),
            "a priority that was chosen was changed");
    }
}
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    int argc{};
    const auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return 2;
    const std::wstring command=argc>1?argv[1]:L"";
    if(command==L"instance"&&argc==5)return runInstance(argv[2],argv[3],argv[4]);
    if(command==L"release")releaseOrder();
    else if(command==L"exit")exitWait();
    else if(command==L"priority")startPriority();
    else if(command==L"background")backgroundThreads();
    else if(command==L"end"&&argc==3)return endWith(argv[2]);
    else if(command==L"own-priority")return static_cast<int>(GetPriorityClass(GetCurrentProcess()));
    else return 2;
    return 0;
}
