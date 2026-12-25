#pragma once
#include "core/background.h"
#include <windows.h>
#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dx {
// Posting and disconnecting are serialized. No shell work or image processing holds this lock.
class CatalogTarget {
    std::mutex mutex_;
    HWND window_{};
public:
    explicit CatalogTarget(HWND window):window_(window){}
    bool post(UINT message) {
        std::lock_guard lock(mutex_);
        return window_&&PostMessageW(window_,message,0,0);
    }
    // For log(), which uses statics that end with the program. Once disconnect() has returned, a worker
    // that was left behind runs nothing here.
    template<class Action> void whileConnected(Action action) {
        std::lock_guard lock(mutex_);
        if(window_)action();
    }
    void disconnect() {
        std::lock_guard lock(mutex_);
        window_=nullptr;
    }
};

struct CatalogMessages {
    UINT ready,images; // The list can be read; icons have arrived.
};

// The body of the catalog worker. Image loaders start before the listing, so that what is already requested,
// the Dock icons, does not wait for a listing that is slow or fails. The calling thread joins them after it,
// which makes `loaders` threads in all.
// prepare() runs alone before any of them: what they would otherwise all set up at once.
// Data: mutex, work, pending, loading, cachedOrder, images, arrived, imagesPosted, ready.
// list(stop) fills the rest of Data and may queue more images. makeLoader() makes the loader of one thread:
// load(target,stop) gives the image, and anything at all once a stop is requested.
template<class Data,class Prepare,class List,class MakeLoader,class Report>
void serveCatalog(Data& data,CatalogTarget& owner,std::stop_token stop,CatalogMessages messages,int loaders,
    Prepare prepare,List list,MakeLoader makeLoader,Report report) {
    // What a thread is reading, so that nobody else reads it too: an icon that does not answer keeps one thread.
    struct Reading {
        Data& data;
        const std::wstring& target;
        ~Reading() {
            std::lock_guard lock(data.mutex);
            std::erase(data.loading,target);
        }
    };
    // Loading one icon takes tens of milliseconds, so a few threads share the queue.
    const auto loadImages=[&data,&owner,&makeLoader,&report,stop,messages] {
        try{
            auto load=makeLoader();
            while(!stop.stop_requested()){
                std::wstring target;
                {
                    std::unique_lock lock(data.mutex);
                    if(!data.work.wait(lock,stop,[&data]{return !data.pending.empty();})||stop.stop_requested())break;
                    target=std::move(data.pending.front());
                    data.pending.pop_front();
                    if(data.images.contains(target)||
                        std::find(data.loading.begin(),data.loading.end(),target)!=data.loading.end())continue;
                    data.loading.push_back(target);
                }
                try{
                    const Reading reading{data,target}; // Ends after the lock below has been given back.
                    auto image=load(target,stop);
                    std::lock_guard lock(data.mutex);
                    if(stop.stop_requested())break;
                    if(data.images.contains(target))continue; // Another thread finished it first.
                    if(data.cachedOrder.size()>=192){
                        data.images.erase(data.cachedOrder.front());
                        data.cachedOrder.pop_front();
                    }
                    data.images.emplace(target,std::move(image));
                    data.cachedOrder.push_back(target);
                    data.arrived.push_back(target);
                    if(!data.imagesPosted)data.imagesPosted=owner.post(messages.images);
                }catch(...){
                    // Not kept, so it can be asked for again. The thread goes on with the others.
                    owner.whileConnected([&report]{report(L"Icon loading failed");});
                }
            }
        }catch(...){
            owner.whileConnected([&report]{report(L"Icon loading failed");});
        }
    };
    try{if(!stop.stop_requested())prepare();}
    catch(...){owner.whileConnected([&report]{report(L"Icon preparation failed");});}
    std::vector<std::jthread> helpers;
    for(int i=1;i<loaders&&!stop.stop_requested();++i){
        try{helpers.emplace_back(loadImages);}catch(...){break;}
    }
    // Caught here: the helpers end only with a stop request, so an exception must not leave their scope.
    try{if(!stop.stop_requested())list(stop);}
    catch(...){owner.whileConnected([&report]{report(L"App catalog loading failed");});}
    {
        std::lock_guard lock(data.mutex);
        data.ready=true;
    }
    data.work.notify_all(); // For what the listing queued.
    if(!stop.stop_requested())owner.post(messages.ready);
    loadImages();
}

// The catalog and its helpers share only their own data and a revocable destination, never the App.
template<class Data> class CatalogWorker {
    std::shared_ptr<Data> data_=std::make_shared<Data>();
    std::shared_ptr<CatalogTarget> target_;
    std::jthread worker_;
public:
    Data& data() {return *data_;}
    void start(HWND owner,void (*work)(Data&,CatalogTarget&,std::stop_token)) {
        target_=std::make_shared<CatalogTarget>(owner);
        worker_=std::jthread([data=data_,target=target_,work](std::stop_token stop){
            work(*data,*target,stop);
        });
    }
    void stop() {
        if(target_)target_->disconnect();
        worker_.request_stop();
    }
    bool finish(DWORD timeout) {
        stop();
        if(!worker_.joinable())return true;
        // In-process shell extensions need not honour cancellation. They can only release private
        // state after this point. Never terminate a thread while it may own a COM or heap lock.
        if(WaitForSingleObject(worker_.native_handle(),timeout)!=WAIT_OBJECT_0){
            abandon(worker_);
            return false;
        }
        worker_.join();
        return true;
    }
    ~CatalogWorker(){finish(0);}
};
}
