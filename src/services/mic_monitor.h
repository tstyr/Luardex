#pragma once
// Which apps have the microphone open, and muting it. As in audio_mixer.h, a worker thread owns every COM object
// and does every call; the window reads snapshots. It waits for Windows to report changes and never asks on its own.
// The rules use the standard library only, so that tests/portable can build them.
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace dx {
struct MicApp {
    std::wstring key;  // Of the app's sessions, for toggleMute(). Holds no path.
    std::wstring name; // The file name without ".exe"; empty when Windows does not tell.
    std::wstring exe;  // The file name.
    bool muted{};
    bool operator==(const MicApp&) const=default;
};

struct MicSnapshot {
    bool ready{};        // False until the microphone was looked for the first time.
    long status{};       // HRESULT: why nothing can be read.
    bool available{};    // There is a usual microphone.
    bool defaultMuted{};
    bool mutedHere{};    // toggleMute() did that, and nobody has undone it since.
    std::vector<MicApp> activeApps; // Those that record now.
    bool operator==(const MicSnapshot&) const=default;
};

inline bool micInUse(const MicSnapshot& mic) {return !mic.activeApps.empty();}
// Whether nothing is heard: the microphone is muted, or every app that uses it is.
inline bool micMuted(const MicSnapshot& mic) {
    return mic.defaultMuted||(micInUse(mic)&&
        std::all_of(mic.activeApps.begin(),mic.activeApps.end(),[](const MicApp& app){return app.muted;}));
}
// Muted from here, it stays in sight after the call as well: otherwise the next one would begin unheard.
inline bool micShown(const MicSnapshot& mic) {return micInUse(mic)||(mic.defaultMuted&&mic.mutedHere);}
// What one press hands to toggleMute(), an empty key for the microphone itself. Where only the apps are muted,
// muting the microphone as well would be the opposite of what was asked for.
inline std::vector<std::wstring> micToggleKeys(const MicSnapshot& mic) {
    if(mic.defaultMuted||!micMuted(mic))return {std::wstring{}};
    std::vector<std::wstring> keys;
    for(const auto& app:mic.activeApps)keys.push_back(app.key);
    return keys;
}
struct MicChange {
    bool visibility{},muting{},apps{};
    explicit operator bool() const {return visibility||muting||apps;}
};
inline MicChange micChange(const MicSnapshot& before,const MicSnapshot& after) {
    return {micShown(before)!=micShown(after),micMuted(before)!=micMuted(after),
        !std::equal(before.activeApps.begin(),before.activeApps.end(),after.activeApps.begin(),after.activeApps.end(),
            [](const MicApp& a,const MicApp& b){return a.key==b.key&&a.name==b.name;})};
}
} // namespace dx

#ifdef _WIN32
#include "core/common.h"
#include <functional>
#include <mmdeviceapi.h>

namespace dx {
class MicMonitor {
public:
    // Tests put their own microphones here. Null uses those of Windows.
    using Devices=std::function<HRESULT(ComPtr<IMMDeviceEnumerator>&)>;
    MicMonitor()=default;
    MicMonitor(const MicMonitor&)=delete;
    MicMonitor& operator=(const MicMonitor&)=delete;
    ~MicMonitor(){close();}
    // Posts message to owner whenever there is a new snapshot. Never waits for the worker.
    void open(HWND owner,UINT message,Devices devices={});
    void close();
    // A driver may outlive this wait.
    bool finish(DWORD milliseconds);
    std::shared_ptr<const MicSnapshot> snapshot() const;
    // The app with that MicApp::key, or the usual microphone if it is empty. The next snapshot tells the result.
    void toggleMute(const std::wstring& sessionKey);
    struct State;
private:
    std::shared_ptr<State> state_;
    struct Running;
    std::shared_ptr<Running> running_;
};
} // namespace dx
#endif
