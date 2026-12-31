// The worker behind the microphone pill, against microphones and apps that exist only here (AudioFakes.h).
// "--devices" tells how many apps use the microphone of this PC and how long a look at its processes takes.
#include "AudioFakes.h"
#include "services/mic_monitor.h"
#include "services/privacy_shield.h"
#include <atomic>
#include <cstdio>

using namespace dx;
namespace {
int failures{};
void check(bool passed,const char* what) {
    if(passed)return;
    ++failures;
    std::printf("FAILED: %s\n",what);
}
template<class F> bool within(F&& done,int ms=3000) {
    for(const auto end=GetTickCount64()+ms;GetTickCount64()<end;Sleep(2))if(done())return true;
    return done();
}
void state(fake::Session& session,AudioSessionState next) {
    session.state=next;
    session.listeners.each([&](auto* l){l->OnStateChanged(next);});
}

void model() {
    auto devices=fake::Make<fake::Devices>();
    MicMonitor mic;
    mic.open(nullptr,0,[&](ComPtr<IMMDeviceEnumerator>& out){return devices.As(&out);});
    check(within([&]{return mic.snapshot()->ready;}),"a PC without a microphone is read");
    check(!mic.snapshot()->available&&SUCCEEDED(mic.snapshot()->status)&&!micShown(*mic.snapshot()),"that is no fault");

    auto desk=devices->plug(L"{desk}",L"マイク",Microphone);
    check(within([&]{return mic.snapshot()->available;}),"one that is plugged in later is found");
    check(!micInUse(*mic.snapshot()),"nobody uses it");

    const auto own=GetCurrentProcessId();
    auto call=desk->play(L"C:\\Users\\someone\\secret title",own,L"{0}|C:\\Users\\someone\\call.exe",L"call|1");
    check(within([&]{return micInUse(*mic.snapshot());}),"an app that begins to record is reported");
    auto now=mic.snapshot();
    check(now->activeApps.size()==1&&now->activeApps[0].exe==L"MicMonitorScenario.exe"&&now->activeApps[0].name==L"MicMonitorScenario",
        "it has the name of its program");
    check(now->activeApps.size()==1&&(now->activeApps[0].key+now->activeApps[0].name+now->activeApps[0].exe).find(L'\\')==std::wstring::npos,
        "neither a path nor the title that the app gave is kept");
    auto again=desk->play(L"",own,L"call",L"call|2");
    auto other=desk->play(L"",0xFFFFFFF0,L"other",L"other|1");
    check(within([&]{return mic.snapshot()->activeApps.size()==2;}),"two sessions of one program are one app");
    check(mic.snapshot()->activeApps.back().name.empty(),"a program that Windows does not tell has no name");

    // Stopping and starting again keeps the session.
    state(*other.Get(),AudioSessionStateInactive);
    check(within([&]{return mic.snapshot()->activeApps.size()==1;}),"an app that pauses is taken away");
    state(*other.Get(),AudioSessionStateActive);
    check(within([&]{return mic.snapshot()->activeApps.size()==2;}),"and comes back");
    other->end();
    check(within([&]{return mic.snapshot()->activeApps.size()==1;}),"an app that ends is taken away");

    // Muting.
    const auto key=mic.snapshot()->activeApps[0].key;
    mic.toggleMute(key);
    check(within([&]{return micMuted(*mic.snapshot());})&&call->mute&&again->mute&&!desk->mute,"an app is muted in all its sessions, alone");
    mic.toggleMute(key);
    check(within([&]{return !micMuted(*mic.snapshot());})&&!call->mute&&!again->mute,"and heard again");
    mic.toggleMute(L"none");
    mic.toggleMute(L"");
    check(within([&]{return mic.snapshot()->defaultMuted;})&&desk->mute&&mic.snapshot()->mutedHere,"the microphone is muted");
    call->end();again->end();
    check(within([&]{return !micInUse(*mic.snapshot());})&&micShown(*mic.snapshot()),"it stays in sight after the call");
    desk->outside(.5f,false);
    check(within([&]{return !mic.snapshot()->defaultMuted;})&&!mic.snapshot()->mutedHere,"unmuting it elsewhere is noticed");
    desk->outside(.5f,true);
    check(within([&]{return mic.snapshot()->defaultMuted;})&&!mic.snapshot()->mutedHere,"muting it elsewhere is not taken for ours");
    desk->outside(.5f,false);
    check(within([&]{return !mic.snapshot()->defaultMuted;}),"it is heard again");
    mic.toggleMute(L"");mic.toggleMute(L"");
    Sleep(50);
    check(within([&]{return !mic.snapshot()->defaultMuted;})&&!desk->mute,"two presses undo each other");

    // A headset takes its place for a while. The microphone is still muted when it is the default one again.
    mic.toggleMute(L"");
    check(within([&]{return mic.snapshot()->mutedHere;}),"it is muted again");
    auto headset=devices->plug(L"{headset}",L"ヘッドセット",Microphone);
    devices->choose(L"{headset}",eCapture,eConsole);
    check(within([&]{return !mic.snapshot()->defaultMuted;})&&!mic.snapshot()->mutedHere,"another microphone is not muted");
    devices->choose(L"{desk}",eCapture,eConsole);
    check(within([&]{return mic.snapshot()->defaultMuted;})&&mic.snapshot()->mutedHere&&micShown(*mic.snapshot()),
        "the muted one stays in sight when it comes back");
    devices->choose(L"{headset}",eCapture,eConsole);
    check(within([&]{return !mic.snapshot()->defaultMuted;}),"away once more");
    desk->mute=false; // By another program, while nobody listens to it.
    auto proof=desk->play(L"",own,L"proof",L"proof|1"); // Tells a snapshot of this microphone from one of the headset.
    devices->choose(L"{desk}",eCapture,eConsole);
    check(within([&]{return micInUse(*mic.snapshot());}),"back once more");
    check(!mic.snapshot()->defaultMuted&&!mic.snapshot()->mutedHere,"unmuted elsewhere in the meantime, it is not shown as muted");
    proof->end();
    check(within([&]{return !micInUse(*mic.snapshot());}),"and nothing uses it");
    desk->outside(.5f,true);
    check(within([&]{return mic.snapshot()->defaultMuted;})&&!mic.snapshot()->mutedHere,"nor is a later muting taken for ours");
    desk->outside(.5f,false);
    check(within([&]{return !mic.snapshot()->defaultMuted;}),"and heard");
    devices->unplug(L"{headset}");

    devices->unplug(L"{desk}");
    check(within([&]{return !mic.snapshot()->available;}),"one that is unplugged is let go");
    check(desk->listeners.count()==0&&desk->arrivals.count()==0,"with everything that listened to it");
    check(mic.finish(3000),"the worker ends");
    check(devices->listeners.count()==0,"and listens no longer");
}

// The volume moves during a call, by automatic gain. That must not wake the window.
void quiet() {
    static std::atomic<int> messages;
    messages=0;
    WNDCLASSW type{};
    type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"MicMonitorScenario";
    type.lpfnWndProc=[](HWND hwnd,UINT msg,WPARAM w,LPARAM l)->LRESULT{
        if(msg==WM_APP){++messages;return 0;}
        return DefWindowProcW(hwnd,msg,w,l);
    };
    RegisterClassW(&type);
    const HWND window=CreateWindowExW(0,type.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,type.hInstance,nullptr);
    check(window!=nullptr,"a window for the messages");
    auto devices=fake::Make<fake::Devices>();
    auto desk=devices->plug(L"{desk}",L"マイク",Microphone);
    auto call=desk->play(L"",40,L"call",L"call|1");
    MicMonitor mic;
    const auto pump=[&]{MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))DispatchMessageW(&msg);};
    mic.open(window,WM_APP,[&](ComPtr<IMMDeviceEnumerator>& out){return devices.As(&out);});
    check(within([&]{pump();return messages>0&&micInUse(*mic.snapshot());}),"the window hears of the first reading");
    for(int i=0;i<500;++i){desk->outside(i/500.f,false);call->outside(i/500.f,false);}
    Sleep(100);pump();
    check(messages==1,"a volume that moves sends nothing");
    call->outside(1,true);
    check(within([&]{pump();return messages==2;}),"a change of the muting sends one message");
    check(mic.finish(3000),"the worker ends");
    DestroyWindow(window);
}

void failure() {
    MicMonitor mic;
    mic.open(nullptr,0,[](ComPtr<IMMDeviceEnumerator>&){return E_ACCESSDENIED;});
    check(within([&]{return mic.snapshot()->ready;})&&mic.snapshot()->status==E_ACCESSDENIED,"a failure is told");
    mic.toggleMute(L"");
    check(mic.finish(3000),"and ends the worker");
    MicMonitor unopened;
    unopened.toggleMute(L"");
    check(!unopened.snapshot()->ready&&unopened.finish(0),"nothing happens before it is opened");
}

void processes() {
    const auto found=runningCaptureApps({{L"micmonitorscenario.EXE"},{L"no-such-program.exe"}});
    check(found&&found->size()==1&&sameExe(found->front(),L"MicMonitorScenario.exe"),"a program that runs is found by its name");
}

int real() {
    MicMonitor mic;
    mic.open(nullptr,0);
    if(!within([&]{return mic.snapshot()->ready;},10000)){std::printf("no answer\n");return 1;}
    const auto now=mic.snapshot();
    std::printf("status 0x%08lX, microphone %s, apps %zu\n",static_cast<unsigned long>(now->status),now->available?"yes":"no",now->activeApps.size());
    LARGE_INTEGER unit{},from{},to{};
    QueryPerformanceFrequency(&unit);
    constexpr int rounds=200;
    double worst{};
    const auto begin=[&]{QueryPerformanceCounter(&from);};
    double sum{};
    for(int i=0;i<rounds;++i){
        begin();
        (void)runningCaptureApps(defaultCaptureApps());
        QueryPerformanceCounter(&to);
        const double ms=1000.*(to.QuadPart-from.QuadPart)/unit.QuadPart;
        sum+=ms;worst=std::max(worst,ms);
    }
    std::printf("processes: %.2f ms on average, %.2f ms at most\n",sum/rounds,worst);
    return mic.finish(3000)?0:1;
}
}

int main(int argc,char** argv) {
    if(argc>1&&std::string_view(argv[1])=="--devices")return real();
    const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    model();
    quiet();
    failure();
    processes();
    if(SUCCEEDED(apartment))CoUninitialize();
    std::printf(failures?"%d failed\n":"mic monitor: all passed\n",failures);
    return failures?1:0;
}
