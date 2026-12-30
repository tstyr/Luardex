#include "services/audio_spectrum.h"
#include "core/background.h"
#include "core/storage.h"
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <ks.h>
#include <ksmedia.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace dx {
namespace {
constexpr DWORD sampleInterval=33;

enum class Encoding {unsupported, floating, pcm16, pcm24, pcm32};
Encoding encodingFor(const WAVEFORMATEX& format) {
    auto kind=format.wFormatTag;
    if(kind==WAVE_FORMAT_EXTENSIBLE&&format.cbSize>=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX)){
        const auto& extended=reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format);
        if(extended.SubFormat==KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)kind=WAVE_FORMAT_IEEE_FLOAT;
        if(extended.SubFormat==KSDATAFORMAT_SUBTYPE_PCM)kind=WAVE_FORMAT_PCM;
    }
    if(kind==WAVE_FORMAT_IEEE_FLOAT&&format.wBitsPerSample==32)return Encoding::floating;
    if(kind==WAVE_FORMAT_PCM){
        if(format.wBitsPerSample==16)return Encoding::pcm16;
        if(format.wBitsPerSample==24)return Encoding::pcm24;
        if(format.wBitsPerSample==32)return Encoding::pcm32;
    }
    return Encoding::unsupported;
}

float readSample(const BYTE* data,Encoding encoding) {
    switch(encoding){
    case Encoding::floating:{
        float sample{};
        std::memcpy(&sample,data,sizeof(sample));
        return std::isfinite(sample)?std::clamp(sample,-1.f,1.f):0.f;
    }
    case Encoding::pcm16:{
        int16_t sample{};
        std::memcpy(&sample,data,sizeof(sample));
        return sample/32768.f;
    }
    case Encoding::pcm24:{
        int sample=data[0]|(data[1]<<8)|(data[2]<<16);
        if(sample>=0x800000)sample-=0x1000000;
        return sample/8388608.f;
    }
    case Encoding::pcm32:{
        int32_t sample{};
        std::memcpy(&sample,data,sizeof(sample));
        return sample/2147483648.f;
    }
    default:return 0.f;
    }
}

struct Capture {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> audio;
    ComPtr<IAudioEndpointVolume> volume;
    std::wstring deviceId;
    Encoding encoding{};
    unsigned rate{},stride{},channels{},bytesPerSample{};
    SpectrumAnalyzer analyzer;

    ~Capture(){close();}

    void close() {
        audio.Reset();
        volume.Reset();
        if(started)client->Stop();
        started=false;
        client.Reset();
        deviceId.clear();
        analyzer={};
    }

    bool open(IMMDevice& device,std::wstring id) {
        close();
        if(FAILED(device.Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
            reinterpret_cast<void**>(client.GetAddressOf()))))return false;
        WAVEFORMATEX* mix{};
        if(FAILED(client->GetMixFormat(&mix))){close();return false;}
        encoding=encodingFor(*mix);
        rate=mix->nSamplesPerSec;
        stride=mix->nBlockAlign;
        channels=mix->nChannels;
        bytesPerSample=mix->wBitsPerSample/8;
        const bool supported=encoding!=Encoding::unsupported&&rate&&channels&&stride>=channels*bytesPerSample;
        const auto initialized=supported?client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,
            1'000'000,0,mix,nullptr):E_INVALIDARG;
        CoTaskMemFree(mix);
        if(FAILED(initialized)||FAILED(client->GetService(IID_PPV_ARGS(&audio)))||FAILED(client->Start())){
            close();
            return false;
        }
        started=true;
        deviceId=std::move(id);
        return true;
    }

    bool waveMuted() const {
        BOOL muted{};
        float level{};
        return !volume||FAILED(volume->GetMute(&muted))||muted||
            FAILED(volume->GetMasterVolumeLevelScalar(&level))||level<=0.f;
    }

    bool read(bool& hasSamples) {
        for(;;){
            UINT32 available{};
            if(FAILED(audio->GetNextPacketSize(&available)))return false;
            if(!available)return true;
            BYTE* data{};
            UINT32 frames{};
            DWORD flags{};
            if(FAILED(audio->GetBuffer(&data,&frames,&flags,nullptr,nullptr)))return false;
            if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)analyzer={};
            if(data&&!(flags&AUDCLNT_BUFFERFLAGS_SILENT)){
                for(UINT32 frame=0;frame<frames;++frame,data+=stride){
                    float mixed{};
                    for(unsigned channel=0;channel<channels;++channel)mixed+=readSample(data+channel*bytesPerSample,encoding);
                    analyzer.add(mixed/channels);
                }
                hasSamples=true;
            }else if(frames)analyzer={};
            if(FAILED(audio->ReleaseBuffer(frames)))return false;
        }
    }

private:
    bool started{};
};
}

struct AudioSpectrum::State {
    HANDLE wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    HANDLE ended=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::atomic<bool> stop{},enabled{},wanted{};
    std::atomic<unsigned> levels{};
    std::mutex mutex;
    WaveSample wave{};
    State()=default;
    State(const State&)=delete;
    State& operator=(const State&)=delete;
    ~State() {
        if(wake)CloseHandle(wake);
        if(ended)CloseHandle(ended);
    }
    void read();
};

// One capture serves both the bars and the wave.
bool AudioSpectrum::start() {
    auto state=std::make_shared<State>();
    if(!state->wake||!state->ended){log(L"Audio spectrum could not start");return false;}
    // On its own from here: a driver that does not answer must not hold the window, not even on closing.
    if(!runInBackground(L"audio spectrum",[state]{
        state->read();
        SetEvent(state->ended);
    })){log(L"Audio spectrum could not start");return false;}
    state_=std::move(state);
    return true;
}

void AudioSpectrum::close() {
    if(!state_)return;
    state_->stop=true;
    SetEvent(state_->wake);
}

bool AudioSpectrum::finish(DWORD milliseconds) {
    if(!state_)return true;
    close();
    const bool ended=WaitForSingleObject(state_->ended,milliseconds)==WAIT_OBJECT_0;
    state_.reset();
    return ended;
}

void AudioSpectrum::setEnabled(bool enabled) {
    if(!state_&&(!enabled||!start()))return;
    if(state_->enabled.exchange(enabled)==enabled)return;
    if(!enabled)state_->levels=0;
    SetEvent(state_->wake);
}

void AudioSpectrum::setWave(bool enabled) {
    if(!state_&&(!enabled||!start()))return;
    if(state_->wanted.exchange(enabled)==enabled)return;
    if(!enabled){std::lock_guard guard(state_->mutex);state_->wave={};}
    SetEvent(state_->wake);
}

WaveSample AudioSpectrum::wave() const {
    if(!state_)return {};
    std::lock_guard guard(state_->mutex);
    return state_->wave;
}

SpectrumLevels AudioSpectrum::levels() const {
    auto packed=state_?state_->levels.load():0u;
    SpectrumLevels result{};
    for(auto& bar:result){bar=packed&15;packed>>=4;}
    return result;
}

void AudioSpectrum::State::read() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return;
    try{
        ComPtr<IMMDeviceEnumerator> devices;
        Capture capture;
        ULONGLONG nextDeviceCheck{};
        std::array<float,3> smoothed{};
        while(!stop){
            if(!enabled&&!wanted){
                capture.close();
                smoothed={};
                levels=0;
                nextDeviceCheck=0;
                WaitForSingleObject(wake,INFINITE);
                continue;
            }
            const auto now=ticks();
            if(now>=nextDeviceCheck){
                nextDeviceCheck=now+2000;
                if(!devices)CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&devices));
                ComPtr<IMMDevice> endpoint;
                LPWSTR id{};
                if(devices&&SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint))&&SUCCEEDED(endpoint->GetId(&id))){
                    if(capture.deviceId!=id)capture.open(*endpoint.Get(),id);
                    if(capture.audio&&!capture.volume)
                        endpoint->Activate(__uuidof(IAudioEndpointVolume),CLSCTX_INPROC_SERVER,nullptr,
                            reinterpret_cast<void**>(capture.volume.GetAddressOf()));
                    CoTaskMemFree(id);
                }else capture.close();
            }
            bool hasSamples=false;
            if(capture.audio&&!capture.read(hasSamples)){capture.close();hasSamples=false;}
            if(wanted){
                const bool muted=capture.waveMuted();
                const auto heard=hasSamples&&!muted?capture.analyzer.wave(capture.rate):WaveLevels{};
                std::lock_guard guard(mutex);
                if(wanted)wave={heard,muted};
            }
            if(enabled){
                const auto bands=hasSamples?capture.analyzer.bands(capture.rate):std::array<float,3>{};
                const std::array<float,3> target{.47f*bands[2],.73f*std::max(bands[0],bands[1]),
                    *std::max_element(bands.begin(),bands.end())};
                for(size_t i=0;i<target.size();++i)
                    smoothed[i]=std::lerp(smoothed[i],target[i],target[i]>smoothed[i]?.65f:.26f);
                const auto level=[&](size_t i){return static_cast<unsigned>(std::lround(15*smoothed[i]));};
                const auto middle=level(2),inner=std::min(middle,level(1)),outer=std::min(inner,level(0));
                levels=outer|(inner<<4)|(middle<<8)|(inner<<12)|(outer<<16);
            }else smoothed={};
            WaitForSingleObject(wake,sampleInterval);
        }
    }catch(...){ // Leaving the thread it would end the program. The bars and the wave rest instead.
        log(L"Audio spectrum ended by an exception");
        levels=0;
        std::lock_guard guard(mutex);
        wave={};
    }
    CoUninitialize();
}
}
