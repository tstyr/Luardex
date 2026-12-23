#pragma once
// Made-up Bluetooth devices behind the interface that the worker asks.
#include "services/bluetooth.h"
#include <atomic>
#include <map>
#include <mutex>

namespace bluetoothfake {
struct Room {
    std::mutex mutex;
    dx::BluetoothRadio radio{dx::BluetoothRadio::on};
    std::vector<dx::BluetoothFound> paired,around; // around: seen only by a search.
    HRESULT openError{},listError{},pairError{};
    std::wstring refuse,pin;    // refuse: pairing fails and says this. pin: pairing asks about it.
    bool answer{};              // The number is compared, not typed.
    bool silent{},holdSearch{}; // Pairing, or a search, never ends.
    std::atomic<int> searches{},stops{},pairs{},gaveUp{},yes{},sources{},reads{};
    bool searched{};
    std::wstring asking;
    std::map<const void*,std::function<void(const dx::BluetoothEvent&)>> tell;
    void change(const std::function<void(Room&)>& how,const dx::BluetoothEvent& event={}) {
        decltype(tell) told;
        {std::lock_guard lock(mutex);how(*this);told=tell;}
        for(const auto& [who,hear]:told)hear(event);
    }
    void finish(const std::wstring& id) {
        change([&](Room& r){
            for(auto i=r.around.begin();i!=r.around.end();++i)if(i->id==id){
                auto one=*i;one.paired=one.connected=true;one.pairable=false;
                r.around.erase(i);r.paired.push_back(one);
                break;
            }
        },{dx::BluetoothNews::paired,id});
    }
};

class Source final : public dx::BluetoothSource {
public:
    explicit Source(std::shared_ptr<Room> room):room_(std::move(room)){++room_->sources;}
    ~Source() override {{std::lock_guard lock(room_->mutex);room_->tell.erase(this);}--room_->sources;}
    HRESULT open(std::function<void(const dx::BluetoothEvent&)> events) override {
        std::lock_guard lock(room_->mutex);
        if(FAILED(room_->openError))return room_->openError;
        room_->tell[this]=std::move(events);
        return S_OK;
    }
    HRESULT radio(dx::BluetoothRadio& out) override {++room_->reads;std::lock_guard lock(room_->mutex);out=room_->radio;return S_OK;}
    HRESULT devices(std::vector<dx::BluetoothFound>& out) override {
        std::lock_guard lock(room_->mutex);
        if(FAILED(room_->listError))return room_->listError;
        out=room_->paired;
        if(room_->searched)out.insert(out.end(),room_->around.begin(),room_->around.end());
        return S_OK;
    }
    HRESULT search(bool on) override {
        if(!on){++room_->stops;return S_OK;}
        ++room_->searches;
        room_->change([](Room& r){r.searched=true;});
        if(!room_->holdSearch)for(int i=0;i<2;++i)room_->change([](Room&){},{dx::BluetoothNews::searched});
        return S_OK;
    }
    HRESULT pair(const std::wstring& id) override {
        ++room_->pairs;
        if(FAILED(room_->pairError))return room_->pairError;
        if(room_->silent)return S_OK;
        if(!room_->refuse.empty()){room_->change([](Room&){},{dx::BluetoothNews::failed,id,{},false,room_->refuse});return S_OK;}
        if(!room_->pin.empty()){room_->change([&](Room& r){r.asking=id;},{dx::BluetoothNews::asked,id,room_->pin,room_->answer});return S_OK;}
        room_->finish(id);
        return S_OK;
    }
    void answer(bool yes) override {if(yes){++room_->yes;room_->finish(room_->asking);}}
    void stopPairing() override {++room_->gaveUp;}
private:
    std::shared_ptr<Room> room_;
};
inline dx::Bluetooth::Maker over(std::shared_ptr<Room> room) {return [room]{return std::make_unique<Source>(room);};}
} // namespace bluetoothfake
