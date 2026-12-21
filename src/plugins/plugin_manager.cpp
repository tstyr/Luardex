#include "plugins/plugin_manager.h"

namespace dx {
namespace {
// Messages are read at most this often, so that a plugin that keeps talking fills its queue and is ended
// instead of keeping the worker busy.
constexpr DWORD drainMs=100;
constexpr DWORD renderMs=250; // A plugin is asked to draw at most this often.

struct Running {
    std::unique_ptr<PluginProcess> process; // Null once it has failed.
    PluginStatus status;
    bool stale{};          // Its items need to be asked for.
    ULONGLONG rendered{};  // When they last were.
    PluginLogBudget logs;
};
void fail(Running& plugin,std::wstring reason) {
    plugin.process.reset();
    plugin.status.state=PluginState::failed;
    plugin.status.error=std::move(reason);
    plugin.status.pid=0;
    plugin.status.items.clear();
    plugin.stale=false;
}
// All are asked first and share one wait, so that stopping several does not add up.
void stopTogether(std::vector<Running>& plugins,DWORD limit) {
    for(auto& plugin:plugins)if(plugin.process)plugin.process->requestStop();
    const auto deadline=GetTickCount64()+limit;
    for(auto& plugin:plugins){
        if(!plugin.process)continue;
        const auto now=GetTickCount64();
        plugin.process->waitForExit(now<deadline?static_cast<DWORD>(deadline-now):0);
    }
    plugins.clear();
}
}

PluginManager::PluginManager(fs::path root,std::function<void()> changed,PluginLimits limits,PluginLogSink logged)
    :root_(std::move(root)),limits_(limits),logged_(std::move(logged)),changed_(std::move(changed)) {
    wake_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    arrival_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(wake_&&arrival_)worker_=std::thread([this]{run();});
    else unavailable_=true;
}
PluginManager::~PluginManager() {
    quit();
    if(worker_.joinable())worker_.join();
    if(wake_)CloseHandle(wake_);
    if(arrival_)CloseHandle(arrival_);
}
void PluginManager::quit() {
    {
        std::lock_guard lock(mutex_);
        changed_=nullptr;
    }
    quit_=true;
    if(wake_)SetEvent(wake_);
}
void PluginManager::setEnabled(std::vector<std::wstring> ids) {
    {
        std::lock_guard lock(mutex_);
        if(unavailable_){ // Nothing will run them: say so instead of leaving them as starting.
            status_.clear();
            for(auto& id:ids)status_.push_back({std::move(id),PluginState::failed,L"the plugins could not be run"});
            if(changed_)changed_();
            return;
        }
        wanted_=std::move(ids);
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::retry() {
    {
        std::lock_guard lock(mutex_);
        retry_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::press(std::wstring id,std::wstring button) {
    {
        std::lock_guard lock(mutex_);
        if(unavailable_||pressed_.size()>=16)return; // Presses that pile up behind a slow plugin are dropped.
        pressed_.emplace_back(std::move(id),std::move(button));
    }
    if(wake_)SetEvent(wake_);
}
std::vector<PluginStatus> PluginManager::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

void PluginManager::run() {
    winrt::init_apartment();
    {
        std::vector<Running> plugins;
        std::vector<std::wstring> ids;
        ULONGLONG drained=0;
        bool arrived=false;

        const auto publish=[&]{
            std::vector<PluginStatus> next;
            for(const auto& plugin:plugins)next.push_back(plugin.status);
            std::lock_guard lock(mutex_);
            if(next==status_)return;
            status_=std::move(next);
            if(changed_)changed_();
        };
        const auto find=[&](const std::wstring& id){
            return std::find_if(plugins.begin(),plugins.end(),[&](const Running& p){return p.status.id==id;});
        };
        // Hands on what the plugin logged. Called before a failed one is dropped: that is when it matters.
        const auto forward=[&](Running& plugin){
            if(!plugin.process)return;
            for(auto& line:plugin.process->takeLog()){
                if(!logged_)continue;
                const auto verdict=plugin.logs.admit(GetTickCount64());
                if(verdict==PluginLogBudget::Verdict::drop)continue;
                if(verdict==PluginLogBudget::Verdict::note)line=L"(more lines within this minute are not kept)";
                for(auto& character:line)if(character<0x20||character==0x7F)character=L' ';
                logged_(plugin.status.id,line);
            }
        };
        // Brings the processes to the enabled ids. Failed ones stay failed until retry().
        const auto reconcile=[&](bool again){
            std::vector<Running> leaving,kept;
            for(auto& plugin:plugins){
                const bool wanted=std::find(ids.begin(),ids.end(),plugin.status.id)!=ids.end();
                const bool restart=again&&plugin.status.state==PluginState::failed;
                (wanted&&!restart?kept:leaving).push_back(std::move(plugin));
            }
            plugins=std::move(kept);
            stopTogether(leaving,limits_.stopMs);

            std::vector<Running> ordered;
            bool added=false;
            for(const auto& id:ids){
                if(std::any_of(ordered.begin(),ordered.end(),[&](const Running& p){return p.status.id==id;}))continue;
                if(const auto at=find(id);at!=plugins.end()){
                    ordered.push_back(std::move(*at));
                    plugins.erase(at);
                }else{
                    Running plugin;plugin.status.id=id;
                    ordered.push_back(std::move(plugin));
                    added=true;
                }
            }
            plugins=std::move(ordered);
            publish();
            if(!added)return;

            const auto found=discoverPlugins(root_);
            for(size_t at=0;at<plugins.size()&&!quit_;++at){
                auto& plugin=plugins[at];
                if(plugin.status.state!=PluginState::starting||plugin.process)continue;
                const auto manifest=std::find_if(found.begin(),found.end(),[&](const PluginManifestResult& r){
                    return r.manifest&&r.manifest->id==plugin.status.id;});
                if(at>=pluginMaxRunning)fail(plugin,L"too many plugins are turned on");
                else if(manifest==found.end())fail(plugin,L"the plugin was not found in the plugins folder");
                else if(!manifest->manifest->offers(L"topbar"))fail(plugin,L"this app requires a topbar contribution");
                else{
                    plugin.process=std::make_unique<PluginProcess>(*manifest->manifest,limits_);
                    plugin.process->signalOnArrival(arrival_);
                    if(plugin.process->start()){
                        plugin.status.state=PluginState::running;
                        plugin.status.pid=plugin.process->processId();
                        plugin.stale=true;
                    }else{
                        forward(plugin);
                        fail(plugin,plugin.process->error());
                    }
                }
                publish();
            }
        };
        const auto check=[&]{
            for(auto& plugin:plugins){
                if(!plugin.process)continue;
                if(plugin.process->takeInvalidated())plugin.stale=true; // This reads what arrived.
                forward(plugin);
                const auto error=plugin.process->error();
                if(!error.empty())fail(plugin,error);
                else if(!plugin.process->running()||!plugin.process->connected())fail(plugin,L"the plugin exited");
            }
            publish();
        };
        const auto draw=[&]{
            for(auto& plugin:plugins){
                const auto now=GetTickCount64();
                if(quit_||!plugin.process||!plugin.stale||now<plugin.rendered+renderMs)continue;
                plugin.stale=false;plugin.rendered=now;
                auto items=plugin.process->render(L"topbar"); // None, without an error: it has no top bar part.
                forward(plugin);
                const auto error=plugin.process->error();
                if(!error.empty())fail(plugin,error);
                else if(items)plugin.status.items=std::move(*items);
            }
            publish();
        };

        static_assert(2+pluginMaxRunning<=MAXIMUM_WAIT_OBJECTS);
        while(!quit_){
            // The processes too: one that exits while a child of its holds the pipe sends nothing.
            HANDLE events[2+pluginMaxRunning]{wake_,arrival_};
            DWORD timeout=INFINITE,count=2;
            const auto now=GetTickCount64();
            const auto wakeAt=[&](ULONGLONG due){
                timeout=std::min(timeout,now<due?static_cast<DWORD>(due-now):0);
            };
            if(arrived){ // Wait out the interval before reading again; only a command ends the wait early.
                wakeAt(drained+drainMs);
                count=1;
            }else for(const auto& plugin:plugins)
                if(plugin.process&&count<std::size(events))events[count++]=plugin.process->processHandle();
            for(const auto& plugin:plugins)
                if(plugin.process&&plugin.stale)wakeAt(plugin.rendered+renderMs);
            const auto result=WaitForMultipleObjects(count,events,FALSE,timeout);
            if(quit_)break;
            if(result==WAIT_FAILED){
                for(auto& plugin:plugins)fail(plugin,L"the plugins could not be watched");
                publish();
                std::lock_guard lock(mutex_);
                unavailable_=true;
                break;
            }
            if(result>WAIT_OBJECT_0&&result<WAIT_OBJECT_0+count)arrived=true;

            std::optional<std::vector<std::wstring>> wanted;
            std::vector<std::pair<std::wstring,std::wstring>> pressed;
            bool again=false;
            {
                std::lock_guard lock(mutex_);
                wanted.swap(wanted_);
                pressed.swap(pressed_);
                again=std::exchange(retry_,false);
            }
            if(wanted)ids=std::move(*wanted);
            if(wanted||again)reconcile(again);
            for(const auto& [id,button]:pressed)
                if(const auto at=find(id);at!=plugins.end()&&at->process&&!at->process->sendAction(button)){
                    const auto error=at->process->error();
                    if(!error.empty()){forward(*at);fail(*at,error);} // It no longer reads; a refusal alone changes nothing.
                }
            if(arrived&&GetTickCount64()>=drained+drainMs){
                arrived=false;
                drained=GetTickCount64();
                check();
            }
            draw();
        }
        stopTogether(plugins,limits_.stopMs);
    }
    winrt::uninit_apartment();
}
}
