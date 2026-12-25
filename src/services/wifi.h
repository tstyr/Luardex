#pragma once
// The wireless networks around the computer, those it knows, and joining and leaving them. Everything that asks
// Windows runs on a worker of its own; the owner gets a message and takes the last snapshot.
#include "core/background.h"
#include "core/common.h"
#include <functional>
#include <memory>
#include <thread>

namespace dx {
struct WifiAdapter { GUID id{}; bool radioOn{true}; };
struct WifiFound {
    std::string ssid;       // As sent by the network: bytes in no promised encoding.
    std::wstring profile;   // Empty when it is not saved.
    int signal{};           // 0 to 100.
    bool secured{},connectable{};
};
struct WifiLink {
    bool connected{},connecting{};
    std::string ssid;
    std::wstring profile;
    int signal{};
};
enum class WifiNews { changed,scanned,joined,failed };
struct WifiEvent {
    WifiNews news{};
    GUID adapter{};
    std::wstring profile;
    DWORD reason{};         // Of failed: a WLAN_REASON_CODE.
};

// What the worker needs from Windows. The tests have one of their own.
class WifiSource {
public:
    virtual ~WifiSource()=default;
    // The events arrive on any thread until the source is destroyed.
    virtual DWORD open(std::function<void(const WifiEvent&)> events)=0;
    virtual DWORD adapters(std::vector<WifiAdapter>& out)=0;
    virtual DWORD networks(const GUID& adapter,std::vector<WifiFound>& out)=0;
    virtual DWORD profiles(const GUID& adapter,std::vector<std::wstring>& out)=0;
    virtual DWORD link(const GUID& adapter,WifiLink& out)=0;
    virtual DWORD scan(const GUID& adapter)=0;
    virtual DWORD connect(const GUID& adapter,const std::wstring& profile)=0;
    virtual DWORD disconnect(const GUID& adapter)=0;
    virtual std::wstring reason(DWORD code)=0;
};
std::unique_ptr<WifiSource> windowsWifi();

struct WifiNetwork {
    std::wstring key;       // The same for the same network in every snapshot.
    std::wstring name,profile;
    GUID adapter{};
    int signal{};
    bool inRange{},secured{},connected{},connecting{},connectable{};
    bool saved() const {return !profile.empty();}
};
enum class WifiState { loading,noService,noAdapter,off,ready,failed };
enum class WifiSearch { now,later }; // later: only watch what Windows knows until scan() is asked.
struct WifiSnapshot {
    WifiState state{WifiState::loading};
    DWORD error{};          // Of failed.
    bool denied{};          // Windows keeps the networks around to itself; the saved ones are known all the same.
    bool scanning{};
    bool unsearched{};      // No search has been asked of this opening: too early to tell that there is nothing.
    std::wstring failed;   // The key of the network that could not be joined or left, and why.
    std::wstring failure;
    std::vector<WifiNetwork> networks; // The joined one, those in range, saved ones first and strong before weak, then the rest.
};

class Wifi {
public:
    using Maker=std::function<std::unique_ptr<WifiSource>()>;
    Wifi()=default;
    Wifi(const Wifi&)=delete;
    Wifi& operator=(const Wifi&)=delete;
    ~Wifi(){close();for(auto& worker:workers_)abandon(worker);}
    // Starts a search for networks as well, unless it is left for later. message goes to owner whenever snapshot()
    // is a new one.
    void open(HWND owner,UINT message,Maker maker=windowsWifi,WifiSearch search=WifiSearch::now);
    void close();           // Does not wait: the worker leaves by itself.
    // Closes and waits for every worker to be gone. For the end of the program, which they must not outlive. False
    // when Windows did not answer in time.
    bool finish(DWORD milliseconds);
    bool isOpen() const {return state_!=nullptr;}
    std::shared_ptr<const WifiSnapshot> snapshot() const;
    void scan();
    void connect(const std::wstring& key);    // A saved network.
    void disconnect(const std::wstring& key);
    struct State;
private:
    std::shared_ptr<State> state_;
    std::vector<std::thread> workers_; // Of every opening, until they are seen to have ended.
};
std::wstring wifiName(const std::string& ssid);
constexpr int wifiBars(int signal) {return signal>=75?3:signal>=45?2:signal>=15?1:0;}
} // namespace dx
