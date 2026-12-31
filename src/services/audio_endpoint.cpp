#include "services/audio_endpoint.h"
#include "core/common.h"
#include <endpointvolume.h>
#include <mmdeviceapi.h>

namespace dx {
namespace {
HRESULT audioEnumerator(ComPtr<IMMDeviceEnumerator>& enumerator) {
    return CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enumerator));
}
}
HRESULT defaultVolume(float& volume, bool& muted, const float* setVolume, const bool* setMute) {
    ComPtr<IMMDeviceEnumerator> enumerator; ComPtr<IMMDevice> device; ComPtr<IAudioEndpointVolume> endpoint;
    HRESULT hr = audioEnumerator(enumerator);
    if (SUCCEEDED(hr)) hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device);
    if (SUCCEEDED(hr)) hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
        reinterpret_cast<void**>(endpoint.GetAddressOf()));
    if (FAILED(hr)) return hr;
    if (setVolume) {
        hr = endpoint->SetMasterVolumeLevelScalar(*setVolume, nullptr);
        if (FAILED(hr)) return hr;
    }
    if (setMute) {
        hr = endpoint->SetMute(*setMute, nullptr);
        if (FAILED(hr)) return hr;
    }
    BOOL mute{};
    hr = endpoint->GetMasterVolumeLevelScalar(&volume);
    if (SUCCEEDED(hr)) hr = endpoint->GetMute(&mute);
    muted = mute != FALSE;
    return hr;
}
}
