#pragma once
// A made-up set of wireless networks behind the interface that the worker asks.
#include "services/wifi.h"
#include <atomic>
#include <map>
#include <mutex>
#include <stdexcept>

namespace fake {
struct Air {
    struct Network { std::string ssid; int signal; bool secured; std::wstring profile; };
    std::mutex mutex;
    std::vector<dx::WifiAdapter> adapters{{{1,2,3,{4}},true}};
    std::vector<Network> networks;
    std::vector<std::wstring> saved;
    dx::WifiLink link;
    DWORD openError{},listError{},linkError{},connectError{};
    DWORD refuse{};         // A reason: joining fails with it.
    bool silent{};          // Joining never ends.
    bool holdScan{};        // The end of a search is not told.
    bool broken{};          // Reading ends in an exception.
    std::atomic<int> scans{},connects{},disconnects{},sources{},reads{};
    std::map<const void*,std::function<void(const dx::WifiEvent&)>> tell; // By connection, as Windows keeps them.
    GUID id() const {return adapters.empty()?GUID{}:adapters[0].id;}
    void change(const std::function<void(Air&)>& how,dx::WifiNews news=dx::WifiNews::changed,DWORD reason=0,std::wstring profile={}) {
        decltype(tell) told;
        {std::lock_guard lock(mutex);how(*this);told=tell;}
        for(const auto& [who,hear]:told)hear({news,id(),profile,reason});
    }
};

class Source final : public dx::WifiSource {
public:
    explicit Source(std::shared_ptr<Air> air):air_(std::move(air)){++air_->sources;}
    ~Source() override {{std::lock_guard lock(air_->mutex);air_->tell.erase(this);}--air_->sources;}
    DWORD open(std::function<void(const dx::WifiEvent&)> events) override {
        std::lock_guard lock(air_->mutex);
        if(air_->openError)return air_->openError;
        air_->tell[this]=std::move(events);
        return 0;
    }
    DWORD adapters(std::vector<dx::WifiAdapter>& out) override {
        ++air_->reads;
        std::lock_guard lock(air_->mutex);
        if(air_->broken)throw std::runtime_error("broken");
        out=air_->adapters;
        return 0;
    }
    DWORD networks(const GUID&,std::vector<dx::WifiFound>& out) override {
        std::lock_guard lock(air_->mutex);
        if(air_->listError)return air_->listError;
        for(const auto& n:air_->networks){
            if(!n.profile.empty())out.push_back({n.ssid,n.profile,n.signal,n.secured,true});
            out.push_back({n.ssid,L"",n.signal,n.secured,true}); // As Windows does.
        }
        return 0;
    }
    DWORD profiles(const GUID&,std::vector<std::wstring>& out) override {std::lock_guard lock(air_->mutex);out=air_->saved;return 0;}
    DWORD link(const GUID&,dx::WifiLink& out) override {
        std::lock_guard lock(air_->mutex);
        if(air_->linkError)return air_->linkError;
        out=air_->link;
        return 0;
    }
    DWORD scan(const GUID&) override {
        ++air_->scans;
        if(!air_->holdScan)air_->change([](Air&){},dx::WifiNews::scanned);
        return 0;
    }
    DWORD connect(const GUID&,const std::wstring& profile) override {
        ++air_->connects;
        if(air_->connectError)return air_->connectError;
        if(air_->silent)return 0;
        if(air_->refuse){air_->change([](Air&){},dx::WifiNews::failed,air_->refuse,profile);return 0;}
        air_->change([&](Air& a){
            a.link={true,false,{},profile,70};
            for(const auto& n:a.networks)if(n.profile==profile)a.link.ssid=n.ssid;
        },dx::WifiNews::joined,0,profile);
        return 0;
    }
    DWORD disconnect(const GUID&) override {++air_->disconnects;air_->change([](Air& a){a.link={};});return 0;}
    std::wstring reason(DWORD) override {return L"理由の説明";}
private:
    std::shared_ptr<Air> air_;
};
inline dx::Wifi::Maker over(std::shared_ptr<Air> air) {return [air]{return std::make_unique<Source>(air);};}
} // namespace fake
