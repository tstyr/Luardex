#include "services/audio_mixer.h"
#include "services/system_data.h"
#include <cstdio>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>

int wmain(int argc,wchar_t** argv) {
    if(argc!=2)return 2;
    winrt::init_apartment();
    if(std::wstring_view(argv[1])==L"--notification-event"){
        using namespace winrt::Windows::UI::Notifications::Management;
        try{
            auto listener=UserNotificationListener::Current();
            std::wprintf(L"access=%d\n",static_cast<int>(listener.GetAccessStatus()));
            auto token=listener.NotificationChanged([](auto&&,auto&&){});
            listener.NotificationChanged(token);
            std::wprintf(L"event_subscription=0x00000000\n");
            return 0;
        }catch(const winrt::hresult_error& error){
            std::wprintf(L"event_subscription=0x%08lX\n",static_cast<unsigned long>(error.code().value));
            return 1;
        }
    }
    auto matches=dx::searchFiles(argv[1]);
    dx::AudioMixer mixer;
    mixer.open(nullptr,0);
    for(int i=0;i<100&&!mixer.snapshot()->ready;++i)Sleep(20);
    const auto audio=mixer.snapshot();
    auto radio=dx::readRadioStatus();
    dx::SystemTelemetry telemetry;
    for(int i=0;i<3;++i){
        telemetry.update(true);
        if(i!=2)Sleep(1000);
    }
    std::wprintf(L"file_query_hresult=0x%08lX\nfile_matches=%zu\n",static_cast<unsigned long>(matches.status),matches.items.size());
    std::wprintf(L"audio_outputs=%zu\naudio_sessions=%zu\nbluetooth_available=%u\nwifi_available=%u\n",
        audio->devices.size(),audio->apps.size(),radio.bluetooth!=L"Windows で確認",radio.wifi!=L"Windows で確認");
    std::wprintf(L"gpu_3d=%d\nnetwork_counter_available=%u\n",telemetry.gpu,telemetry.networkAvailable);
    return FAILED(matches.status)?1:0;
}
