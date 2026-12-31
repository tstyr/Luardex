#pragma once
#include "core/common.h"
#include "services/search_logic.h"
#include <memory>
#include <optional>
#include <pdh.h>
#include <utility>

namespace dx {
struct BatteryStatus {
    int percent{-1}; // -1: no battery, or Windows does not know.
    bool plugged{},charging{}; // Plugged in without charging: full, or held at a limit.
    bool present() const {return percent>=0;}
    bool operator==(const BatteryStatus&) const=default;
};
inline BatteryStatus batteryStatus(const SYSTEM_POWER_STATUS& power) {
    if(power.BatteryFlag==255||(power.BatteryFlag&128)||power.BatteryLifePercent>100)return {};
    const bool plugged=power.ACLineStatus==1;
    return {power.BatteryLifePercent,plugged,plugged&&(power.BatteryFlag&8)};
}
BatteryStatus readBattery(); // Quick: Windows keeps the answer.
struct RadioStatus {
    std::wstring wifi=L"Windows で確認", bluetooth=L"Windows で確認";
    BatteryStatus battery; // Not read with the radios, whose slow answers would bring an old one.
    std::wstring ethernet;
    int brightness{-1};
    bool usesEthernet() const {return !ethernet.empty();}
    const wchar_t* networkName() const {return usesEthernet()?L"イーサネット":L"Wi-Fi";}
    const std::wstring& networkStatus() const {return usesEthernet()?ethernet:wifi;}
};
// One reading of the radios at a time. Asked during one, they are read once more, for what changed meanwhile.
// The owner guards it.
class ReadTurns {
public:
    bool ask() {
        if(running_){again_=true;return false;}
        return running_=true; // The caller starts the reading.
    }
    bool done() {running_=std::exchange(again_,false);return running_;} // True: the reading goes round again.
    void fail() {running_=again_=false;}
private:
    bool running_{},again_{};
};
// Values that another thread writes one after another. Of those asked for during a write only the newest is
// written next, so the last one asked for is the one that stays. The owner guards it.
class WriteTurns {
public:
    bool ask(int value) {next_=value;return !std::exchange(running_,true);} // True: the caller starts the writing.
    std::optional<int> take() { // Empty: nothing is left, and the writing ends.
        const auto value=std::exchange(next_,std::nullopt);
        running_=value.has_value();
        return value;
    }
    bool waiting() const {return next_.has_value();}
    void fail() {running_=false;next_.reset();}
private:
    bool running_{};
    std::optional<int> next_;
};
RadioStatus readRadioStatus();
// Between percent and the levels of a display, which need not be a hundred. Both round, so that a percent comes back
// as it was where there are at least as many levels, and a level does where there are fewer. least < most.
inline DWORD brightnessLevel(int percent,DWORD least,DWORD most) {
    return least+static_cast<DWORD>((static_cast<ULONGLONG>(most-least)*static_cast<unsigned>(std::clamp(percent,0,100))+50)/100);
}
inline int brightnessPercent(DWORD level,DWORD least,DWORD most) {
    const ULONGLONG range=most-least;
    return static_cast<int>(((std::clamp(level,least,most)-least)*100ull+range/2)/range);
}
// The brightness, or what was asked for once the display has taken it: with few levels the nearest one can lie at the
// percent before, and a key would then never leave it.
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
