#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace dx {
// Reading, copying and removing the files of a package takes seconds for a large one or a slow disk. This does it
// away from the thread of the windows, one piece at a time.
class PluginPackageWork {
public:
    using Answer=std::function<void()>;                // Runs on the thread of the windows, which takes it.
    using Work=std::function<Answer(std::stop_token)>; // Runs on the worker, which has joined COM.
    PluginPackageWork()=default;
    PluginPackageWork(const PluginPackageWork&)=delete;
    PluginPackageWork& operator=(const PluginPackageWork&)=delete;
    ~PluginPackageWork(){finish(0);}
    // Sends message to owner once the answer can be taken. failed covers COM and work failures.
    // False: an earlier piece has not been taken yet, or no thread could be started.
    bool start(HWND owner,UINT message,Work work,Answer failed);
    bool busy() const {return state_!=nullptr;} // From start() until take().
    bool answered() const;
    Answer take(); // Empty while there is no answer.
    void stop(){worker_.request_stop();} // A published answer remains available to take().
    // At exit: asks the work to stop and waits. Its answer is dropped. False: it goes on, and touches nothing
    // but its own data and the files.
    bool finish(DWORD milliseconds);
private:
    struct State {
        explicit State(HWND owner):target(owner){}
        void publish(UINT message,Answer result,std::stop_token stop);
        void disconnect();
        std::mutex mutex;
        Answer answer;
        bool answered{};
        HWND target{};
    };
    std::shared_ptr<State> state_;
    std::jthread worker_;
};
}
