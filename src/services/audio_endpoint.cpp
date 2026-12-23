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
    if (FAILED(hr) ||
        FAILED(hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)) ||
        FAILED(hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
            reinterpret_cast<void**>(endpoint.GetAddressOf())))) return hr;
    if (setVolume && FAILED(hr = endpoint->SetMasterVolumeLevelScalar(*setVolume, nullptr))) return hr;
    if (setMute && FAILED(hr = endpoint->SetMute(*setMute, nullptr))) return hr;
    BOOL mute{};
    if (SUCCEEDED(hr = endpoint->GetMasterVolumeLevelScalar(&volume))) hr = endpoint->GetMute(&mute);
    muted = mute != FALSE;
    return hr;
}
}
