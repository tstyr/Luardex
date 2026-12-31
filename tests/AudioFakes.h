#pragma once
// Outputs and app sounds that exist only here, behind the interfaces of Windows. They stand in for hardware that
// a test machine lacks: several outputs, apps that come and go, and other programs that move a volume.
#include "services/audio_mixer.h"
#include <algorithm>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <memory>
#include <mmdeviceapi.h>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <wrl/implements.h>

namespace fake {
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
template<class... I> using Com=RuntimeClass<RuntimeClassFlags<ClassicCom>,I...>;

inline HRESULT text(const std::wstring& value,LPWSTR* out) {
    *out=static_cast<LPWSTR>(CoTaskMemAlloc((value.size()+1)*sizeof(wchar_t)));
    if(!*out)return E_OUTOFMEMORY;
    wcscpy_s(*out,value.size()+1,value.c_str());
    return S_OK;
}
// Calls the listeners outside the lock, as they may call back.
template<class I> struct Listeners {
    std::mutex mutex;
    std::vector<ComPtr<I>> all;
    HRESULT add(I* one){std::lock_guard lock(mutex);all.emplace_back(one);return S_OK;}
    HRESULT remove(I* one){
        std::lock_guard lock(mutex);
        return std::erase_if(all,[&](const auto& e){return e.Get()==one;})?S_OK:E_NOTFOUND;
    }
    size_t count(){std::lock_guard lock(mutex);return all.size();}
    template<class F> void each(F&& call){
        std::vector<ComPtr<I>> now;
        {std::lock_guard lock(mutex);now=all;}
        for(auto& one:now)call(one.Get());
    }
};

class Session : public Com<IAudioSessionControl2,IAudioSessionControl,ISimpleAudioVolume> {
public:
    std::wstring name,identifier,instance;
    DWORD pid{};
    bool system{},locked{}; // locked: Windows refuses to read or change it.
    std::atomic<float> volume{1};
    std::atomic<BOOL> mute{};
    std::atomic<AudioSessionState> state{AudioSessionStateActive};
    std::atomic<int> sets{};
    Listeners<IAudioSessionEvents> listeners;
    void outside(float level,bool silent) { // Another program changes it.
        volume=level;mute=silent;
        listeners.each([&](auto* l){l->OnSimpleVolumeChanged(level,silent,&GUID_NULL);});
    }
    void end(){state=AudioSessionStateExpired;listeners.each([](auto* l){l->OnStateChanged(AudioSessionStateExpired);});}

    STDMETHODIMP GetState(AudioSessionState* out) override {*out=state;return S_OK;}
    STDMETHODIMP GetDisplayName(LPWSTR* out) override {return text(name,out);}
    STDMETHODIMP SetDisplayName(LPCWSTR,LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP GetIconPath(LPWSTR* out) override {return text({},out);}
    STDMETHODIMP SetIconPath(LPCWSTR,LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP GetGroupingParam(GUID* out) override {*out={};return S_OK;}
    STDMETHODIMP SetGroupingParam(LPCGUID,LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP RegisterAudioSessionNotification(IAudioSessionEvents* e) override {return listeners.add(e);}
    STDMETHODIMP UnregisterAudioSessionNotification(IAudioSessionEvents* e) override {return listeners.remove(e);}
    STDMETHODIMP GetSessionIdentifier(LPWSTR* out) override {return text(identifier,out);}
    STDMETHODIMP GetSessionInstanceIdentifier(LPWSTR* out) override {return text(instance,out);}
    STDMETHODIMP GetProcessId(DWORD* out) override {*out=pid;return S_OK;}
    STDMETHODIMP IsSystemSoundsSession() override {return system?S_OK:S_FALSE;}
    STDMETHODIMP SetDuckingPreference(BOOL) override {return E_NOTIMPL;}
    STDMETHODIMP SetMasterVolume(float level,LPCGUID context) override {
        if(locked)return E_ACCESSDENIED;
        ++sets;volume=level;
        listeners.each([&](auto* l){l->OnSimpleVolumeChanged(level,mute,context);});
        return S_OK;
    }
    STDMETHODIMP GetMasterVolume(float* out) override {if(locked)return E_ACCESSDENIED;*out=volume;return S_OK;}
    STDMETHODIMP SetMute(BOOL silent,LPCGUID context) override {
        if(locked)return E_ACCESSDENIED;
        mute=silent;
        listeners.each([&](auto* l){l->OnSimpleVolumeChanged(volume,silent,context);});
        return S_OK;
    }
    STDMETHODIMP GetMute(BOOL* out) override {if(locked)return E_ACCESSDENIED;*out=mute;return S_OK;}
};

class SessionList : public Com<IAudioSessionEnumerator> {
public:
    std::vector<ComPtr<Session>> all;
    STDMETHODIMP GetCount(int* out) override {*out=static_cast<int>(all.size());return S_OK;}
    STDMETHODIMP GetSession(int i,IAudioSessionControl** out) override {
        return all.at(static_cast<size_t>(i)).CopyTo(reinterpret_cast<IAudioSessionControl2**>(out));
    }
};

class Endpoint : public Com<IAudioEndpointVolume,IAudioSessionManager2,IAudioSessionManager> {
public:
    std::mutex mutex;
    std::wstring id,name;
    UINT form{Speakers};
    std::atomic<float> volume{.5f};
    std::atomic<BOOL> mute{};
    bool asked{}; // New sessions are reported only once the present ones were asked for, as in Windows.
    std::vector<ComPtr<Session>> sessions;
    Listeners<IAudioEndpointVolumeCallback> listeners;
    Listeners<IAudioSessionNotification> arrivals;
    void tell(const GUID& context){
        AUDIO_VOLUME_NOTIFICATION_DATA data{context,mute,volume,1,{volume}};
        listeners.each([&](auto* l){l->OnNotify(&data);});
    }
    void outside(float level,bool silent){volume=level;mute=silent;tell(GUID_NULL);}
    ComPtr<Session> play(std::wstring app,DWORD pid,std::wstring identifier,std::wstring instance,float level=1) {
        auto session=Make<Session>();
        session->name=std::move(app);session->pid=pid;session->identifier=std::move(identifier);
        session->instance=std::move(instance);session->volume=level;
        bool report{};
        {std::lock_guard lock(mutex);sessions.push_back(session);report=asked;}
        if(report)arrivals.each([&](auto* l){l->OnSessionCreated(static_cast<IAudioSessionControl2*>(session.Get()));});
        return session;
    }

    STDMETHODIMP RegisterControlChangeNotify(IAudioEndpointVolumeCallback* l) override {return listeners.add(l);}
    STDMETHODIMP UnregisterControlChangeNotify(IAudioEndpointVolumeCallback* l) override {return listeners.remove(l);}
    STDMETHODIMP GetChannelCount(UINT* out) override {*out=2;return S_OK;}
    STDMETHODIMP SetMasterVolumeLevel(float,LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP SetMasterVolumeLevelScalar(float level,LPCGUID context) override {volume=level;tell(context?*context:GUID_NULL);return S_OK;}
    STDMETHODIMP GetMasterVolumeLevel(float*) override {return E_NOTIMPL;}
    STDMETHODIMP GetMasterVolumeLevelScalar(float* out) override {*out=volume;return S_OK;}
    STDMETHODIMP SetChannelVolumeLevel(UINT,float,LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP SetChannelVolumeLevelScalar(UINT,float,LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP GetChannelVolumeLevel(UINT,float*) override {return E_NOTIMPL;}
    STDMETHODIMP GetChannelVolumeLevelScalar(UINT,float*) override {return E_NOTIMPL;}
    STDMETHODIMP SetMute(BOOL silent,LPCGUID context) override {mute=silent;tell(context?*context:GUID_NULL);return S_OK;}
    STDMETHODIMP GetMute(BOOL* out) override {*out=mute;return S_OK;}
    STDMETHODIMP GetVolumeStepInfo(UINT*,UINT*) override {return E_NOTIMPL;}
    STDMETHODIMP VolumeStepUp(LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP VolumeStepDown(LPCGUID) override {return E_NOTIMPL;}
    STDMETHODIMP QueryHardwareSupport(DWORD*) override {return E_NOTIMPL;}
    STDMETHODIMP GetVolumeRange(float*,float*,float*) override {return E_NOTIMPL;}

    STDMETHODIMP GetAudioSessionControl(LPCGUID,DWORD,IAudioSessionControl**) override {return E_NOTIMPL;}
    STDMETHODIMP GetSimpleAudioVolume(LPCGUID,DWORD,ISimpleAudioVolume**) override {return E_NOTIMPL;}
    STDMETHODIMP GetSessionEnumerator(IAudioSessionEnumerator** out) override {
        auto list=Make<SessionList>();
        {std::lock_guard lock(mutex);list->all=sessions;asked=true;}
        return list.CopyTo(out);
    }
    STDMETHODIMP RegisterSessionNotification(IAudioSessionNotification* l) override {return arrivals.add(l);}
    STDMETHODIMP UnregisterSessionNotification(IAudioSessionNotification* l) override {return arrivals.remove(l);}
    STDMETHODIMP RegisterDuckNotification(LPCWSTR,IAudioVolumeDuckNotification*) override {return E_NOTIMPL;}
    STDMETHODIMP UnregisterDuckNotification(IAudioVolumeDuckNotification*) override {return E_NOTIMPL;}
};

class Device : public Com<IMMDevice,IPropertyStore> {
public:
    ComPtr<Endpoint> endpoint;
    STDMETHODIMP Activate(REFIID type,DWORD,PROPVARIANT*,void** out) override {return endpoint->QueryInterface(type,out);}
    STDMETHODIMP OpenPropertyStore(DWORD,IPropertyStore** out) override {return QueryInterface(IID_PPV_ARGS(out));}
    STDMETHODIMP GetId(LPWSTR* out) override {return text(endpoint->id,out);}
    STDMETHODIMP GetState(DWORD* out) override {*out=DEVICE_STATE_ACTIVE;return S_OK;}
    STDMETHODIMP GetCount(DWORD* out) override {*out=0;return S_OK;}
    STDMETHODIMP GetAt(DWORD,PROPERTYKEY*) override {return E_NOTIMPL;}
    STDMETHODIMP GetValue(REFPROPERTYKEY key,PROPVARIANT* out) override {
        PropVariantInit(out);
        if(IsEqualPropertyKey(key,PKEY_Device_FriendlyName)){out->vt=VT_LPWSTR;return text(endpoint->name,&out->pwszVal);}
        if(IsEqualPropertyKey(key,dx::audioFormFactor)){out->vt=VT_UI4;out->ulVal=endpoint->form;}
        return S_OK;
    }
    STDMETHODIMP SetValue(REFPROPERTYKEY,REFPROPVARIANT) override {return E_NOTIMPL;}
    STDMETHODIMP Commit() override {return E_NOTIMPL;}
};
inline ComPtr<Device> deviceOf(ComPtr<Endpoint> endpoint){auto device=Make<Device>();device->endpoint=std::move(endpoint);return device;}

class Devices : public Com<IMMDeviceEnumerator,IMMDeviceCollection> {
public:
    std::mutex mutex;
    std::vector<ComPtr<Endpoint>> endpoints,away; // away: known to Windows, but nothing is connected.
    std::wstring usual;
    Listeners<IMMNotificationClient> listeners;
    ComPtr<Endpoint> plug(std::wstring id,std::wstring name,UINT form=Speakers){
        auto endpoint=Make<Endpoint>();
        endpoint->id=id;endpoint->name=std::move(name);endpoint->form=form;
        {
            std::lock_guard lock(mutex);
            std::erase_if(away,[&](const auto& e){return e->id==id;});
            endpoints.push_back(endpoint);
            if(usual.empty())usual=id;
        }
        listeners.each([&](auto* l){l->OnDeviceStateChanged(id.c_str(),DEVICE_STATE_ACTIVE);});
        return endpoint;
    }
    void unplug(const std::wstring& id){
        {
            std::lock_guard lock(mutex);
            for(const auto& e:endpoints)if(e->id==id)away.push_back(e);
            std::erase_if(endpoints,[&](const auto& e){return e->id==id;});
        }
        listeners.each([&](auto* l){l->OnDeviceStateChanged(id.c_str(),DEVICE_STATE_UNPLUGGED);});
    }
    void choose(const std::wstring& id,EDataFlow flow=eRender,ERole role=eMultimedia){
        {std::lock_guard lock(mutex);usual=id;}
        listeners.each([&](auto* l){l->OnDefaultDeviceChanged(flow,role,id.c_str());});
    }
    STDMETHODIMP EnumAudioEndpoints(EDataFlow,DWORD states,IMMDeviceCollection** out) override {
        auto now=Make<Devices>();
        {std::lock_guard lock(mutex);now->endpoints=states==DEVICE_STATE_UNPLUGGED?away:endpoints;}
        return now.CopyTo(out);
    }
    STDMETHODIMP GetDefaultAudioEndpoint(EDataFlow,ERole,IMMDevice** out) override {
        std::lock_guard lock(mutex);
        for(auto& e:endpoints)if(e->id==usual)return deviceOf(e).CopyTo(out);
        return E_NOTFOUND;
    }
    STDMETHODIMP GetDevice(LPCWSTR,IMMDevice**) override {return E_NOTIMPL;}
    STDMETHODIMP RegisterEndpointNotificationCallback(IMMNotificationClient* l) override {return listeners.add(l);}
    STDMETHODIMP UnregisterEndpointNotificationCallback(IMMNotificationClient* l) override {return listeners.remove(l);}
    STDMETHODIMP GetCount(UINT* out) override {*out=static_cast<UINT>(endpoints.size());return S_OK;}
    STDMETHODIMP Item(UINT i,IMMDevice** out) override {return deviceOf(endpoints.at(i)).CopyTo(out);}
};
} // namespace fake
