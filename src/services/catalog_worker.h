#pragma once
#include <windows.h>
#include <memory>
#include <mutex>
#include <thread>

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
            worker_.detach();
            return false;
        }
        worker_.join();
        return true;
    }
    ~CatalogWorker(){finish(0);}
};
}
