#include "plugins/plugin_package_work.h"
#include "core/background.h"
#include <objbase.h>
#include <exception>

namespace dx {
void PluginPackageWork::State::publish(UINT message,Answer result,std::stop_token stop) {
    std::lock_guard lock(mutex);
    if(!target)return;
    if(!stop.stop_requested())answer=std::move(result);
    answered=true;
    // A timer can take the result even if this post fails. Publish and post together so
    // neither take() nor disconnect() can leave a worker about to post to a retired HWND.
    PostMessageW(target,message,0,0);
}
void PluginPackageWork::State::disconnect() {
    std::lock_guard lock(mutex);
    target=nullptr;
}
bool PluginPackageWork::start(HWND owner,UINT message,Work work,Answer failed) {
    if(!owner||state_)return false;
    try{
        auto state=std::make_shared<State>(owner);
        worker_=std::jthread([state,message,work=std::move(work),failed=std::move(failed)](std::stop_token stop) mutable {
            const bool apartment=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
            Answer answer;
            if(!apartment)answer=std::move(failed);
            else{
                try{answer=work(stop);}catch(...){answer=std::move(failed);}
            }
            // Starting the next piece on the UI thread joins this jthread. Complete
            // potentially slow cleanup (including COM teardown) before reporting ready.
            work=nullptr;
            failed=nullptr;
            if(stop.stop_requested())answer=nullptr;
            if(apartment)CoUninitialize();
            state->publish(message,std::move(answer),stop);
        });
        state_=std::move(state);
    }catch(const std::exception&){return false;}
    return true;
}
bool PluginPackageWork::answered() const {
    if(!state_)return false;
    std::lock_guard lock(state_->mutex);
    return state_->answered;
}
PluginPackageWork::Answer PluginPackageWork::take() {
    if(!answered())return {};
    const auto state=std::move(state_);
    std::lock_guard lock(state->mutex);
    return std::move(state->answer);
}
bool PluginPackageWork::finish(DWORD milliseconds) {
    if(state_)state_->disconnect();
    state_.reset();
    if(!worker_.joinable())return true;
    worker_.request_stop();
    if(WaitForSingleObject(worker_.native_handle(),milliseconds)!=WAIT_OBJECT_0){
        abandon(worker_);
        return false;
    }
    worker_.join();
    return true;
}
}
