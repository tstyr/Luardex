#include "services/bluetooth.h"
#include "core/storage.h"
#include "core/worker_apartment.h"
#include <algorithm>
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace dx {
int bluetoothNumber(const winrt::Windows::Foundation::IInspectable& property) {
    const auto value=property?property.try_as<winrt::Windows::Foundation::IPropertyValue>():nullptr;
    if(!value)return -1;
    // Not IsNumericScalar(): Windows answers false for plain numbers too.
    try{return value.GetInt32();}catch(const winrt::hresult_error&){return -1;}
}
namespace {
namespace wf=winrt::Windows::Foundation;
namespace wb=winrt::Windows::Devices::Bluetooth;
namespace we=winrt::Windows::Devices::Enumeration;
namespace wr=winrt::Windows::Devices::Radios;
constexpr ULONGLONG gatherMs=120,searchLimitMs=30000,pairLimitMs=60000,batteryMs=60000;
constexpr wchar_t idContainer[]=L"System.Devices.Aep.ContainerId",idConnected[]=L"System.Devices.Aep.IsConnected",
    idMajor[]=L"System.Devices.Aep.Bluetooth.Cod.Major",idMinor[]=L"System.Devices.Aep.Bluetooth.Cod.Minor",
    idCategory[]=L"System.Devices.Aep.Bluetooth.Le.Appearance.Category",idPart[]=L"System.Devices.Aep.Bluetooth.Le.Appearance.Subcategory",
    idBattery[]=L"System.Devices.BatteryLife";

wf::IPropertyValue valueOf(const wf::Collections::IMapView<winrt::hstring,wf::IInspectable>& all,const wchar_t* name) {
    const auto found=all.TryLookup(name);
    return found?found.try_as<wf::IPropertyValue>():nullptr;
}
int numberOf(const wf::Collections::IMapView<winrt::hstring,wf::IInspectable>& all,const wchar_t* name) {
    return bluetoothNumber(all.TryLookup(name));
}
bool flagOf(const wf::Collections::IMapView<winrt::hstring,wf::IInspectable>& all,const wchar_t* name) {
    const auto value=valueOf(all,name);
    return value&&value.Type()==wf::PropertyType::Boolean&&value.GetBoolean();
}
std::wstring containerOf(const wf::Collections::IMapView<winrt::hstring,wf::IInspectable>& all) {
    const auto value=valueOf(all,idContainer);
    if(!value||value.Type()!=wf::PropertyType::Guid)return {};
    const auto id=value.GetGuid();
    return id==winrt::guid{}?std::wstring{}:std::wstring(winrt::to_hstring(id));
}

// Only the endpoints that Windows lists: nothing here opens a connection to a device.
class WindowsBluetooth final : public BluetoothSource {
public:
    // The handlers hold this, not the source: one may still run while the source goes.
    struct Shared {
        std::mutex mutex;
        std::function<void(const BluetoothEvent&)> events;
        std::map<std::wstring,we::DeviceInformation> known; // By endpoint.
        wf::Deferral question{nullptr};
        we::DevicePairingRequestedEventArgs asked{nullptr};
        std::atomic<unsigned> turn{}; // Raised when a pairing is given up: what it still says is not heard.
        void tell(const BluetoothEvent& event) {
            decltype(events) hear;
            {std::lock_guard lock(mutex);hear=events;}
            if(hear)hear(event);
        }
    };
    ~WindowsBluetooth() override {
        {std::lock_guard lock(shared_->mutex);shared_->events=nullptr;}
        stopPairing();
        for(auto* group:{&watchers_,&search_})for(auto& watcher:*group)stop(watcher);
        if(radio_)try{radio_.StateChanged(radioToken_);}catch(const winrt::hresult_error&){}
    }
    HRESULT open(std::function<void(const BluetoothEvent&)> events) override {
        {std::lock_guard lock(shared_->mutex);shared_->events=std::move(events);}
        return guarded([&]{
            watch(watchers_,wb::BluetoothDevice::GetDeviceSelectorFromPairingState(true),false);
            watch(watchers_,wb::BluetoothLEDevice::GetDeviceSelectorFromPairingState(true),false);
            // The adapter itself may be plugged in or out.
            const auto adapters=we::DeviceInformation::CreateWatcher(wb::BluetoothAdapter::GetDeviceSelector());
            const auto changed=[shared=shared_](auto&&...){shared->tell({});};
            adapters.Added(changed);adapters.Removed(changed);
            adapters.Updated([](auto&&...){});
            adapters.Start();
            watchers_.push_back(adapters);
        });
    }
    HRESULT radio(BluetoothRadio& out) override {
        out=BluetoothRadio::none;
        return guarded([&]{
            const auto adapter=wb::BluetoothAdapter::GetDefaultAsync().get();
            if(!adapter)return;
            const auto radio=adapter.GetRadioAsync().get();
            if(!radio)return;
            if(radio_)radio_.StateChanged(radioToken_);
            radio_=radio;
            radioToken_=radio.StateChanged([shared=shared_](auto&&...){shared->tell({});});
            out=radio.State()==wr::RadioState::On?BluetoothRadio::on:BluetoothRadio::off;
        });
    }
    HRESULT devices(std::vector<BluetoothFound>& out) override {
        std::vector<we::DeviceInformation> all;
        {std::lock_guard lock(shared_->mutex);for(const auto& [id,info]:shared_->known)all.push_back(info);}
        return guarded([&]{
            for(const auto& info:all){
                const auto about=info.Properties();
                BluetoothFound one;
                one.id=info.Id();one.name=info.Name();one.container=containerOf(about);
                one.paired=info.Pairing().IsPaired();one.pairable=info.Pairing().CanPair();
                one.connected=flagOf(about,idConnected);
                const int category=numberOf(about,idCategory);
                one.kind=category>0?bluetoothAppearance(category,numberOf(about,idPart)):bluetoothKind(numberOf(about,idMajor),numberOf(about,idMinor));
                if(one.connected&&!one.container.empty())one.battery=battery(one.container);
                out.push_back(std::move(one));
            }
        });
    }
    HRESULT search(bool on) override {
        return guarded([&]{
            for(auto& watcher:search_)stop(watcher);
            search_.clear();
            if(!on)return; // What was found stays.
            {
                // What a former search found may have gone since.
                std::lock_guard lock(shared_->mutex);
                std::erase_if(shared_->known,[](const auto& one){return !one.second.Pairing().IsPaired();});
            }
            watch(search_,wb::BluetoothDevice::GetDeviceSelectorFromPairingState(false),true);
            watch(search_,wb::BluetoothLEDevice::GetDeviceSelectorFromPairingState(false),true);
        });
    }
    HRESULT pair(const std::wstring& id) override {
        we::DeviceInformation info{nullptr};
        {
            std::lock_guard lock(shared_->mutex);
            const auto found=shared_->known.find(id);
            if(found!=shared_->known.end())info=found->second;
        }
        if(!info)return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        return guarded([&]{
            const auto custom=info.Pairing().Custom();
            const unsigned turn=nextTurn();
            const auto token=custom.PairingRequested([shared=shared_,id,turn](auto&&,const we::DevicePairingRequestedEventArgs& args){
                if(shared->turn!=turn)return;
                BluetoothEvent event{BluetoothNews::asked,id};
                switch(args.PairingKind()){
                case we::DevicePairingKinds::ConfirmOnly:args.Accept();return; // The press on the button was the yes.
                case we::DevicePairingKinds::DisplayPin:event.pin=args.Pin();args.Accept();break;
                case we::DevicePairingKinds::ConfirmPinMatch:{
                    event.pin=args.Pin();event.answer=true;
                    std::lock_guard lock(shared->mutex);
                    // Given up since the check above: a question kept now would have nobody to answer it.
                    if(!shared->events||shared->turn!=turn)return;
                    shared->question=args.GetDeferral();shared->asked=args;
                    break;
                }
                default:return;
                }
                shared->tell(event);
            });
            pairing_=custom.PairAsync(we::DevicePairingKinds::ConfirmOnly|we::DevicePairingKinds::DisplayPin|we::DevicePairingKinds::ConfirmPinMatch);
            pairing_.Completed([shared=shared_,id,custom,token,turn](const auto& work,wf::AsyncStatus status){
                BluetoothEvent event{BluetoothNews::failed,id};
                try{
                    custom.PairingRequested(token);
                    if(status==wf::AsyncStatus::Completed){
                        const auto result=work.GetResults().Status();
                        if(result==we::DevicePairingResultStatus::Paired||result==we::DevicePairingResultStatus::AlreadyPaired)event.news=BluetoothNews::paired;
                        else event.reason=words(result);
                    }else if(status==wf::AsyncStatus::Error)
                        event.reason=L"ペアリングできませんでした（"+errorHex(work.ErrorCode())+L"）";
                }catch(const winrt::hresult_error& error){event.reason=L"ペアリングできませんでした（"+errorHex(error.code())+L"）";}
                if(shared->turn==turn)shared->tell(event);
            });
        });
    }
    void answer(bool yes) override {
        wf::Deferral question{nullptr};we::DevicePairingRequestedEventArgs asked{nullptr};
        {std::lock_guard lock(shared_->mutex);std::swap(question,shared_->question);std::swap(asked,shared_->asked);}
        guarded([&]{if(asked&&yes)asked.Accept();if(question)question.Complete();}); // Without Accept it is a no.
    }
    void stopPairing() override {
        nextTurn();
        answer(false);
        guarded([&]{if(pairing_)pairing_.Cancel();});
        pairing_=nullptr;
    }
private:
    // Under the lock, so that a question is either kept before this and answered by stopPairing(), or not kept at all.
    unsigned nextTurn() {
        std::lock_guard lock(shared_->mutex);
        return ++shared_->turn;
    }
    template<class Work> static HRESULT guarded(Work&& work) {
        try{work();return S_OK;}
        catch(const winrt::hresult_error& error){return error.code();}
    }
    static std::wstring words(we::DevicePairingResultStatus status) {
        using S=we::DevicePairingResultStatus;
        switch(status){
        case S::ConnectionRejected:case S::RejectedByHandler:case S::PairingCanceled:return L"ペアリングは取り消されました";
        case S::AuthenticationTimeout:case S::NotReadyToPair:return L"機器が応答しません。機器をペアリングできる状態にしてください";
        case S::AuthenticationFailure:case S::AuthenticationNotAllowed:case S::ProtectionLevelCouldNotBeMet:return L"機器の認証に失敗しました";
        case S::TooManyConnections:return L"機器がほかの接続でいっぱいです";
        case S::AccessDenied:return L"Windows がペアリングを許可していません";
        case S::OperationAlreadyInProgress:return L"別のペアリングが進んでいます";
        // Also a device whose number has to be typed on this computer: Windows has the field for it.
        case S::RequiredHandlerNotRegistered:case S::NoSupportedProfiles:case S::HardwareFailure:default:
            return L"ここではペアリングできませんでした。Windows の設定から追加してください";
        }
    }
    static void stop(we::DeviceWatcher& watcher) {
        guarded([&]{
            const auto status=watcher.Status();
            if(status==we::DeviceWatcherStatus::Started||status==we::DeviceWatcherStatus::EnumerationCompleted)watcher.Stop();
        });
    }
    void watch(std::vector<we::DeviceWatcher>& group,const winrt::hstring& selector,bool searching) {
        const auto watcher=we::DeviceInformation::CreateWatcher(selector,
            {idContainer,idConnected,idMajor,idMinor,idCategory,idPart},we::DeviceInformationKind::AssociationEndpoint);
        const std::weak_ptr<Shared> weak=shared_;
        watcher.Added([weak](auto&&,const we::DeviceInformation& info){
            const auto shared=weak.lock();
            if(!shared)return;
            {std::lock_guard lock(shared->mutex);shared->known.insert_or_assign(std::wstring(info.Id()),info);}
            shared->tell({});
        });
        watcher.Updated([weak](auto&&,const we::DeviceInformationUpdate& update){
            const auto shared=weak.lock();
            if(!shared)return;
            {
                std::lock_guard lock(shared->mutex);
                const auto found=shared->known.find(std::wstring(update.Id()));
                if(found==shared->known.end())return;
                found->second.Update(update);
            }
            shared->tell({});
        });
        // A device paired now leaves the search for the paired ones; the order of the two is not promised.
        watcher.Removed([weak,searching](auto&&,const we::DeviceInformationUpdate& update){
            const auto shared=weak.lock();
            if(!shared)return;
            {
                std::lock_guard lock(shared->mutex);
                const auto found=shared->known.find(std::wstring(update.Id()));
                if(found==shared->known.end()||(searching&&found->second.Pairing().IsPaired()))return;
                shared->known.erase(found);
            }
            shared->tell({});
        });
        // Two watchers search; the time limit of the worker ends it when only one of them is done.
        if(searching)watcher.EnumerationCompleted([weak](auto&&...){if(const auto shared=weak.lock())shared->tell({BluetoothNews::searched});});
        watcher.Start();
        group.push_back(watcher);
    }
    static int battery(const std::wstring& container) {
        int percent=-1;
        guarded([&]{
            const auto info=we::DeviceInformation::CreateFromIdAsync(container,{idBattery},we::DeviceInformationKind::DeviceContainer).get();
            if(info)percent=numberOf(info.Properties(),idBattery);
        });
        return percent>=0&&percent<=100?percent:-1;
    }
    std::shared_ptr<Shared> shared_=std::make_shared<Shared>();
    std::vector<we::DeviceWatcher> watchers_,search_;
    wr::Radio radio_{nullptr};
    winrt::event_token radioToken_{};
    wf::IAsyncOperation<we::DevicePairingResult> pairing_{nullptr};
};

struct Order { enum class Kind { search,stopSearch,pair,yes,no,stopPairing } kind{}; std::wstring key; };
}

std::unique_ptr<BluetoothSource> windowsBluetooth() {return std::make_unique<WindowsBluetooth>();}

struct Bluetooth::State {
    std::mutex mutex;
    HWND owner{};
    UINT message{};
    bool closed{};
    std::deque<Order> orders;
    std::deque<BluetoothEvent> events;
    std::shared_ptr<const BluetoothSnapshot> shown=std::make_shared<BluetoothSnapshot>();
    HANDLE wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    ~State(){if(wake)CloseHandle(wake);}
    void publish(BluetoothSnapshot next) {
        auto snapshot=std::make_shared<BluetoothSnapshot>(std::move(next));
        std::lock_guard lock(mutex);
        if(closed)return;
        shown=std::move(snapshot);
        if(owner)PostMessageW(owner,message,0,0);
    }
    void fail(HRESULT error) {
        BluetoothSnapshot none;
        none.state=BluetoothState::failed;none.error=error;
        publish(std::move(none));
        std::lock_guard lock(mutex);
        closed=true;
        orders.clear();
        events.clear();
    }
};

namespace {
class Worker {
public:
    Worker(std::shared_ptr<Bluetooth::State> state,const Bluetooth::Maker& maker):state_(std::move(state)),source_(maker()){}
    void run() {
        {std::lock_guard lock(state_->mutex);if(state_->closed)return;}
        const auto error=source_->open([state=state_](const BluetoothEvent& event){
            {std::lock_guard lock(state->mutex);if(state->closed)return;state->events.push_back(event);}
            SetEvent(state->wake);
        });
        if(FAILED(error)){
            log(L"Bluetooth unavailable "+errorHex(error));
            state_->fail(error);
            return;
        }
        read();
        while(true){
            WaitForSingleObject(state_->wake,wait());
            std::deque<Order> orders;std::deque<BluetoothEvent> events;
            {
                std::lock_guard lock(state_->mutex);
                if(state_->closed)return;
                orders.swap(state_->orders);events.swap(state_->events);
            }
            for(const auto& event:events)hear(event);
            for(const auto& order:orders)obey(order);
            const auto now=GetTickCount64();
            if(searchEnd_&&now>=searchEnd_){endSearch();due_=now;}
            if(pairEnd_&&now>=pairEnd_){
                source_->stopPairing();
                fail(L"応答がないため、ペアリングを中止しました");
                due_=now;
            }
            if((due_&&now>=due_)||(batteryDue_&&now>=batteryDue_))read();
        }
    }
private:
    DWORD wait() const {
        ULONGLONG next=0;
        for(const auto at:{due_,searchEnd_,pairEnd_,batteryDue_})if(at&&(!next||at<next))next=at;
        if(!next)return INFINITE;
        const auto now=GetTickCount64();
        return next>now?static_cast<DWORD>(next-now):0;
    }
    // The watchers stay on after their first round, so what was found remains until the next search.
    void endSearch() {searchEnd_=0;}
    void fail(std::wstring why) {
        failed_=pairing_;failure_=std::move(why);
        endPairing();
    }
    void endPairing() {pairing_.clear();pairingId_.clear();pin_.clear();answer_=false;pairEnd_=0;}
    void hear(const BluetoothEvent& event) {
        if(!due_)due_=GetTickCount64()+gatherMs;
        if(event.news==BluetoothNews::changed)return;
        if(event.news==BluetoothNews::searched){
            if(searchEnd_){
                ++searched_;
                if(searched_>=2)endSearch();
            }
            return;
        }
        if(pairingId_.empty()||event.id!=pairingId_)return; // The end of one that was given up.
        if(event.news==BluetoothNews::asked){pin_=event.pin;answer_=event.answer;due_=GetTickCount64();}
        else if(event.news==BluetoothNews::paired)endPairing();
        else fail(event.reason.empty()?L"ペアリングは取り消されました":event.reason);
    }
    void obey(const Order& order) {
        due_=GetTickCount64();
        switch(order.kind){
        case Order::Kind::search:
            failed_.clear();failure_.clear();
            if(const auto error=source_->search(true);FAILED(error)){log(L"Bluetooth search failed "+errorHex(error));return;}
            searched_=0;looked_=true;searchEnd_=GetTickCount64()+searchLimitMs;
            return;
        case Order::Kind::stopSearch:source_->search(false);endSearch();return;
        case Order::Kind::yes:case Order::Kind::no:
            if(!answer_)return;
            answer_=false;pin_.clear();
            source_->answer(order.kind==Order::Kind::yes);
            return;
        case Order::Kind::stopPairing:
            if(pairing_.empty())return;
            source_->stopPairing();
            endPairing();
            return;
        case Order::Kind::pair:break;
        }
        if(!pairing_.empty())return; // Windows pairs one at a time.
        const auto device=std::find_if(devices_.begin(),devices_.end(),[&](const BluetoothDevice& d){return d.key==order.key;});
        if(device==devices_.end()||device->paired||!device->pairable)return;
        failed_.clear();failure_.clear();
        pairing_=device->key;pairingId_=device->id;pairEnd_=GetTickCount64()+pairLimitMs;
        if(const auto error=source_->pair(device->id);FAILED(error)){
            log(L"Bluetooth pairing failed "+errorHex(error));
            fail(L"ペアリングを始められませんでした（"+errorHex(error)+L"）");
        }
    }
    void read() {
        due_=batteryDue_=0;
        BluetoothSnapshot next;
        BluetoothRadio radio{};
        std::vector<BluetoothFound> found;
        auto error=source_->radio(radio);
        if(SUCCEEDED(error)&&radio==BluetoothRadio::on)error=source_->devices(found);
        if(FAILED(error))log(L"Bluetooth state unavailable "+errorHex(error));
        next.error=error;
        next.state=FAILED(error)?BluetoothState::failed:radio==BluetoothRadio::none?BluetoothState::noAdapter:
            radio==BluetoothRadio::off?BluetoothState::off:BluetoothState::ready;
        for(const auto& one:found){
            if(one.name.empty()&&!one.paired)continue; // Around every computer there are many that do not tell a name.
            const auto key=one.container.empty()?one.id:one.container;
            auto same=std::find_if(next.devices.begin(),next.devices.end(),[&](const BluetoothDevice& d){return d.key==key;});
            if(same==next.devices.end()){
                next.devices.push_back({key,one.id,one.name,one.kind,one.paired,one.connected,one.pairable,false,one.battery});
                continue;
            }
            // The other half of the same device.
            if(same->name.empty())same->name=one.name;
            if(same->kind==BluetoothKind::other)same->kind=one.kind;
            if(!same->pairable&&one.pairable)same->id=one.id;
            same->paired|=one.paired;same->connected|=one.connected;same->pairable|=one.pairable;
            same->battery=std::max(same->battery,one.battery);
        }
        for(auto& device:next.devices){
            if(device.name.empty())device.name=L"名前のない機器";
            device.pairing=device.key==pairing_;
        }
        std::sort(next.devices.begin(),next.devices.end(),[](const BluetoothDevice& a,const BluetoothDevice& b){
            const auto place=[](const BluetoothDevice& d){return d.paired&&d.connected?0:d.paired?1:2;};
            if(place(a)!=place(b))return place(a)<place(b);
            const int order=CompareStringOrdinal(a.name.c_str(),-1,b.name.c_str(),-1,TRUE);
            return order!=CSTR_EQUAL?order==CSTR_LESS_THAN:a.key<b.key;
        });
        if(next.state!=BluetoothState::ready){
            // Its results are not shown any more, so none is looked for either when the radio comes back.
            if(looked_)source_->search(false);
            searchEnd_=0;looked_=false;
        }
        // A battery empties without a word.
        if(std::any_of(next.devices.begin(),next.devices.end(),[](const BluetoothDevice& d){return d.connected;}))batteryDue_=GetTickCount64()+batteryMs;
        devices_=next.devices;
        next.searching=searchEnd_!=0;next.looked=looked_;
        next.pin=pin_;next.answer=answer_;next.failed=failed_;next.failure=failure_;
        state_->publish(std::move(next));
    }
    std::shared_ptr<Bluetooth::State> state_;
    std::unique_ptr<BluetoothSource> source_;
    std::vector<BluetoothDevice> devices_;
    std::wstring pairing_,pairingId_,pin_,failed_,failure_;
    bool answer_{},looked_{};
    int searched_{};
    ULONGLONG due_{},searchEnd_{},pairEnd_{},batteryDue_{};
};
}

void Bluetooth::open(HWND owner,UINT message,Maker maker) {
    close();
    auto state=std::make_shared<State>();
    state->owner=owner;state->message=message;
    state_=state;
    if(!state->wake){
        const auto error=HRESULT_FROM_WIN32(GetLastError());
        log(L"Bluetooth worker unavailable "+errorHex(error));
        state->fail(error);
        return;
    }
    std::erase_if(workers_,[](std::thread& worker){
        if(WaitForSingleObject(worker.native_handle(),0)!=WAIT_OBJECT_0)return false;
        worker.join();
        return true;
    });
    try{workers_.emplace_back([state,maker=std::move(maker)]{
        try{
            const WorkerApartment apartment;
            Worker(state,maker).run();
        }catch(const winrt::hresult_error& error){
            log(L"Bluetooth worker ended "+errorHex(error.code()));
            state->fail(error.code());
        }catch(...){
            log(L"Bluetooth worker ended by an exception");
            state->fail(E_FAIL);
        }
    });}catch(const std::system_error&){
        log(L"Bluetooth worker could not start");
        state->fail(E_FAIL);
    }
}
void Bluetooth::close() {
    if(!state_)return;
    {std::lock_guard lock(state_->mutex);state_->closed=true;state_->owner=nullptr;}
    if(state_->wake)SetEvent(state_->wake);
    state_.reset();
}
bool Bluetooth::finish(DWORD milliseconds) {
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
std::shared_ptr<const BluetoothSnapshot> Bluetooth::snapshot() const {
    if(!state_)return std::make_shared<BluetoothSnapshot>();
    std::lock_guard lock(state_->mutex);
    return state_->shown;
}
static void give(const std::shared_ptr<Bluetooth::State>& state,Order order) {
    if(!state)return;
    {std::lock_guard lock(state->mutex);if(state->closed)return;state->orders.push_back(std::move(order));}
    SetEvent(state->wake);
}
void Bluetooth::search(bool on) {give(state_,{on?Order::Kind::search:Order::Kind::stopSearch,{}});}
void Bluetooth::pair(const std::wstring& key) {give(state_,{Order::Kind::pair,key});}
void Bluetooth::answer(bool yes) {give(state_,{yes?Order::Kind::yes:Order::Kind::no,{}});}
void Bluetooth::stopPairing() {give(state_,{Order::Kind::stopPairing,{}});}
} // namespace dx
