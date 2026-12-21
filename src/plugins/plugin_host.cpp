#include "plugins/plugin_host.h"
#include <chrono>

namespace dx {
using namespace winrt::Windows::Data::Json;
namespace {
constexpr size_t logLines=50,logCharacters=512,outgoingLines=64;

struct Handle {
    HANDLE value{};
    ~Handle() { close(); }
    void close() { if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value); value=nullptr; }
    HANDLE release() { const auto handle=value; value=nullptr; return handle; }
};
// A pipe whose `child` end is inheritable and whose `ours` end is not.
bool makePipe(Handle& child,Handle& ours,bool childReads) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    Handle read,write;
    if(!CreatePipe(&read.value,&write.value,&inherit,0))return false;
    auto& mine=childReads?write:read;
    if(!SetHandleInformation(mine.value,HANDLE_FLAG_INHERIT,0))return false;
    ours.value=mine.release();
    child.value=(childReads?read:write).release();
    return true;
}
struct AttributeList {
    std::vector<unsigned char> storage;
    LPPROC_THREAD_ATTRIBUTE_LIST list{};
    bool create(DWORD count) {
        SIZE_T size{};
        InitializeProcThreadAttributeList(nullptr,count,0,&size);
        storage.resize(size);
        auto candidate=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if(!InitializeProcThreadAttributeList(candidate,count,0,&size))return false;
        list=candidate;
        return true;
    }
    ~AttributeList() { if(list)DeleteProcThreadAttributeList(list); }
};
bool permitted(const PluginManifest& manifest,std::wstring_view event) {
    const auto dot=event.find(L'.');
    return dot!=std::wstring_view::npos&&dot>0&&manifest.has(L"events:"+std::wstring(event.substr(0,dot)));
}
}

PluginProcess::PluginProcess(PluginManifest manifest,PluginLimits limits)
    :manifest_(std::move(manifest)),limits_(limits) {}

bool PluginProcess::running() const {
    return process_&&WaitForSingleObject(process_,0)==WAIT_TIMEOUT;
}
std::wstring PluginProcess::error() const {
    std::lock_guard lock(mutex_);
    return error_;
}
bool PluginProcess::connected() const {
    std::lock_guard lock(mutex_);
    return process_&&!readerDone_;
}
void PluginProcess::requestStop() {
    if(job_&&running()&&send(pluginNotification(L"shutdown",JsonObject{})))asked_=true;
}
bool PluginProcess::waitForExit(DWORD ms) const {
    return !process_||WaitForSingleObject(process_,ms)==WAIT_OBJECT_0;
}
void PluginProcess::fail(std::wstring reason) {
    {
        std::lock_guard lock(mutex_);
        if(error_.empty())error_=std::move(reason);
    }
    if(job_)TerminateJobObject(job_,1);
}

bool PluginProcess::start() {
    if(std::exchange(started_,true))return false; // A stopped or refused plugin is not run again.
    Handle childInput,ourInput,childOutput,ourOutput,childError,job;
    if(!makePipe(childInput,ourInput,true)||!makePipe(childOutput,ourOutput,false)){fail(L"pipes unavailable");return false;}
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    childError.value=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&inherit,OPEN_EXISTING,0,nullptr);
    job.value=CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS|
        JOB_OBJECT_LIMIT_PROCESS_MEMORY|JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    limits.BasicLimitInformation.ActiveProcessLimit=limits_.processes;
    limits.ProcessMemoryLimit=limits_.memoryBytes;
    if(childError.value==INVALID_HANDLE_VALUE||!job.value||
        !SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof(limits))){
        fail(L"job object unavailable");return false;
    }
    // The child inherits these three handles and nothing else, and is in the job from its first instruction.
    HANDLE inherited[]{childInput.value,childOutput.value,childError.value};
    AttributeList attributes;
    if(!attributes.create(2)||
        !UpdateProcThreadAttribute(attributes.list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherited,sizeof(inherited),nullptr,nullptr)||
        !UpdateProcThreadAttribute(attributes.list,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,&job.value,sizeof(job.value),nullptr,nullptr)){
        fail(L"process attributes unavailable");return false;
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb=sizeof(startup);
    startup.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput=childInput.value;
    startup.StartupInfo.hStdOutput=childOutput.value;
    startup.StartupInfo.hStdError=childError.value;
    startup.lpAttributeList=attributes.list;
    std::wstring command=L"\""+manifest_.entry.native()+L"\"";
    PROCESS_INFORMATION child{};
    if(!CreateProcessW(manifest_.entry.c_str(),command.data(),nullptr,nullptr,TRUE,
        CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,manifest_.folder.c_str(),&startup.StartupInfo,&child)){
        fail(L"the plugin could not be started (error "+std::to_wstring(GetLastError())+L")");return false;
    }
    CloseHandle(child.hThread);
    process_=child.hProcess;
    pid_=child.dwProcessId;
    job_=job.release();
    input_=ourInput.release();
    output_=ourOutput.release();
    // Our copies of the child's ends go now, so that the pipes break when the child is gone.
    childInput.close();childOutput.close();childError.close();
    reader_=std::thread([this]{readLoop();});
    writer_=std::thread([this]{writeLoop();});

    JsonObject params;
    params.SetNamedValue(L"apiVersion",JsonValue::CreateNumberValue(pluginApiVersion));
    params.SetNamedValue(L"id",JsonValue::CreateStringValue(manifest_.id));
    const auto result=request(L"initialize",params,limits_.startMs);
    if(!result){fail(L"the plugin did not initialize");return false;}
    if(!result->HasKey(L"apiVersion")||result->GetNamedValue(L"apiVersion").ValueType()!=JsonValueType::Number||
        result->GetNamedNumber(L"apiVersion")!=pluginApiVersion){
        fail(L"the plugin speaks another API version");return false;
    }
    return true;
}

void PluginProcess::readLoop() {
    std::string buffer;
    char chunk[4096];
    for(;;){
        DWORD read{};
        if(!ReadFile(output_,chunk,sizeof(chunk),&read,nullptr)||!read)break;
        {
            std::lock_guard lock(mutex_);
            if(stopping_)break;
        }
        buffer.append(chunk,read);
        size_t start=0,end;
        bool flooded=false;
        while((end=buffer.find('\n',start))!=std::string::npos){
            std::string line=buffer.substr(start,end-start);
            start=end+1;
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            if(line.empty())continue;
            std::lock_guard lock(mutex_);
            if(incoming_.size()>=limits_.queuedLines){flooded=true;break;}
            incoming_.push_back(std::move(line));
        }
        buffer.erase(0,start);
        received_.notify_all();
        if(arrival_)SetEvent(arrival_);
        if(flooded){fail(L"the plugin sent messages faster than they were read");break;}
        if(buffer.size()>pluginLineBytes){fail(L"the plugin sent a line that is too long");break;}
    }
    {
        std::lock_guard lock(mutex_);
        readerDone_=true;
    }
    received_.notify_all();
    if(arrival_)SetEvent(arrival_);
}

// Writing blocks when a plugin stops reading, so it has a thread of its own; ending the plugin frees it.
void PluginProcess::writeLoop() {
    for(;;){
        std::string line;
        {
            std::unique_lock lock(mutex_);
            queued_.wait(lock,[this]{return stopping_||!outgoing_.empty();});
            if(outgoing_.empty())return;
            line=std::move(outgoing_.front());
            outgoing_.pop_front();
        }
        for(size_t at=0;at<line.size();){
            DWORD written{};
            if(!WriteFile(input_,line.data()+at,static_cast<DWORD>(line.size()-at),&written,nullptr)||!written)return;
            at+=written;
        }
    }
}

bool PluginProcess::send(std::string line) {
    if(!running())return false;
    bool full=false;
    {
        std::lock_guard lock(mutex_);
        if(!error_.empty()||stopping_)return false;
        if(outgoing_.size()>=outgoingLines)full=true;
        else outgoing_.push_back(std::move(line));
    }
    if(full){fail(L"the plugin stopped reading");return false;}
    queued_.notify_all();
    return true;
}

void PluginProcess::handle(const PluginMessage& message) {
    if(message.kind==PluginMessage::Kind::request){
        // Plugins cannot ask the host for anything in this API version.
        JsonObject error,reply;
        error.SetNamedValue(L"code",JsonValue::CreateNumberValue(-32601));
        error.SetNamedValue(L"message",JsonValue::CreateStringValue(L"Method not found"));
        reply.SetNamedValue(L"jsonrpc",JsonValue::CreateStringValue(L"2.0"));
        reply.SetNamedValue(L"id",JsonValue::CreateNumberValue(message.id));
        reply.SetNamedValue(L"error",error);
        send(pluginUtf8(std::wstring_view(reply.Stringify()))+"\n");
    }else if(message.kind==PluginMessage::Kind::notification){
        if(message.method==L"invalidate")invalidated_=true;
        else if(message.method==L"log"&&message.body.HasKey(L"message")&&
            message.body.GetNamedValue(L"message").ValueType()==JsonValueType::String){
            std::wstring text{message.body.GetNamedString(L"message")};
            if(text.size()>logCharacters)text.resize(logCharacters);
            if(log_.size()==logLines)log_.erase(log_.begin());
            log_.push_back(std::move(text));
        }
    }
    // A late or unknown response is ignored.
}

std::optional<JsonObject> PluginProcess::request(std::wstring_view method,const JsonObject& params,DWORD timeout) {
    nextId_=nextId_==INT_MAX?1:nextId_+1;
    const int id=nextId_;
    if(!send(pluginRequest(id,method,params))){fail(L"the plugin is not running");return std::nullopt;}
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout);
    for(;;){
        // Checked here too: the wait below does not time out while other messages keep arriving.
        if(std::chrono::steady_clock::now()>=deadline){fail(L"the plugin did not answer in time");return std::nullopt;}
        std::string line;
        {
            std::unique_lock lock(mutex_);
            if(!received_.wait_until(lock,deadline,[this]{return !incoming_.empty()||readerDone_;})){
                lock.unlock();
                fail(L"the plugin did not answer in time");
                return std::nullopt;
            }
            if(incoming_.empty()){
                lock.unlock();
                fail(L"the plugin exited");
                return std::nullopt;
            }
            line=std::move(incoming_.front());
            incoming_.pop_front();
        }
        const auto message=parsePluginMessage(line);
        if(!message){fail(L"the plugin sent an invalid message");return std::nullopt;}
        const bool ours=message->id==id&&(message->kind==PluginMessage::Kind::response||
            message->kind==PluginMessage::Kind::failure);
        if(!ours){
            if(message->kind==PluginMessage::Kind::response||message->kind==PluginMessage::Kind::failure){
                fail(L"the plugin answered with an unexpected id");return std::nullopt;
            }
            handle(*message);continue;
        }
        if(message->kind==PluginMessage::Kind::failure)return std::nullopt; // Refused; the plugin goes on.
        return message->body;
    }
}

// Reads what arrived between requests, so that notifications are seen and the queue stays short.
void PluginProcess::drain() {
    size_t waiting=0;
    {
        std::lock_guard lock(mutex_);
        waiting=incoming_.size();
    }
    for(;waiting;--waiting){ // Only what had arrived, so that a talkative plugin cannot keep the caller here.
        std::string line;
        {
            std::lock_guard lock(mutex_);
            if(incoming_.empty())return;
            line=std::move(incoming_.front());
            incoming_.pop_front();
        }
        const auto message=parsePluginMessage(line);
        if(!message){fail(L"the plugin sent an invalid message");return;}
        handle(*message);
    }
}

std::optional<std::vector<PluginItem>> PluginProcess::render(std::wstring_view target) {
    if(!manifest_.offers(target))return std::nullopt;
    JsonObject params;
    params.SetNamedValue(L"target",JsonValue::CreateStringValue(winrt::hstring(target)));
    const auto result=request(L"render",params,limits_.requestMs);
    if(!result)return std::nullopt;
    std::wstring reason;
    auto items=parsePluginItems(*result,reason);
    if(!items)fail(L"invalid render result: "+reason);
    return items;
}

bool PluginProcess::sendEvent(std::wstring_view name,const JsonObject& data) {
    if(!permitted(manifest_,name))return false;
    drain();
    JsonObject params;
    params.SetNamedValue(L"name",JsonValue::CreateStringValue(winrt::hstring(name)));
    params.SetNamedValue(L"data",data);
    return send(pluginNotification(L"event",params));
}
bool PluginProcess::sendAction(std::wstring_view buttonId) {
    drain();
    JsonObject params;
    params.SetNamedValue(L"id",JsonValue::CreateStringValue(winrt::hstring(buttonId)));
    return send(pluginNotification(L"action",params));
}
bool PluginProcess::takeInvalidated() {
    drain();
    return std::exchange(invalidated_,false);
}
std::vector<std::wstring> PluginProcess::takeLog() {
    drain();
    return std::exchange(log_,{});
}

void PluginProcess::stop() {
    if(!job_)return;
    if(!asked_&&running()&&send(pluginNotification(L"shutdown",JsonObject{})))WaitForSingleObject(process_,limits_.stopMs);
    TerminateJobObject(job_,0); // Whatever is left, including anything the plugin started.
    {
        std::lock_guard lock(mutex_);
        stopping_=true;
        outgoing_.clear();
    }
    queued_.notify_all();
    // The plugin can hand a copy of its pipe ends to a process outside the job, and then ending the job does not
    // unblock these threads. Cancel their reads and writes until they return.
    for(auto* thread:{&writer_,&reader_}){
        if(!thread->joinable())continue;
        while(WaitForSingleObject(thread->native_handle(),20)==WAIT_TIMEOUT)CancelSynchronousIo(thread->native_handle());
        thread->join();
    }
    CloseHandle(input_);CloseHandle(output_);
    WaitForSingleObject(process_,limits_.stopMs);
    CloseHandle(process_);CloseHandle(job_);
    input_=output_=process_=job_=nullptr;
}
}
