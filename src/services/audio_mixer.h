#pragma once
// The outputs of this PC and the sounds that apps play on them, for the mixer. A worker thread owns every COM
// object and does every call; the window reads snapshots and hands over what the user changed.
#include "core/common.h"
#include <functional>
#include <memory>
#include <mmdeviceapi.h>
#include <mutex>
#include <unordered_map>

namespace dx {
// PKEY_AudioEndpoint_FormFactor, which no import library holds.
inline constexpr PROPERTYKEY audioFormFactor{{0x1da5d803,0xd492,0x4edd,{0x8c,0x23,0xe0,0xc0,0xff,0xee,0x7f,0x0e}},0};
enum class AudioDeviceKind { speakers, headphones, headset, display, digital, other };

struct AudioDevice {
    std::wstring id,name;   // id: the endpoint's own, which stays the same when it is plugged in again.
    AudioDeviceKind kind{AudioDeviceKind::other};
    bool isDefault{};       // For music and video, as the master volume of the control centre uses it.
    bool adjustable{};      // Its volume could be read.
    float volume{};
    bool muted{};
};

// One app on one output. A process that opens a sound twice under the same session id is one app.
struct AudioApp {
    std::wstring device,session; // The endpoint and the session's identifier in it.
    DWORD pid{};
    std::wstring name,target;    // target: what the icon is taken from; empty when Windows does not tell.
    std::shared_ptr<const void> icon;
    float volume{};
    bool muted{},system{},adjustable{};
    std::wstring key() const {return device+L'\n'+session+L'\n'+std::to_wstring(pid);}
};

struct AudioSnapshot {
    bool ready{};              // False until the outputs were read for the first time.
    HRESULT status{S_OK};      // Why nothing can be read.
    std::vector<AudioDevice> devices;
    std::vector<AudioDevice> unplugged; // Known, but nothing is connected to them. Only their name and kind are known.
    std::vector<AudioApp> apps; // By output, in the order in which they appeared.
    std::uint64_t applied{};   // The last change of the user that these values include.
};

class AudioMixer {
public:
    struct Sources {
        // Tests put their own outputs here. Null uses those of Windows.
        std::function<HRESULT(ComPtr<IMMDeviceEnumerator>&)> devices;
        // Reads an icon on the worker thread; the owner knows the type.
        std::function<std::shared_ptr<const void>(const std::wstring&)> icon;
        bool apps{true}; // False: the outputs only.
    };
    AudioMixer()=default;
    AudioMixer(const AudioMixer&)=delete;
    AudioMixer& operator=(const AudioMixer&)=delete;
    ~AudioMixer(){close();}
    // Posts message to owner whenever there is a new snapshot. Never waits for the worker.
    void open(HWND owner,UINT message,Sources sources={});
    void close();
    // Closes and waits until everything that was read is let go, the icons too, which need GDI+. False when a
    // driver or the shell did not answer in time.
    bool finish(DWORD milliseconds);
    bool isOpen() const {return state_!=nullptr;}
    std::shared_ptr<const AudioSnapshot> snapshot() const;
    // An empty app key stands for the output itself. Returns the number that AudioSnapshot::applied reaches once
    // the change is in effect; of changes that follow each other quickly, only the last is made.
    std::uint64_t setVolume(const std::wstring& device,const std::wstring& app,float volume);
    std::uint64_t setMuted(const std::wstring& device,const std::wstring& app,bool muted);
    struct State;
private:
    std::shared_ptr<State> state_;
    struct Running;
    std::shared_ptr<Running> running_;
};
} // namespace dx
