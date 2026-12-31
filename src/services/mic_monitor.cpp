#include "services/mic_monitor.h"
#include "core/background.h"
#include "core/storage.h"
#include "core/worker_apartment.h"
#include <atomic>
#include <audiopolicy.h>
#include <chrono>
#include <condition_variable>
#include <endpointvolume.h>
#include <mutex>
#include <new>
#include <wrl/implements.h>

namespace dx {
namespace {
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
constexpr size_t processPathLimit=32768;
struct Wake {
    HANDLE event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    Wake()=default;
    Wake(const Wake&)=delete;
    Wake& operator=(const Wake&)=delete;
    ~Wake(){if(event)CloseHandle(event);}
};
}

// The workers that have not ended, of every opening.
struct MicMonitor::Running {
    std::mutex mutex;
    std::condition_variable ended;
    int count{};
};

struct MicMonitor::State {
    HWND owner{};
    UINT message{};
    Devices devices;
    Wake wake;
    std::atomic<bool> stop{},posted{};
    // Set by the callbacks of Windows, which must neither block nor release what they were given.
    std::atomic<bool> devicesChanged{true};
    std::mutex mutex;
    std::shared_ptr<const MicSnapshot> shown{std::make_shared<MicSnapshot>()};
    std::vector<std::pair<std::wstring,ComPtr<IAudioSessionControl>>> arrived; // By endpoint id.
    std::vector<std::wstring> toggles;
    void signal(){SetEvent(wake.event);}
};

namespace {
using State=MicMonitor::State;

class DeviceEvents : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IMMNotificationClient> {
public:
    explicit DeviceEvents(std::shared_ptr<State> state):state_(std::move(state)){}
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR,DWORD) override {return changed();}
    STDMETHODIMP OnDeviceAdded(LPCWSTR) override {return changed();}
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) override {return changed();}
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow,ERole,LPCWSTR) override {return flow==eCapture?changed():S_OK;}
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR,const PROPERTYKEY) override {return S_OK;}
private:
    HRESULT changed(){state_->devicesChanged=true;state_->signal();return S_OK;}
    std::shared_ptr<State> state_;
};
// Calls with automatic gain move the volume all the time. Only a change of the muting wakes the worker.
class MuteWatch {
public:
    explicit MuteWatch(std::shared_ptr<State> state):state_(std::move(state)){}
    HRESULT note(BOOL muted){
        const int next=muted!=FALSE;
        if(last_.exchange(next)!=next)state_->signal();
        return S_OK;
    }
private:
    std::shared_ptr<State> state_;
    std::atomic<int> last_{-1};
};
class EndpointEvents : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IAudioEndpointVolumeCallback> {
public:
    explicit EndpointEvents(std::shared_ptr<State> state):mute_(std::move(state)){}
    STDMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) override {return data?mute_.note(data->bMuted):S_OK;}
private:
    MuteWatch mute_;
};
class SessionArrivals final : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IAudioSessionNotification> {
public:
    SessionArrivals(std::shared_ptr<State> state,std::wstring endpointId)
        : state_(std::move(state)), endpointId_(std::move(endpointId)) {}
    STDMETHODIMP OnSessionCreated(IAudioSessionControl* created) override {
        if(!created)return S_OK;
        std::lock_guard guard(state_->mutex);
        state_->arrived.emplace_back(endpointId_,created);
        state_->signal();
        return S_OK;
    }
private:
    std::shared_ptr<State> state_;
    std::wstring endpointId_;
};
class SessionEvents final : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IAudioSessionEvents> {
public:
    explicit SessionEvents(std::shared_ptr<State> state):state_(state),mute_(std::move(state)){}
    STDMETHODIMP OnDisplayNameChanged(LPCWSTR,LPCGUID) override {return S_OK;}
    STDMETHODIMP OnIconPathChanged(LPCWSTR,LPCGUID) override {return S_OK;}
    STDMETHODIMP OnGroupingParamChanged(LPCGUID,LPCGUID) override {return S_OK;}
    STDMETHODIMP OnChannelVolumeChanged(DWORD,float[],DWORD,LPCGUID) override {return S_OK;}
    STDMETHODIMP OnSimpleVolumeChanged(float,BOOL isMuted,LPCGUID) override {return mute_.note(isMuted);}
    STDMETHODIMP OnStateChanged(AudioSessionState) override {
        // Sessions commonly remain alive across recording start/stop transitions.
        state_->signal();
        return S_OK;
    }
    STDMETHODIMP OnSessionDisconnected(AudioSessionDisconnectReason) override {
        gone.store(true);
        state_->signal();
        return S_OK;
    }
    std::atomic<bool> gone{false};
private:
    std::shared_ptr<State> state_;
    MuteWatch mute_;
};

std::wstring taken(PWSTR text) {
    std::wstring result=text?text:L"";
    CoTaskMemFree(text);
    return result;
}
// Only the file name leaves this function: the folders of a path can hold the name of a person.
std::wstring programFile(DWORD pid) {
    const HANDLE process=pid?OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid):nullptr;
    if(!process)return {};
    std::wstring path(processPathLimit,L'\0');
    DWORD length=static_cast<DWORD>(path.size());
    path.resize(QueryFullProcessImageNameW(process,0,path.data(),&length)?length:0);
    CloseHandle(process);
    return path.substr(path.find_last_of(L'\\')+1);
}

struct Session {
    std::wstring instance,key,exe;
    ComPtr<IAudioSessionControl> control;
    ComPtr<ISimpleAudioVolume> volume;
    ComPtr<SessionEvents> events;
    bool listening{},active{};
    void end(){
        if(listening)control->UnregisterAudioSessionNotification(events.Get());
        listening=false;
    }
};
struct Input {
    std::wstring id;
    ComPtr<IAudioEndpointVolume> volume;
    ComPtr<EndpointEvents> volumeEvents;
    ComPtr<IAudioSessionManager2> manager;
    ComPtr<SessionArrivals> arrivals;
    bool volumeListening{},arrivalsListening{},mutedHere{};
    std::vector<Session> sessions;
    void end(){
        for(auto& session:sessions)session.end();
        sessions.clear();
        if(arrivalsListening)manager->UnregisterSessionNotification(arrivals.Get());
        if(volumeListening)volume->UnregisterControlChangeNotify(volumeEvents.Get());
        arrivalsListening=volumeListening=false;
    }
};

class Worker {
public:
    explicit Worker(std::shared_ptr<State> state):state_(std::move(state)){}
    void run() {
        const HRESULT initResult=executeGuarded();
        if(FAILED(initResult))publishFailure(initResult);
        cleanupInputs();
    }
private:
    HRESULT executeGuarded() {
        // Keep thread exceptions contained so the host process never terminates.
        try{
            const HRESULT hr=initializeEnumerator();
            if(FAILED(hr))return hr;
            loopUntilStopped();
            return S_OK;
        }catch(const std::bad_alloc&){
            return E_OUTOFMEMORY;
        }catch(...){
            return E_FAIL;
        }
    }
    void publishFailure(HRESULT hr) {
        log(L"Microphone monitor unavailable "+errorHex(hr));
        MicSnapshot failed{.ready=true,.status=hr};
        publish(std::move(failed));
    }
    void loopUntilStopped() {
        while(!state_->stop){
            step();
            if(WaitForSingleObject(state_->wake.event,INFINITE)==WAIT_FAILED)return;
        }
    }
    void cleanupInputs() {
        for(auto& input:inputs_)input->end();
        inputs_.clear();
        {
            std::lock_guard lock(state_->mutex);
            state_->arrived.clear(); // Release COM pointers on this apartment thread.
        }
        if(events_)enumerator_->UnregisterEndpointNotificationCallback(events_.Get());
    }
    HRESULT initializeEnumerator() {
        const HRESULT createHr=state_->devices?state_->devices(enumerator_):
            CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&enumerator_));
        if(FAILED(createHr))return createHr;
        auto listener=Microsoft::WRL::Make<DeviceEvents>(state_);
        if(!listener)return E_OUTOFMEMORY;
        const HRESULT notifyHr=enumerator_->RegisterEndpointNotificationCallback(listener.Get());
        if(FAILED(notifyHr))log(L"Microphone changes are not reported "+errorHex(notifyHr));
        else events_=std::move(listener);
        return S_OK;
    }
    void step() {
        if(state_->devicesChanged.exchange(false))readDevices();
        takeArrived();
        auto next=read();
        decltype(state_->toggles) toggles;
        {std::lock_guard lock(state_->mutex);toggles.swap(state_->toggles);}
        for(const auto& key:toggles){
            toggle(key,next);
            next=read(); // What Windows made of it, also after a refusal.
        }
        if(next!=last_)publish(std::move(next));
    }

    // The microphone for calls and the one for everything else; mostly the same.
    void readDevices() {
        std::vector<std::wstring> wanted;
        status_=S_OK;
        for(const auto role:{eCommunications,eConsole}){
            ComPtr<IMMDevice> device;
            PWSTR text{};
            HRESULT hr=enumerator_->GetDefaultAudioEndpoint(eCapture,role,&device);
            if(SUCCEEDED(hr))hr=device->GetId(&text);
            if(FAILED(hr)){
                // A PC without a microphone is no fault.
                if(hr!=HRESULT_FROM_WIN32(ERROR_NOT_FOUND)){
                    status_=hr;
                    if(hr!=std::exchange(reported_,hr))log(L"Microphone unavailable "+errorHex(hr));
                }
                continue;
            }
            auto id=taken(text);
            if(std::find(wanted.begin(),wanted.end(),id)!=wanted.end())continue;
            if(std::none_of(inputs_.begin(),inputs_.end(),[&](const auto& input){return input->id==id;})){
                auto input=std::make_unique<Input>();
                input->id=id;
                // Muted here before another microphone took its place. read() drops it if it is heard by now.
                input->mutedHere=std::erase(mutedAway_,id)!=0;
                listen(*input,device.Get());
                inputs_.push_back(std::move(input));
            }
            wanted.push_back(std::move(id));
        }
        std::erase_if(inputs_,[&](const auto& input){
            if(std::find(wanted.begin(),wanted.end(),input->id)!=wanted.end())return false;
            // It may have been heard again since the last read(). One that does not answer has been unplugged.
            BOOL muted=TRUE;
            if(input->mutedHere&&input->volume&&FAILED(input->volume->GetMute(&muted)))muted=TRUE;
            if(input->mutedHere&&muted)mutedAway_.push_back(input->id);
            input->end();
            return true;
        });
    }
    void listen(Input& input,IMMDevice* device) {
        if(SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume),CLSCTX_INPROC_SERVER,nullptr,
            reinterpret_cast<void**>(input.volume.GetAddressOf())))){
            input.volumeEvents=Microsoft::WRL::Make<EndpointEvents>(state_);
            input.volumeListening=input.volumeEvents&&
                SUCCEEDED(input.volume->RegisterControlChangeNotify(input.volumeEvents.Get()));
        }
        // This looks at the sessions of others. It opens no stream, so the microphone itself stays unused.
        const HRESULT hr=device->Activate(__uuidof(IAudioSessionManager2),CLSCTX_INPROC_SERVER,nullptr,
            reinterpret_cast<void**>(input.manager.GetAddressOf()));
        if(FAILED(hr)){log(L"Microphone sessions unavailable "+errorHex(hr));return;}
        input.arrivals=Microsoft::WRL::Make<SessionArrivals>(state_,input.id);
        input.arrivalsListening=input.arrivals&&
            SUCCEEDED(input.manager->RegisterSessionNotification(input.arrivals.Get()));
        // New sessions are reported only after the present ones have been asked for.
        ComPtr<IAudioSessionEnumerator> sessions;
        int count{};
        if(FAILED(input.manager->GetSessionEnumerator(&sessions))||FAILED(sessions->GetCount(&count)))return;
        for(int i=0;i<count;++i){
            ComPtr<IAudioSessionControl> session;
            if(SUCCEEDED(sessions->GetSession(i,&session)))add(input,std::move(session));
        }
    }
    void add(Input& input,ComPtr<IAudioSessionControl> control) {
        ComPtr<IAudioSessionControl2> details;
        PWSTR text{};
        if(FAILED(control.As(&details))||FAILED(details->GetSessionInstanceIdentifier(&text)))return;
        Session session;
        session.instance=taken(text);
        for(const auto& known:input.sessions)
            if(known.instance==session.instance)return; // Reported and enumerated at the same time.
        DWORD pid{};
        if(FAILED(details->GetProcessId(&pid)))pid=0;
        // Not the identifier of Windows, which holds the path of the program.
        session.key=std::to_wstring(pid);
        session.exe=programFile(pid);
        session.control=std::move(control);
        session.control.As(&session.volume);
        session.events=Microsoft::WRL::Make<SessionEvents>(state_);
        session.listening=session.events&&SUCCEEDED(session.control->RegisterAudioSessionNotification(session.events.Get()));
        input.sessions.push_back(std::move(session));
    }
    void takeArrived() {
        decltype(state_->arrived) arrived;
        {std::lock_guard lock(state_->mutex);arrived.swap(state_->arrived);}
        for(auto& [device,session]:arrived)for(auto& input:inputs_)
            if(input->id==device)add(*input,session);
    }

    MicSnapshot read() {
        MicSnapshot result;
        result.ready=true;result.status=status_;result.available=!inputs_.empty();
        size_t readable{},silent{};
        for(auto& input:inputs_){
            BOOL muted{};
            if(input->volume&&SUCCEEDED(input->volume->GetMute(&muted))){
                ++readable;
                if(muted)++silent;
                else input->mutedHere=false;
            }
            result.mutedHere|=input->mutedHere;
            std::erase_if(input->sessions,[](Session& session){
                AudioSessionState now{};
                if((session.events&&session.events->gone)||FAILED(session.control->GetState(&now))||now==AudioSessionStateExpired){
                    session.end();
                    return true;
                }
                session.active=now==AudioSessionStateActive;
                return false;
            });
            for(const auto& session:input->sessions){
                if(!session.active)continue;
                BOOL quiet{};
                const bool off=session.volume&&SUCCEEDED(session.volume->GetMute(&quiet))&&quiet;
                const auto known=std::find_if(result.activeApps.begin(),result.activeApps.end(),
                    [&](const MicApp& app){return app.key==session.key;});
                if(known!=result.activeApps.end()){known->muted=known->muted&&off;continue;} // One that is heard counts.
                auto name=session.exe;
                if(name.size()>4&&equal(std::wstring_view(name).substr(name.size()-4),L".exe"))name.resize(name.size()-4);
                result.activeApps.push_back({session.key,std::move(name),session.exe,off});
            }
        }
        // With two microphones, one that is still open counts as open.
        result.defaultMuted=readable&&silent==readable;
        return result;
    }
    void toggle(const std::wstring& key,const MicSnapshot& now) {
        if(key.empty()){
            for(auto& input:inputs_){
                if(!input->volume)continue;
                const HRESULT hr=input->volume->SetMute(!now.defaultMuted,nullptr);
                report(hr);
                if(SUCCEEDED(hr))input->mutedHere=!now.defaultMuted;
            }
            return;
        }
        const auto app=std::find_if(now.activeApps.begin(),now.activeApps.end(),[&](const MicApp& a){return a.key==key;});
        if(app==now.activeApps.end())return; // It has stopped recording in the meantime.
        for(auto& input:inputs_)for(auto& session:input->sessions)
            if(session.key==key&&session.volume)report(session.volume->SetMute(!app->muted,nullptr));
    }
    void report(HRESULT hr) {
        if(FAILED(hr)&&hr!=std::exchange(reported_,hr))log(L"Microphone could not be muted or unmuted "+errorHex(hr));
    }
    void publish(MicSnapshot next) {
        last_=next;
        {std::lock_guard lock(state_->mutex);state_->shown=std::make_shared<MicSnapshot>(std::move(next));}
        // One message at a time: a window that is busy does not get a queue of them.
        if(!state_->stop&&!state_->posted.exchange(true))
            if(!PostMessageW(state_->owner,state_->message,0,0))state_->posted=false;
    }

    std::shared_ptr<State> state_;
    ComPtr<IMMDeviceEnumerator> enumerator_;
    ComPtr<DeviceEvents> events_;
    std::vector<std::unique_ptr<Input>> inputs_;
    std::vector<std::wstring> mutedAway_; // Muted here and not the default one now. Each once.
    MicSnapshot last_; // Not ready, so the first reading is always published.
    HRESULT status_{S_OK},reported_{S_OK};
};
}

void MicMonitor::open(HWND owner,UINT message,Devices devices) {
    if(state_)return;
    auto state=std::make_shared<State>();
    if(!state->wake.event){log(L"Microphone monitor could not start");return;}
    state->owner=owner;
    state->message=message;
    state->devices=std::move(devices);

    if(!running_)running_=std::make_shared<Running>();
    auto running=running_;
    struct ActiveSlot {
        std::shared_ptr<Running> tracker;
        explicit ActiveSlot(std::shared_ptr<Running> t):tracker(std::move(t)){
            std::lock_guard lock(tracker->mutex);
            ++tracker->count;
        }
        ~ActiveSlot(){
            {std::lock_guard lock(tracker->mutex);--tracker->count;}
            tracker->ended.notify_all();
        }
        ActiveSlot(const ActiveSlot&)=delete;
        ActiveSlot& operator=(const ActiveSlot&)=delete;
    };
    auto slot=std::make_shared<ActiveSlot>(running);
    // Detach lifetime so unresponsive audio drivers never stall the UI thread on close.
    const bool launched=runInBackground(L"microphone monitor",[state,slot]() mutable {
        try{
            const WorkerApartment apartment;
            Worker(state).run();
        }catch(...){
            log(L"Microphone monitor apartment failed");
        }
        state.reset();
        slot.reset();
    });
    if(!launched){log(L"Microphone monitor could not start");return;}
    state_=std::move(state);
}

void MicMonitor::close() {
    if(!state_)return;
    state_->stop=true;
    state_->signal();
    state_.reset();
}

bool MicMonitor::finish(DWORD milliseconds) {
    close();
    if(!running_)return true;
    std::unique_lock lock(running_->mutex);
    return running_->ended.wait_for(lock,std::chrono::milliseconds(milliseconds),[&]{return running_->count==0;});
}

std::shared_ptr<const MicSnapshot> MicMonitor::snapshot() const {
    if(!state_)return std::make_shared<MicSnapshot>();
    state_->posted=false; // Before reading: a snapshot made from here on sends a message again.
    std::lock_guard lock(state_->mutex);
    return state_->shown;
}

void MicMonitor::toggleMute(const std::wstring& sessionKey) {
    if(!state_)return;
    {std::lock_guard lock(state_->mutex);state_->toggles.push_back(sessionKey);}
    state_->signal();
}
} // namespace dx
