#pragma once
// The Bluetooth devices this computer knows, those around it while they are looked for, and pairing. Everything that
// asks Windows runs on a worker of its own; the owner gets a message and takes the last snapshot.
#include "core/background.h"
#include "core/common.h"
#include <functional>
#include <memory>
#include <thread>

namespace winrt::Windows::Foundation { struct IInspectable; }

namespace dx {
enum class BluetoothKind { other,audio,keyboard,mouse,gamepad,phone,computer,watch };
enum class BluetoothRadio { none,off,on };
struct BluetoothFound {
    std::wstring id;        // Of the endpoint: a device that speaks both kinds of Bluetooth has two.
    std::wstring container; // The same for all endpoints of one device; may be empty.
    std::wstring name;
    BluetoothKind kind{};
    bool paired{},connected{},pairable{};
    int battery{-1};        // Percent; -1 when the device does not tell.
};
enum class BluetoothNews { changed,searched,asked,paired,failed };
struct BluetoothEvent {
    BluetoothNews news{};
    std::wstring id;        // Of the device being paired.
    std::wstring pin;       // Of asked: the number to show.
    bool answer{};          // Of asked: the pairing waits for answer(), else the number is typed on the device.
    std::wstring reason;    // Of failed.
};

// What the worker needs from Windows. The tests have one of their own.
class BluetoothSource {
public:
    virtual ~BluetoothSource()=default;
    // The events arrive on any thread until the source is destroyed.
    virtual HRESULT open(std::function<void(const BluetoothEvent&)> events)=0;
    virtual HRESULT radio(BluetoothRadio& out)=0;
    virtual HRESULT devices(std::vector<BluetoothFound>& out)=0;
    virtual HRESULT search(bool on)=0;  // For devices that are not paired.
    virtual HRESULT pair(const std::wstring& id)=0;
    virtual void answer(bool yes)=0;
    virtual void stopPairing()=0;
};
std::unique_ptr<BluetoothSource> windowsBluetooth();
// A device property that is a number; -1 when it is missing or something else.
int bluetoothNumber(const winrt::Windows::Foundation::IInspectable& property);

struct BluetoothDevice {
    std::wstring key;       // The same for the same device in every snapshot.
    std::wstring id;        // The endpoint to pair.
    std::wstring name;
    BluetoothKind kind{};
    bool paired{},connected{},pairable{},pairing{};
    int battery{-1};
};
enum class BluetoothState { loading,noAdapter,off,ready,failed };
struct BluetoothSnapshot {
    BluetoothState state{BluetoothState::loading};
    HRESULT error{};        // Of failed.
    bool searching{},looked{}; // looked: a search was made since the page is open.
    std::wstring pin;       // Of the device being paired.
    bool answer{};          // It waits for a yes or no.
    std::wstring failed,failure; // The key of the device that could not be paired, and why.
    std::vector<BluetoothDevice> devices; // Connected ones, the other paired ones, those found.
};

class Bluetooth {
public:
    using Maker=std::function<std::unique_ptr<BluetoothSource>()>;
    Bluetooth()=default;
    Bluetooth(const Bluetooth&)=delete;
    Bluetooth& operator=(const Bluetooth&)=delete;
    ~Bluetooth(){close();for(auto& worker:workers_)abandon(worker);}
    // message goes to owner whenever snapshot() is a new one.
    void open(HWND owner,UINT message,Maker maker=windowsBluetooth);
    void close();           // Does not wait: the worker leaves by itself.
    // Closes and waits for every worker to be gone. For the end of the program, which they must not outlive. False
    // when Windows did not answer in time.
    bool finish(DWORD milliseconds);
    bool isOpen() const {return state_!=nullptr;}
    std::shared_ptr<const BluetoothSnapshot> snapshot() const;
    void search(bool on);
    void pair(const std::wstring& key);
    void answer(bool yes);  // To the question of the device being paired.
    void stopPairing();
    struct State;
private:
    std::shared_ptr<State> state_;
    std::vector<std::thread> workers_; // Of every opening, until they are seen to have ended.
};
// From the class of a classic device and from the appearance that a low energy one tells.
constexpr BluetoothKind bluetoothKind(int major,int minor) {
    switch(major){
    case 1:return BluetoothKind::computer;
    case 2:return BluetoothKind::phone;
    case 4:return BluetoothKind::audio;
    case 5:{
        // The upper two of the six bits are keyboard and pointer, the lower four the shape.
        const int shape=minor&15;
        if(shape==1||shape==2)return BluetoothKind::gamepad;
        return minor&16?BluetoothKind::keyboard:minor&32?BluetoothKind::mouse:BluetoothKind::other;
    }
    case 7:return BluetoothKind::watch;
    }
    return BluetoothKind::other;
}
constexpr BluetoothKind bluetoothAppearance(int category,int part) {
    switch(category){
    case 1:return BluetoothKind::phone;
    case 2:return BluetoothKind::computer;
    case 3:return BluetoothKind::watch;
    case 15:return part==1?BluetoothKind::keyboard:part==2?BluetoothKind::mouse:part==3||part==4?BluetoothKind::gamepad:BluetoothKind::other;
    case 33:case 34:case 37:return BluetoothKind::audio;
    }
    return BluetoothKind::other;
}
} // namespace dx
