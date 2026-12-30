#include "services/wifi.h"
#include "core/storage.h"
#include <algorithm>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <wlanapi.h>

namespace dx {
namespace {
constexpr ULONGLONG gatherMs=120;       // Windows tells of one change in several events.
constexpr ULONGLONG scanLimitMs=8000;   // Drivers have four seconds for a search; not every one reports its end.
constexpr ULONGLONG joinLimitMs=30000;

// wlanapi.dll is missing on servers without the wireless feature, so it is not linked.
class WindowsWifi final : public WifiSource {
public:
    ~WindowsWifi() override {
        // Waits for a notification that is on its way.
        if(client_)close_(client_,nullptr);
        if(library_)FreeLibrary(library_);
    }
    DWORD open(std::function<void(const WifiEvent&)> events) override {
        library_=LoadLibraryExW(L"wlanapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!library_)return ERROR_SERVICE_DOES_NOT_EXIST;
        const auto take=[&](auto& function,const char* name){
            function=reinterpret_cast<std::remove_reference_t<decltype(function)>>(
                reinterpret_cast<void*>(GetProcAddress(library_,name)));
            return function!=nullptr;
        };
        if(!take(open_,"WlanOpenHandle")||!take(close_,"WlanCloseHandle")||!take(enum_,"WlanEnumInterfaces")||
           !take(query_,"WlanQueryInterface")||!take(networks_,"WlanGetAvailableNetworkList")||
           !take(profiles_,"WlanGetProfileList")||!take(scan_,"WlanScan")||!take(connect_,"WlanConnect")||
           !take(disconnect_,"WlanDisconnect")||!take(listen_,"WlanRegisterNotification")||
           !take(reason_,"WlanReasonCodeToString")||!take(free_,"WlanFreeMemory")){
            client_=nullptr;
            return ERROR_PROC_NOT_FOUND;
        }
        DWORD version{};
        if(const auto error=open_(2,nullptr,&version,&client_)){client_=nullptr;return error;}
        events_=std::move(events);
        return listen_(client_,WLAN_NOTIFICATION_SOURCE_ACM|WLAN_NOTIFICATION_SOURCE_MSM,TRUE,heard,this,nullptr,nullptr);
    }
    DWORD adapters(std::vector<WifiAdapter>& out) override {
        WLAN_INTERFACE_INFO_LIST* list{};
        if(const auto error=enum_(client_,nullptr,&list))return error;
        for(DWORD i=0;i<list->dwNumberOfItems;++i){
            WifiAdapter adapter;
            adapter.id=list->InterfaceInfo[i].InterfaceGuid;
            DWORD size{};void* data{};
            if(!query_(client_,&adapter.id,wlan_intf_opcode_radio_state,nullptr,&size,&data,nullptr)){
                const auto& radio=*static_cast<const WLAN_RADIO_STATE*>(data);
                if(radio.dwNumberOfPhys)adapter.radioOn=false;
                for(DWORD n=0;n<std::min<DWORD>(radio.dwNumberOfPhys,WLAN_MAX_PHY_INDEX);++n)
                    adapter.radioOn|=radio.PhyRadioState[n].dot11SoftwareRadioState==dot11_radio_state_on&&
                        radio.PhyRadioState[n].dot11HardwareRadioState==dot11_radio_state_on;
                free_(data);
            }
            out.push_back(adapter);
        }
        free_(list);
        return ERROR_SUCCESS;
    }
    DWORD networks(const GUID& adapter,std::vector<WifiFound>& out) override {
        WLAN_AVAILABLE_NETWORK_LIST* list{};
        if(const auto error=networks_(client_,&adapter,0,nullptr,&list))return error;
        for(DWORD i=0;i<list->dwNumberOfItems;++i){
            const auto& n=list->Network[i];
            out.push_back({text(n.dot11Ssid),n.dwFlags&WLAN_AVAILABLE_NETWORK_HAS_PROFILE?n.strProfileName:L"",
                static_cast<int>(n.wlanSignalQuality),n.bSecurityEnabled!=FALSE,n.bNetworkConnectable!=FALSE});
        }
        free_(list);
        return ERROR_SUCCESS;
    }
    DWORD profiles(const GUID& adapter,std::vector<std::wstring>& out) override {
        WLAN_PROFILE_INFO_LIST* list{};
        if(const auto error=profiles_(client_,&adapter,nullptr,&list))return error;
        for(DWORD i=0;i<list->dwNumberOfItems;++i)out.push_back(list->ProfileInfo[i].strProfileName);
        free_(list);
        return ERROR_SUCCESS;
    }
    DWORD link(const GUID& adapter,WifiLink& out) override {
        DWORD size{};void* data{};
        const auto error=query_(client_,&adapter,wlan_intf_opcode_current_connection,nullptr,&size,&data,nullptr);
        if(error==ERROR_INVALID_STATE)return ERROR_SUCCESS; // Not joined to any network.
        if(error)return error;
        const auto& now=*static_cast<const WLAN_CONNECTION_ATTRIBUTES*>(data);
        out.connected=now.isState==wlan_interface_state_connected;
        out.connecting=now.isState==wlan_interface_state_associating||now.isState==wlan_interface_state_authenticating||
            now.isState==wlan_interface_state_discovering;
        out.profile=now.strProfileName;
        out.ssid=text(now.wlanAssociationAttributes.dot11Ssid);
        out.signal=static_cast<int>(now.wlanAssociationAttributes.wlanSignalQuality);
        free_(data);
        return ERROR_SUCCESS;
    }
    DWORD scan(const GUID& adapter) override {return scan_(client_,&adapter,nullptr,nullptr,nullptr);}
    DWORD connect(const GUID& adapter,const std::wstring& profile) override {
        WLAN_CONNECTION_PARAMETERS how{};
        how.wlanConnectionMode=wlan_connection_mode_profile;
        how.strProfile=profile.c_str();
        how.dot11BssType=dot11_BSS_type_any;
        return connect_(client_,&adapter,&how,nullptr);
    }
    DWORD disconnect(const GUID& adapter) override {return disconnect_(client_,&adapter,nullptr);}
    std::wstring reason(DWORD code) override {
        wchar_t words[512]{};
        return reason_(code,static_cast<DWORD>(std::size(words)),words,nullptr)==ERROR_SUCCESS?words:L"";
    }
private:
    static std::string text(const DOT11_SSID& ssid) {
        return {reinterpret_cast<const char*>(ssid.ucSSID),std::min<size_t>(ssid.uSSIDLength,DOT11_SSID_MAX_LENGTH)};
    }
    static void WINAPI heard(WLAN_NOTIFICATION_DATA* data,void* context) {
        if(!data)return;
        const auto& self=*static_cast<const WindowsWifi*>(context);
        WifiEvent event{WifiNews::changed,data->InterfaceGuid};
        if(data->NotificationSource==WLAN_NOTIFICATION_SOURCE_ACM)switch(data->NotificationCode){
        case wlan_notification_acm_scan_complete:case wlan_notification_acm_scan_fail:event.news=WifiNews::scanned;break;
        case wlan_notification_acm_connection_complete:case wlan_notification_acm_connection_attempt_fail:
            if(data->pData&&data->dwDataSize>=sizeof(WLAN_CONNECTION_NOTIFICATION_DATA)){
                const auto& about=*static_cast<const WLAN_CONNECTION_NOTIFICATION_DATA*>(data->pData);
                event.profile=about.strProfileName;
                event.reason=about.wlanReasonCode;
                event.news=about.wlanReasonCode==WLAN_REASON_CODE_SUCCESS?WifiNews::joined:WifiNews::failed;
            }
            break;
        case wlan_notification_acm_background_scan_enabled:case wlan_notification_acm_background_scan_disabled:
        case wlan_notification_acm_power_setting_change:return;
        }else if(data->NotificationCode!=wlan_notification_msm_signal_quality_change&&
            data->NotificationCode!=wlan_notification_msm_radio_state_change&&
            data->NotificationCode!=wlan_notification_msm_connected&&
            data->NotificationCode!=wlan_notification_msm_disconnected)return;
        self.events_(event);
    }
    HMODULE library_{};
    HANDLE client_{};
    std::function<void(const WifiEvent&)> events_;
    decltype(&WlanOpenHandle) open_{};
    decltype(&WlanCloseHandle) close_{};
    decltype(&WlanEnumInterfaces) enum_{};
    decltype(&WlanQueryInterface) query_{};
    decltype(&WlanGetAvailableNetworkList) networks_{};
    decltype(&WlanGetProfileList) profiles_{};
    decltype(&WlanScan) scan_{};
    decltype(&WlanConnect) connect_{};
    decltype(&WlanDisconnect) disconnect_{};
    decltype(&WlanRegisterNotification) listen_{};
    decltype(&WlanReasonCodeToString) reason_{};
    decltype(&WlanFreeMemory) free_{};
};

struct Order { enum class Kind { scan,connect,disconnect } kind{}; std::wstring key; };
std::wstring guidText(const GUID& id) {
    wchar_t text[40]{};
    StringFromGUID2(id,text,static_cast<int>(std::size(text)));
    return text;
}
}

std::unique_ptr<WifiSource> windowsWifi() {return std::make_unique<WindowsWifi>();}

std::wstring wifiName(const std::string& ssid) {
    if(ssid.empty())return {};
    // Older routers send the name in the code page of their country.
    for(const auto [page,flags]:{std::pair<UINT,DWORD>{CP_UTF8,MB_ERR_INVALID_CHARS},{CP_ACP,0}}){
        const int count=MultiByteToWideChar(page,flags,ssid.data(),static_cast<int>(ssid.size()),nullptr,0);
        if(count<=0)continue;
        std::wstring name(static_cast<size_t>(count),L'\0');
        MultiByteToWideChar(page,flags,ssid.data(),static_cast<int>(ssid.size()),name.data(),count);
        // A name may hold anything; control characters would break the row.
        for(auto& letter:name)if(letter<L' ')letter=L' ';
        return name;
    }
    return {};
}

struct Wifi::State {
    std::mutex mutex;
    HWND owner{};
    UINT message{};
    bool closed{};
    std::deque<Order> orders;
    std::deque<WifiEvent> events;
    std::shared_ptr<const WifiSnapshot> shown=std::make_shared<WifiSnapshot>();
    HANDLE wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    ~State(){if(wake)CloseHandle(wake);}
    // For a worker that cannot go on: without it the page would say for ever that it is loading.
    void fail(DWORD error) {
        std::lock_guard lock(mutex);
        if(closed)return;
        auto none=std::make_shared<WifiSnapshot>();
        none->state=WifiState::failed;none->error=error;
        shown=std::move(none);
        closed=true;
        orders.clear();
        events.clear();
        if(owner)PostMessageW(owner,message,0,0);
    }
};

namespace {
class Worker {
public:
    Worker(std::shared_ptr<Wifi::State> state,const Wifi::Maker& maker,WifiSearch search):
        state_(std::move(state)),source_(maker()),search_(search){}
    void run() {
        {std::lock_guard lock(state_->mutex);if(state_->closed)return;}
        const auto error=source_->open([state=state_](const WifiEvent& event){
            {std::lock_guard lock(state->mutex);if(state->closed)return;state->events.push_back(event);}
            SetEvent(state->wake);
        });
        if(error){
            WifiSnapshot none;
            none.state=error==ERROR_SERVICE_NOT_ACTIVE||error==ERROR_SERVICE_DOES_NOT_EXIST?WifiState::noService:WifiState::failed;
            none.error=error;
            publish(std::move(none));
            return;
        }
        starting_=search_==WifiSearch::now; // Nothing found yet is not the same as nothing there: the search is only about to begin.
        read();
        if(starting_){
            startScan();
            starting_=false;
            read();
        }
        while(true){
            WaitForSingleObject(state_->wake,wait());
            std::deque<Order> orders;std::deque<WifiEvent> events;
            {
                std::lock_guard lock(state_->mutex);
                if(state_->closed)return;
                orders.swap(state_->orders);events.swap(state_->events);
            }
            for(const auto& event:events)hear(event);
            for(const auto& order:orders)obey(order);
            const auto now=GetTickCount64();
            if(scanEnd_&&now>=scanEnd_){scanEnd_=0;due_=now;}
            if(joinEnd_&&now>=joinEnd_){
                fail(joining_,L"応答がないため、接続を中止しました");
                due_=now;
            }
            if(due_&&now>=due_)read();
        }
    }
private:
    DWORD wait() const {
        ULONGLONG next=0;
        for(const auto at:{due_,scanEnd_,joinEnd_})if(at&&(!next||at<next))next=at;
        if(!next)return INFINITE;
        const auto now=GetTickCount64();
        return next>now?static_cast<DWORD>(next-now):0;
    }
    void soon() {if(!due_)due_=GetTickCount64()+gatherMs;}
    void startScan() {
        searched_=true;
        bool any=false;
        for(const auto& adapter:adapters_)if(adapter.radioOn)any|=source_->scan(adapter.id)==ERROR_SUCCESS;
        scanEnd_=any?GetTickCount64()+scanLimitMs:0;
    }
    void fail(const std::wstring& key,std::wstring why) {
        failed_=key;failure_=std::move(why);
        joining_.clear();joinEnd_=0;
    }
    void hear(const WifiEvent& event) {
        soon();
        if(event.news==WifiNews::scanned)scanEnd_=0;
        if(joining_.empty()||(event.news!=WifiNews::joined&&event.news!=WifiNews::failed)||
           event.profile!=joiningProfile_||!IsEqualGUID(event.adapter,joiningAdapter_))return;
        if(event.news==WifiNews::joined){joining_.clear();joinEnd_=0;}
        else fail(joining_,why(event.reason));
    }
    std::wstring why(DWORD code) {
        switch(code){
        case WLAN_REASON_CODE_MSMSEC_PSK_MISMATCH_SUSPECTED:case WLAN_REASON_CODE_MSMSEC_PROFILE_PSK_LENGTH:
        case WLAN_REASON_CODE_MSMSEC_PROFILE_PASSPHRASE_CHAR:return L"パスワードが違う可能性があります";
        case WLAN_REASON_CODE_NETWORK_NOT_AVAILABLE:case WLAN_REASON_CODE_NO_VISIBLE_AP:
            return L"電波が届く範囲に見つかりません";
        }
        const auto words=source_->reason(code);
        return words.empty()?L"接続できませんでした（"+errorHex(static_cast<HRESULT>(code))+L"）":words;
    }
    void obey(const Order& order) {
        failed_.clear();failure_.clear();
        leaving_=order.kind==Order::Kind::disconnect;
        if(order.kind==Order::Kind::scan){startScan();due_=GetTickCount64();return;}
        const auto network=std::find_if(networks_.begin(),networks_.end(),[&](const WifiNetwork& n){return n.key==order.key;});
        due_=GetTickCount64();
        if(network==networks_.end())return;
        if(order.kind==Order::Kind::disconnect){
            joining_.clear();joinEnd_=0;
            if(const auto error=source_->disconnect(network->adapter)){
                log(L"Wi-Fi disconnect failed "+errorHex(HRESULT_FROM_WIN32(error)));
                fail(order.key,L"切断できませんでした（"+errorHex(HRESULT_FROM_WIN32(error))+L"）");
            }
            return;
        }
        if(!network->saved())return;
        joining_=network->key;joiningProfile_=network->profile;joiningAdapter_=network->adapter;
        joinEnd_=GetTickCount64()+joinLimitMs;
        if(const auto error=source_->connect(network->adapter,network->profile)){
            log(L"Wi-Fi connect failed "+errorHex(HRESULT_FROM_WIN32(error)));
            fail(order.key,L"接続を始められませんでした（"+errorHex(HRESULT_FROM_WIN32(error))+L"）");
        }
    }
    void read() {
        due_=0;
        WifiSnapshot next;
        adapters_.clear();
        if(const auto error=source_->adapters(adapters_)){
            next.state=error==ERROR_SERVICE_NOT_ACTIVE?WifiState::noService:WifiState::failed;
            next.error=error;
            networks_.clear();
            publish(std::move(next));
            return;
        }
        next.state=adapters_.empty()?WifiState::noAdapter:WifiState::off;
        for(const auto& adapter:adapters_){
            if(!adapter.radioOn)continue;
            next.state=WifiState::ready;
            read(adapter.id,next);
        }
        std::stable_sort(next.networks.begin(),next.networks.end(),[](const WifiNetwork& a,const WifiNetwork& b){
            const auto place=[](const WifiNetwork& n){return n.connected?0:n.connecting?1:!n.inRange?4:n.saved()?2:3;};
            if(place(a)!=place(b))return place(a)<place(b);
            // By whole bars: the list must not jump whenever a signal wavers.
            const int first=wifiBars(a.signal),second=wifiBars(b.signal);
            return first!=second?first>second:CompareStringOrdinal(a.name.c_str(),-1,b.name.c_str(),-1,TRUE)==CSTR_LESS_THAN;
        });
        if(!failed_.empty()&&std::any_of(next.networks.begin(),next.networks.end(),[&](const WifiNetwork& n){
            return n.key==failed_&&n.connected==!leaving_;})){failed_.clear();failure_.clear();} // It came about after all.
        networks_=next.networks;
        next.scanning=starting_||scanEnd_!=0;
        next.unsearched=!searched_;
        next.failed=failed_;next.failure=failure_;
        publish(std::move(next));
    }
    void read(const GUID& adapter,WifiSnapshot& next) {
        const auto prefix=guidText(adapter)+L'\n';
        const size_t first=next.networks.size();
        const auto known=[&](const std::wstring& key)->WifiNetwork*{
            for(size_t i=first;i<next.networks.size();++i)if(next.networks[i].key==key)return &next.networks[i];
            return nullptr;
        };
        std::vector<WifiFound> found;
        const auto error=source_->networks(adapter,found);
        if(error==ERROR_ACCESS_DENIED)next.denied=true;
        else if(error)log(L"Wi-Fi networks unavailable "+errorHex(HRESULT_FROM_WIN32(error)));
        for(const auto& one:found){
            // A hidden network without a profile has nothing to call it by.
            auto name=wifiName(one.ssid);
            if(name.empty()&&one.profile.empty())continue;
            if(name.empty())name=one.profile;
            const auto key=prefix+name;
            // Windows lists a saved network twice, with its profile and without.
            if(auto* same=known(key)){
                if(same->profile.empty())same->profile=one.profile;
                same->signal=std::max(same->signal,one.signal);
                same->connectable|=one.connectable;
                continue;
            }
            WifiNetwork network;
            network.key=key;network.name=name;network.profile=one.profile;network.adapter=adapter;
            network.signal=one.signal;network.inRange=true;network.secured=one.secured;network.connectable=one.connectable;
            next.networks.push_back(std::move(network));
        }
        std::vector<std::wstring> profiles;
        if(const auto failed=source_->profiles(adapter,profiles))
            log(L"Wi-Fi profiles unavailable "+errorHex(HRESULT_FROM_WIN32(failed)));
        for(const auto& profile:profiles){
            if(std::any_of(next.networks.begin()+static_cast<std::ptrdiff_t>(first),next.networks.end(),
                [&](const WifiNetwork& n){return n.profile==profile;}))continue;
            WifiNetwork network;
            network.key=prefix+profile;network.name=network.profile=profile;network.adapter=adapter;
            network.connectable=next.denied; // It may well be in range then.
            if(!known(network.key))next.networks.push_back(std::move(network));
        }
        WifiLink link;
        const auto refused=source_->link(adapter,link);
        if(refused==ERROR_ACCESS_DENIED)next.denied=true;
        const auto name=wifiName(link.ssid);
        for(size_t i=first;i<next.networks.size();++i){
            auto& network=next.networks[i];
            const bool same=!link.profile.empty()?network.profile==link.profile:!name.empty()&&network.name==name;
            if(same&&(link.connected||link.connecting)){
                network.connected=link.connected;
                network.connecting=link.connecting;
                network.inRange=true;
                if(link.connected)network.signal=link.signal;
            }
            if(network.key==joining_&&!network.connected)network.connecting=true;
        }
    }
    void publish(WifiSnapshot next) {
        HWND owner{};UINT message{};
        {
            std::lock_guard lock(state_->mutex);
            if(state_->closed)return;
            state_->shown=std::make_shared<WifiSnapshot>(std::move(next));
            owner=state_->owner;message=state_->message;
        }
        if(owner)PostMessageW(owner,message,0,0);
    }
    std::shared_ptr<Wifi::State> state_;
    std::unique_ptr<WifiSource> source_;
    std::vector<WifiAdapter> adapters_;
    std::vector<WifiNetwork> networks_;
    std::wstring joining_,joiningProfile_,failed_,failure_;
    GUID joiningAdapter_{};
    bool leaving_{};        // The failure is one of leaving.
    bool starting_{},searched_{};
    const WifiSearch search_;
    ULONGLONG due_{},scanEnd_{},joinEnd_{};
};
}

void Wifi::open(HWND owner,UINT message,Maker maker,WifiSearch search) {
    close();
    auto state=std::make_shared<State>();
    if(!state->wake){log(L"Wi-Fi worker unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
    state->owner=owner;state->message=message;
    std::erase_if(workers_,[](std::thread& worker){
        if(WaitForSingleObject(worker.native_handle(),0)!=WAIT_OBJECT_0)return false;
        worker.join();
        return true;
    });
    try{workers_.emplace_back([state,maker=std::move(maker),search]{
        try{Worker(state,maker,search).run();}
        catch(...){
            log(L"Wi-Fi worker ended by an exception");
            state->fail(ERROR_UNHANDLED_EXCEPTION);
        }
    });}catch(const std::system_error&){log(L"Wi-Fi worker could not start");return;}
    state_=std::move(state);
}
void Wifi::close() {
    if(!state_)return;
    {std::lock_guard lock(state_->mutex);state_->closed=true;state_->owner=nullptr;}
    SetEvent(state_->wake);
    state_.reset();
}
bool Wifi::finish(DWORD milliseconds) {
    close();
    const auto end=GetTickCount64()+milliseconds;
    bool all=true;
    for(auto& worker:workers_){
        const auto now=GetTickCount64();
        if(WaitForSingleObject(worker.native_handle(),now<end?static_cast<DWORD>(end-now):0)==WAIT_OBJECT_0)worker.join();
        else{abandon(worker);all=false;}
    }
    workers_.clear();
    return all;
}
std::shared_ptr<const WifiSnapshot> Wifi::snapshot() const {
    if(!state_)return std::make_shared<WifiSnapshot>();
    std::lock_guard lock(state_->mutex);
    return state_->shown;
}
static void give(const std::shared_ptr<Wifi::State>& state,Order order) {
    if(!state)return;
    {std::lock_guard lock(state->mutex);state->orders.push_back(std::move(order));}
    SetEvent(state->wake);
}
void Wifi::scan() {give(state_,{Order::Kind::scan,{}});}
void Wifi::connect(const std::wstring& key) {give(state_,{Order::Kind::connect,key});}
void Wifi::disconnect(const std::wstring& key) {give(state_,{Order::Kind::disconnect,key});}
} // namespace dx
