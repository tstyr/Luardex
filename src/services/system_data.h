#pragma once
#include "core/common.h"
#include "services/search_logic.h"
#include <audioclient.h>
#include <memory>
#include <pdh.h>

namespace dx {
struct AudioStream {
    std::wstring name, path;
    ComPtr<ISimpleAudioVolume> control;
    float volume{};
    bool muted{};
};
std::vector<AudioStream> audioStreams();
struct RadioStatus {
    std::wstring wifi=L"Windows で確認", bluetooth=L"Windows で確認", battery;
    std::wstring ethernet;
    int brightness{-1};
    bool usesEthernet() const {return !ethernet.empty();}
    const wchar_t* networkName() const {return usesEthernet()?L"イーサネット":L"Wi-Fi";}
    const std::wstring& networkStatus() const {return usesEthernet()?ethernet:wifi;}
};
RadioStatus readRadioStatus();
int monitorBrightness(HMONITOR monitor, int requested = -1);
class SystemTelemetry {
public:
    ~SystemTelemetry();
    void update(bool visible);
    int gpu{-1};
    double received{},sent{};
    bool networkAvailable{};
private:
    PDH_HQUERY query_{};
    PDH_HCOUNTER engine_{};
    ULONGLONG time_{};
    struct Counter { ULONGLONG interfaceId{},read{},written{}; };
    std::vector<Counter> counters_; // The previous sample, one per adapter.
};
struct FileMatch { std::wstring name,path; };
struct FileQueryResult { std::vector<FileMatch> items; HRESULT status{}; };
FileQueryResult searchFiles(std::wstring_view text,FileSearchMode mode=FileSearchMode::substring);
}
