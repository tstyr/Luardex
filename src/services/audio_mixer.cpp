#include "services/audio_mixer.h"
#include "core/background.h"
#include "core/storage.h"
#include "services/app_catalog.h"
#include <appmodel.h>
#include <atomic>
#include <audiopolicy.h>
#include <condition_variable>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <new>
#include <shlwapi.h>
#include <wrl/implements.h>

namespace dx {
namespace {
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
// Marks the changes made here, so that they are not taken for somebody else's.
constexpr GUID mixerContext{0x6f1d2f0e,0x4c1b,0x4a7e,{0x9b,0x54,0x2e,0x8a,0x61,0xd3,0x70,0x15}};
constexpr DWORD updateGapMs=15; // Other programs can move a volume far more often than a screen shows.
constexpr size_t processPathLimit=32768;

struct Change { std::optional<float> volume; std::optional<bool> muted; };
struct Wake {
    HANDLE event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    Wake()=default;
    Wake(const Wake&)=delete;
    Wake& operator=(const Wake&)=delete;
    ~Wake(){if(event)CloseHandle(event);}
};
}

// The workers that have not ended, of every opening.
struct AudioMixer::Running {
    std::mutex mutex;
    std::condition_variable ended;
    int count{};
};

struct AudioMixer::State {
    HWND owner{};
    UINT message{};
    Sources sources;
    Wake wake;
    std::atomic<bool> stop{},posted{};
    // Set by the callbacks of Windows, which must neither block nor release what they were given.
    std::atomic<bool> devicesChanged{true},valuesChanged{};
    std::mutex mutex;
    std::shared_ptr<const AudioSnapshot> shown{std::make_shared<AudioSnapshot>()};
    std::vector<std::pair<std::wstring,ComPtr<IAudioSessionControl>>> arrived; // By endpoint id.
    std::unordered_map<std::wstring,Change> changes;                         // device + '\n' + app key
    std::uint64_t asked{};
    void signal(){SetEvent(wake.event);}
};

namespace {
using State=AudioMixer::State;

class DeviceEvents : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IMMNotificationClient> {
public:
    explicit DeviceEvents(std::shared_ptr<State> state):state_(std::move(state)){}
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR,DWORD) override {return changed();}
    STDMETHODIMP OnDeviceAdded(LPCWSTR) override {return changed();}
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) override {return changed();}
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow,ERole role,LPCWSTR) override {
        return flow==eRender&&role==eMultimedia?changed():S_OK;
    }
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR,const PROPERTYKEY key) override {
        return IsEqualPropertyKey(key,PKEY_Device_FriendlyName)||IsEqualPropertyKey(key,PKEY_Device_DeviceDesc)?changed():S_OK;
    }
private:
    HRESULT changed(){state_->devicesChanged=true;state_->signal();return S_OK;}
    std::shared_ptr<State> state_;
};
class EndpointEvents : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IAudioEndpointVolumeCallback> {
public:
    explicit EndpointEvents(std::shared_ptr<State> state):state_(std::move(state)){}
    STDMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) override {
        if(data&&data->guidEventContext!=mixerContext){state_->valuesChanged=true;state_->signal();}
        return S_OK;
    }
private:
    std::shared_ptr<State> state_;
};
class SessionArrivals : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IAudioSessionNotification> {
public:
    SessionArrivals(std::shared_ptr<State> state,std::wstring device):state_(std::move(state)),device_(std::move(device)){}
    STDMETHODIMP OnSessionCreated(IAudioSessionControl* session) override {
        if(!session)return S_OK;
        {std::lock_guard lock(state_->mutex);state_->arrived.emplace_back(device_,session);}
        state_->signal();
        return S_OK;
    }
private:
    std::shared_ptr<State> state_;
    std::wstring device_;
};
class SessionEvents : public RuntimeClass<RuntimeClassFlags<ClassicCom>,IAudioSessionEvents> {
public:
    explicit SessionEvents(std::shared_ptr<State> state):state_(std::move(state)){}
    STDMETHODIMP OnDisplayNameChanged(LPCWSTR,LPCGUID) override {return changed();}
    STDMETHODIMP OnIconPathChanged(LPCWSTR,LPCGUID) override {return S_OK;}
    STDMETHODIMP OnSimpleVolumeChanged(float,BOOL,LPCGUID context) override {
        return context&&*context==mixerContext?S_OK:changed();
    }
    STDMETHODIMP OnChannelVolumeChanged(DWORD,float[],DWORD,LPCGUID) override {return S_OK;}
    STDMETHODIMP OnGroupingParamChanged(LPCGUID,LPCGUID) override {return S_OK;}
    STDMETHODIMP OnStateChanged(AudioSessionState next) override {return next==AudioSessionStateExpired?changed():S_OK;}
    STDMETHODIMP OnSessionDisconnected(AudioSessionDisconnectReason) override {gone=true;return changed();}
    std::atomic<bool> gone{};
private:
    HRESULT changed(){state_->valuesChanged=true;state_->signal();return S_OK;}
    std::shared_ptr<State> state_;
};

std::wstring taken(PWSTR text) {
    std::wstring result=text?text:L"";
    CoTaskMemFree(text);
    return result;
}
// The app name in a program's version information, such as "Google Chrome" for chrome.exe.
std::wstring describedName(const std::wstring& path) {
    DWORD ignored{};
    const DWORD size=GetFileVersionInfoSizeExW(FILE_VER_GET_LOCALISED,path.c_str(),&ignored);
    std::vector<BYTE> data(size);
    if(!size||!GetFileVersionInfoExW(FILE_VER_GET_LOCALISED,path.c_str(),0,size,data.data()))return {};
    struct Language { WORD language,page; }* languages{};
    UINT bytes{};
    if(!VerQueryValueW(data.data(),L"\\VarFileInfo\\Translation",reinterpret_cast<void**>(&languages),&bytes)||
        bytes<sizeof(Language))return {};
    wchar_t query[64]{};
    swprintf_s(query,L"\\StringFileInfo\\%04x%04x\\FileDescription",languages->language,languages->page);
    wchar_t* text{};
    if(!VerQueryValueW(data.data(),query,reinterpret_cast<void**>(&text),&bytes)||!text||!bytes)return {};
    std::wstring name(text,bytes);
    name.resize(wcsnlen(name.c_str(),name.size()));
    while(!name.empty()&&iswspace(name.back()))name.pop_back();
    return name;
}
struct Identity { std::wstring name,target; };
Identity processIdentity(DWORD pid) {
    Identity result;
    const HANDLE process=pid?OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid):nullptr;
    if(!process)return result;
    std::wstring path(processPathLimit,L'\0');
    DWORD length=static_cast<DWORD>(path.size());
    path.resize(QueryFullProcessImageNameW(process,0,path.data(),&length)?length:0);
    UINT32 idLength{};
    std::wstring appId;
    if(GetApplicationUserModelId(process,&idLength,nullptr)==ERROR_INSUFFICIENT_BUFFER&&idLength){
        appId.resize(idLength);
        if(GetApplicationUserModelId(process,&idLength,appId.data())!=ERROR_SUCCESS)idLength=1;
        appId.resize(idLength-1);
    }
    CloseHandle(process);
    if(!appId.empty()){
        result={appName(appId),L"shell:AppsFolder\\"+appId};
        if(result.name!=appId)return result;
    }
    if(!path.empty()){
        result={describedName(path),path};
        if(result.name.empty())result.name=fs::path(path).stem().wstring();
    }
    return result;
}

struct SessionPart {
    std::wstring instance;
    ComPtr<IAudioSessionControl> control;
    ComPtr<ISimpleAudioVolume> volume;
    ComPtr<SessionEvents> events;
    bool listening{};
    void end(){
        if(listening)control->UnregisterAudioSessionNotification(events.Get());
        listening=false;
    }
};
struct SessionGroup { AudioApp app; std::vector<SessionPart> parts; };
struct Output {
    AudioDevice device;
    ComPtr<IAudioEndpointVolume> volume;
    ComPtr<EndpointEvents> volumeEvents;
    ComPtr<IAudioSessionManager2> manager;
    ComPtr<SessionArrivals> arrivals;
    bool volumeListening{},arrivalsListening{};
    std::vector<SessionGroup> groups;
    void end(){
        for(auto& group:groups)for(auto& part:group.parts)part.end();
        groups.clear();
        if(arrivalsListening)manager->UnregisterSessionNotification(arrivals.Get());
        if(volumeListening)volume->UnregisterControlChangeNotify(volumeEvents.Get());
        arrivalsListening=volumeListening=false;
    }
};

AudioDeviceKind deviceKind(IPropertyStore* properties) {
    PROPVARIANT value{};
    AudioDeviceKind kind=AudioDeviceKind::other;
    if(SUCCEEDED(properties->GetValue(audioFormFactor,&value))&&value.vt==VT_UI4)
        switch(static_cast<EndpointFormFactor>(value.ulVal)){
        case Speakers:kind=AudioDeviceKind::speakers;break;
        case Headphones:kind=AudioDeviceKind::headphones;break;
        case Headset:case Handset:kind=AudioDeviceKind::headset;break;
        case DigitalAudioDisplayDevice:kind=AudioDeviceKind::display;break;
        case SPDIF:case UnknownDigitalPassthrough:kind=AudioDeviceKind::digital;break;
        default:break;
        }
    PropVariantClear(&value);
    return kind;
}

class Worker {
public:
    explicit Worker(std::shared_ptr<State> state):state_(std::move(state)){}
    void run() {
        // Nobody above catches: an exception that left the thread would end the program.
        HRESULT result=E_FAIL;
        try{
            result=start();
            if(SUCCEEDED(result))while(!state_->stop){
                step();
                if(WaitForSingleObject(state_->wake.event,INFINITE)==WAIT_FAILED)break;
            }
        }catch(const std::bad_alloc&){result=E_OUTOFMEMORY;}
        catch(...){result=E_FAIL;}
        if(FAILED(result)){
            log(L"Audio mixer unavailable "+errorHex(result));
            AudioSnapshot failed;
            failed.ready=true;failed.status=result;
            publish(std::move(failed));
        }
        for(auto& output:outputs_)output->end();
        outputs_.clear();
        {std::lock_guard lock(state_->mutex);state_->arrived.clear();} // They belong to this apartment.
        if(events_)enumerator_->UnregisterEndpointNotificationCallback(events_.Get());
    }
private:
    HRESULT start() {
        HRESULT hr=state_->sources.devices?state_->sources.devices(enumerator_):
            CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&enumerator_));
        if(FAILED(hr))return hr;
        auto events=Microsoft::WRL::Make<DeviceEvents>(state_);
        if(!events)return E_OUTOFMEMORY;
        hr=enumerator_->RegisterEndpointNotificationCallback(events.Get());
        if(SUCCEEDED(hr))events_=std::move(events);
        else log(L"Audio output changes are not reported "+errorHex(hr)); // The list still shows the present state.
        return S_OK;
    }
    void step() {
        applyChanges();
        bool changed=!published_;
        if(state_->devicesChanged.exchange(false)){readDevices();changed=true;}
        changed|=takeArrived();
        if(state_->valuesChanged.exchange(false)||changed){
            const auto now=GetTickCount64();
            if(!changed&&now-lastRead_<updateGapMs){
                Sleep(static_cast<DWORD>(updateGapMs-(now-lastRead_)));
                applyChanges();
            }
            readValues();
            lastRead_=GetTickCount64();
            changed=true;
        }
        if(changed||applied_!=publishedChange_)publish(current());
        // The picture of an app may take long to load; the list is shown before it.
        if(!state_->stop&&loadIcon())state_->signal();
    }

    HRESULT readDevices() {
        ComPtr<IMMDeviceCollection> found;
        ComPtr<IMMDevice> usual;
        PWSTR text{};
        std::wstring usualId;
        if(SUCCEEDED(enumerator_->GetDefaultAudioEndpoint(eRender,eMultimedia,&usual))&&SUCCEEDED(usual->GetId(&text)))
            usualId=taken(text);
        UINT count{};
        status_=enumerator_->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&found);
        if(SUCCEEDED(status_))status_=found->GetCount(&count);
        if(FAILED(status_)){
            log(L"Audio outputs unavailable "+errorHex(status_));
            count=0;
        }
        std::vector<std::wstring> present;
        for(UINT i=0;i<count;++i){
            ComPtr<IMMDevice> device;
            text=nullptr;
            if(FAILED(found->Item(i,&device))||FAILED(device->GetId(&text)))continue;
            const auto id=taken(text);
            present.push_back(id);
            const auto known=std::find_if(outputs_.begin(),outputs_.end(),[&](const auto& o){return o->device.id==id;});
            if(known==outputs_.end()){
                auto output=std::make_unique<Output>();
                output->device.id=id;
                describe(output->device,device.Get());
                listen(*output,device.Get());
                outputs_.push_back(std::move(output));
            }else describe((*known)->device,device.Get());
        }
        std::erase_if(outputs_,[&](const auto& output){
            if(std::find(present.begin(),present.end(),output->device.id)!=present.end())return false;
            output->end();
            return true;
        });
        for(auto& output:outputs_)output->device.isDefault=output->device.id==usualId;
        // The usual output comes first when the mixer opens. Later the outputs keep their places: a list that
        // rearranges itself moves away from under the pointer.
        if(!published_)std::stable_partition(outputs_.begin(),outputs_.end(),[](const auto& o){return o->device.isDefault;});
        readUnplugged();
        return status_;
    }
    // A socket or a monitor output that nothing is connected to.
    void readUnplugged() {
        unplugged_.clear();
        ComPtr<IMMDeviceCollection> found;
        UINT count{};
        if(FAILED(enumerator_->EnumAudioEndpoints(eRender,DEVICE_STATE_UNPLUGGED,&found))||FAILED(found->GetCount(&count)))return;
        for(UINT i=0;i<count;++i){
            ComPtr<IMMDevice> device;
            PWSTR text{};
            if(FAILED(found->Item(i,&device))||FAILED(device->GetId(&text)))continue;
            AudioDevice output;
            output.id=taken(text);
            describe(output,device.Get());
            unplugged_.push_back(std::move(output));
        }
    }
    static void describe(AudioDevice& output,IMMDevice* device) {
        ComPtr<IPropertyStore> properties;
        if(FAILED(device->OpenPropertyStore(STGM_READ,&properties)))return;
        PROPVARIANT value{};
        if(SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)
            output.name=value.pwszVal;
        PropVariantClear(&value);
        if(output.name.empty())output.name=L"音声出力";
        output.kind=deviceKind(properties.Get());
    }
    void listen(Output& output,IMMDevice* device) {
        if(SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume),CLSCTX_INPROC_SERVER,nullptr,
            reinterpret_cast<void**>(output.volume.GetAddressOf())))){
            output.volumeEvents=Microsoft::WRL::Make<EndpointEvents>(state_);
            output.volumeListening=output.volumeEvents&&
                SUCCEEDED(output.volume->RegisterControlChangeNotify(output.volumeEvents.Get()));
        }
        if(!state_->sources.apps)return;
        ComPtr<IAudioSessionEnumerator> sessions;
        const HRESULT hr=device->Activate(__uuidof(IAudioSessionManager2),CLSCTX_INPROC_SERVER,nullptr,
            reinterpret_cast<void**>(output.manager.GetAddressOf()));
        if(FAILED(hr)){log(L"Audio sessions unavailable "+errorHex(hr));return;}
        output.arrivals=Microsoft::WRL::Make<SessionArrivals>(state_,output.device.id);
        output.arrivalsListening=output.arrivals&&
            SUCCEEDED(output.manager->RegisterSessionNotification(output.arrivals.Get()));
        // New sessions are reported only after the present ones have been asked for.
        int count{};
        if(FAILED(output.manager->GetSessionEnumerator(&sessions))||FAILED(sessions->GetCount(&count)))return;
        for(int i=0;i<count;++i){
            ComPtr<IAudioSessionControl> session;
            if(SUCCEEDED(sessions->GetSession(i,&session)))add(output,std::move(session));
        }
    }
    bool add(Output& output,ComPtr<IAudioSessionControl> control) {
        ComPtr<IAudioSessionControl2> session;
        AudioSessionState now{};
        PWSTR text{};
        if(FAILED(control->GetState(&now))||now==AudioSessionStateExpired||FAILED(control.As(&session)))return false;
        SessionPart part;
        if(FAILED(session->GetSessionInstanceIdentifier(&text)))return false;
        part.instance=taken(text);
        for(const auto& group:output.groups)for(const auto& known:group.parts)
            if(known.instance==part.instance)return false; // Reported and enumerated at the same time.
        AudioApp app;
        app.device=output.device.id;
        text=nullptr;
        if(SUCCEEDED(session->GetSessionIdentifier(&text)))app.session=taken(text);
        if(FAILED(session->GetProcessId(&app.pid)))app.pid=0;
        app.system=session->IsSystemSoundsSession()==S_OK;
        part.control=std::move(control);
        part.control.As(&part.volume);
        part.events=Microsoft::WRL::Make<SessionEvents>(state_);
        part.listening=part.events&&SUCCEEDED(part.control->RegisterAudioSessionNotification(part.events.Get()));
        const auto key=app.key();
        const auto same=std::find_if(output.groups.begin(),output.groups.end(),[&](const auto& g){return g.app.key()==key;});
        if(same!=output.groups.end()){same->parts.push_back(std::move(part));return true;}
        if(app.system)app.name=L"システム サウンド";
        else{
            auto identity=processIdentity(app.pid);
            app.target=std::move(identity.target);
            app.name=std::move(identity.name);
        }
        SessionGroup group{std::move(app),{}};
        group.parts.push_back(std::move(part));
        // Apps in the order in which they appeared, and the sounds of Windows after them.
        const auto before=group.app.system?output.groups.end():
            std::find_if(output.groups.begin(),output.groups.end(),[](const auto& g){return g.app.system;});
        output.groups.insert(before,std::move(group));
        return true;
    }
    bool takeArrived() {
        decltype(state_->arrived) arrived;
        {std::lock_guard lock(state_->mutex);arrived.swap(state_->arrived);}
        bool changed=false;
        for(auto& [device,session]:arrived)for(auto& output:outputs_)
            if(output->device.id==device)changed|=add(*output,std::move(session));
        return changed;
    }

    static void readApp(SessionGroup& group) {
        AudioApp& app=group.app;
        app.adjustable=false;
        for(const auto& part:group.parts){
            float volume{};BOOL muted{};
            if(!part.volume||FAILED(part.volume->GetMasterVolume(&volume))||FAILED(part.volume->GetMute(&muted)))continue;
            app.volume=volume;app.muted=muted!=FALSE;app.adjustable=true;
            break;
        }
        if(app.system)return;
        // The name an app gives its sound comes before that of its program.
        PWSTR text{};
        if(SUCCEEDED(group.parts.front().control->GetDisplayName(&text))){
            auto name=taken(text);
            wchar_t resolved[256]{};
            if(name.starts_with(L"@"))name=SUCCEEDED(SHLoadIndirectString(name.c_str(),resolved,256,nullptr))?resolved:L"";
            if(!name.empty())app.name=std::move(name);
        }
        if(app.name.empty())app.name=L"名前のないアプリ";
    }
    void readValues() {
        for(auto& output:outputs_){
            BOOL muted{};
            auto& device=output->device;
            device.adjustable=output->volume&&SUCCEEDED(output->volume->GetMasterVolumeLevelScalar(&device.volume))&&
                SUCCEEDED(output->volume->GetMute(&muted));
            device.muted=muted!=FALSE;
            std::erase_if(output->groups,[](SessionGroup& group){
                std::erase_if(group.parts,[](SessionPart& part){
                    AudioSessionState now{};
                    if(!(part.events&&part.events->gone)&&SUCCEEDED(part.control->GetState(&now))&&now!=AudioSessionStateExpired)return false;
                    part.end();
                    return true;
                });
                if(group.parts.empty())return true;
                readApp(group);
                return false;
            });
        }
    }

    void applyChanges() {
        std::unordered_map<std::wstring,Change> changes;
        std::uint64_t upTo{};
        {std::lock_guard lock(state_->mutex);changes.swap(state_->changes);upTo=state_->asked;}
        for(auto& output:outputs_){
            if(const auto found=changes.find(output->device.id+L'\n');found!=changes.end()&&output->volume){
                const auto& change=found->second;
                HRESULT hr=S_OK;
                if(change.volume)hr=output->volume->SetMasterVolumeLevelScalar(*change.volume,&mixerContext);
                if(SUCCEEDED(hr)&&change.muted)hr=output->volume->SetMute(*change.muted,&mixerContext);
                report(hr);
                state_->valuesChanged=true;
            }
            for(auto& group:output->groups){
                const auto found=changes.find(output->device.id+L'\n'+group.app.key());
                if(found==changes.end())continue;
                for(auto& part:group.parts){
                    if(!part.volume)continue;
                    HRESULT hr=S_OK;
                    if(found->second.volume)hr=part.volume->SetMasterVolume(*found->second.volume,&mixerContext);
                    if(SUCCEEDED(hr)&&found->second.muted)hr=part.volume->SetMute(*found->second.muted,&mixerContext);
                    report(hr);
                }
                state_->valuesChanged=true; // What Windows made of it is read back, also after a refusal.
            }
        }
        applied_=upTo;
    }
    void report(HRESULT hr) {
        if(FAILED(hr)&&hr!=std::exchange(reported_,hr))log(L"Audio volume could not be changed "+errorHex(hr));
    }

    AudioSnapshot current() const {
        AudioSnapshot result;
        result.ready=true;result.status=status_;result.applied=applied_;
        result.unplugged=unplugged_;
        for(const auto& output:outputs_){
            result.devices.push_back(output->device);
            for(const auto& group:output->groups)result.apps.push_back(group.app);
        }
        return result;
    }
    void publish(AudioSnapshot next) {
        publishedChange_=next.applied;
        published_=true;
        {std::lock_guard lock(state_->mutex);state_->shown=std::make_shared<AudioSnapshot>(std::move(next));}
        // One message at a time: a window that is busy does not get a queue of them.
        if(!state_->stop&&!state_->posted.exchange(true))
            if(!PostMessageW(state_->owner,state_->message,0,0))state_->posted=false;
    }
    bool loadIcon() {
        if(!state_->sources.icon)return false;
        for(auto& output:outputs_)for(auto& group:output->groups){
            auto& app=group.app;
            if(app.icon||app.target.empty())continue;
            auto found=icons_.find(app.target);
            if(found==icons_.end()){
                std::shared_ptr<const void> icon; // Without one the row keeps the general picture.
                try{icon=state_->sources.icon(app.target);}
                catch(...){log(L"Audio mixer icon could not be read");}
                found=icons_.emplace(app.target,std::move(icon)).first;
            }
            if(!found->second){app.target.clear();continue;}
            app.icon=found->second;
            state_->valuesChanged=true;
            return true;
        }
        return false;
    }

    std::shared_ptr<State> state_;
    ComPtr<IMMDeviceEnumerator> enumerator_;
    ComPtr<DeviceEvents> events_;
    std::vector<std::unique_ptr<Output>> outputs_;
    std::unordered_map<std::wstring,std::shared_ptr<const void>> icons_;
    std::vector<AudioDevice> unplugged_;
    HRESULT status_{S_OK},reported_{S_OK};
    ULONGLONG lastRead_{};
    std::uint64_t applied_{},publishedChange_{};
    bool published_{};
};
}

void AudioMixer::open(HWND owner,UINT message,Sources sources) {
    if(state_)return;
    auto state=std::make_shared<State>();
    if(!state->wake.event){log(L"Audio mixer could not start");return;}
    state->owner=owner;state->message=message;state->sources=std::move(sources);

    if(!running_)running_=std::make_shared<Running>();
    {std::lock_guard lock(running_->mutex);++running_->count;}
    const auto ended=[](Running& running){
        {std::lock_guard lock(running.mutex);--running.count;}
        running.ended.notify_all();
    };
    // On its own from here: a driver that does not answer must not hold the window, not even on closing.
    if(!runInBackground(L"audio mixer",[state,running=running_,ended]() mutable {
        const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        {Worker worker(state);worker.run();}
        if(SUCCEEDED(apartment))CoUninitialize();
        state.reset(); // With the last snapshot.
        ended(*running);
    })){ended(*running_);log(L"Audio mixer could not start");return;}
    state_=std::move(state);
}

void AudioMixer::close() {
    if(!state_)return;
    state_->stop=true;
    state_->signal();
    state_.reset();
}

bool AudioMixer::finish(DWORD milliseconds) {
    close();
    if(!running_)return true;
    std::unique_lock lock(running_->mutex);
    return running_->ended.wait_for(lock,std::chrono::milliseconds(milliseconds),[&]{return running_->count==0;});
}

std::shared_ptr<const AudioSnapshot> AudioMixer::snapshot() const {
    if(!state_)return std::make_shared<AudioSnapshot>();
    state_->posted=false; // Before reading: a snapshot made from here on sends a message again.
    std::lock_guard lock(state_->mutex);
    return state_->shown;
}

namespace {
std::uint64_t ask(State& state,const std::wstring& device,const std::wstring& app,const Change& change) {
    std::uint64_t number{};
    {
        std::lock_guard lock(state.mutex);
        auto& waiting=state.changes[device+L'\n'+app];
        if(change.volume)waiting.volume=change.volume;
        if(change.muted)waiting.muted=change.muted;
        number=++state.asked;
    }
    state.signal();
    return number;
}
}
std::uint64_t AudioMixer::setVolume(const std::wstring& device,const std::wstring& app,float volume) {
    return state_?ask(*state_,device,app,{std::clamp(volume,0.f,1.f),{}}):0;
}
std::uint64_t AudioMixer::setMuted(const std::wstring& device,const std::wstring& app,bool muted) {
    return state_?ask(*state_,device,app,{{},muted}):0;
}
} // namespace dx
