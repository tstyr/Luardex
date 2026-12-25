#include "plugins/plugin_package_work.h"
#include "core/background.h"
#include <objbase.h>

namespace dx {
bool PluginPackageWork::start(HWND owner,UINT message,Work work,Answer failed) {
    if(state_)return false;
    try{
        auto state=std::make_shared<State>(owner);
        worker_=std::jthread([state,message,work=std::move(work),failed=std::move(failed)](std::stop_token stop) mutable {
            const bool apartment=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
            Answer answer;
            try{answer=work(stop);}catch(...){answer=std::move(failed);}
            // What either of them holds may be files to remove: not on the thread of the windows.
            work=nullptr;
            if(stop.stop_requested())answer=nullptr;
            {
                std::lock_guard lock(state->mutex);
                state->answer=std::move(answer);
                state->answered=true;
            }
            if(apartment)CoUninitialize();
            state->target.post(message);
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
    if(state_)state_->target.disconnect();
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
