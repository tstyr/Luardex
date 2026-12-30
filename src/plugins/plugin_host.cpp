#include "plugins/plugin_host.h"
#include <chrono>
#include <psapi.h>
#include <system_error>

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
    if(event==L"settings.changed")return manifest.settings.has_value();
    const auto dot=event.find(L'.');
    return dot!=std::wstring_view::npos&&dot>0&&manifest.has(L"events:"+std::wstring(event.substr(0,dot)));
}
}

const char* pluginErrorName(PluginError code) {
    switch(code){
    case PluginError::none:return "ok";
    case PluginError::manifest:return "manifest";
    case PluginError::unsupported:return "unsupported";
    case PluginError::launch:return "launch";
    case PluginError::rpc:return "rpc";
    case PluginError::timeout:return "timeout";
    case PluginError::protocol:return "protocol";
    case PluginError::exited:return "exited";
    case PluginError::capacity:return "capacity";
    }
    return "unknown";
}
PluginProcess::PluginProcess(PluginManifest manifest,PluginLimits limits,std::stop_token cancel,PluginHostInfo host,
    fs::path dataFolder)
    :manifest_(std::move(manifest)),limits_(limits),cancel_(std::move(cancel)),host_(std::move(host)),
    dataFolder_(std::move(dataFolder)) {}

PluginError PluginProcess::errorCode() const {
    std::lock_guard lock(mutex_);
    return code_;
}
std::wstring PluginProcess::errorPhase() const {
    std::lock_guard lock(mutex_);
    return errorPhase_;
}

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
bool PluginProcess::requestStop() {
    {
        std::lock_guard lock(mutex_);
        if(std::exchange(asked_,true)||!error_.empty())return false;
    }
    return job_&&running()&&send(pluginNotification(L"shutdown",JsonObject{}));
}
bool PluginProcess::waitForExit(DWORD ms) const {
    return !process_||WaitForSingleObject(process_,ms)==WAIT_OBJECT_0;
}
void PluginProcess::fail(std::wstring reason,PluginError code) {
    {
        std::lock_guard lock(mutex_);
        if(error_.empty()){
            error_=std::move(reason);
            code_=code;
            errorPhase_=phase_;
        }
    }
    // The other end of the output pipe can be held outside the job. A request waiting for a
    // reply must still notice a failed write, even when terminating the job won't wake the reader.
    received_.notify_all();
    if(job_)TerminateJobObject(job_,1);
}

bool PluginProcess::start() {
    if(cancel_.stop_requested()||std::exchange(started_,true))return false; // A stopped or refused plugin is not run again.
    if(auto unmet=pluginUnmetRequirement(manifest_,host_);!unmet.empty()){
        fail(std::move(unmet),PluginError::unsupported);return false;
    }
    Handle childInput,ourInput,childOutput,ourOutput,childError,job;
    if(!makePipe(childInput,ourInput,true)||!makePipe(childOutput,ourOutput,false)){fail(L"pipes unavailable");return false;}
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    childError.value=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&inherit,OPEN_EXISTING,0,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS|
        JOB_OBJECT_LIMIT_PROCESS_MEMORY|JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    limits.BasicLimitInformation.ActiveProcessLimit=limits_.processes;
    limits.ProcessMemoryLimit=limits_.memoryBytes;
    bool restricted=false;
    const auto makeJob=[&](bool withUiLimits){
        job.close();
        job.value=CreateJobObjectW(nullptr,nullptr);
        if(!job.value||!SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof(limits)))
            return false;
        if(limits_.cpuPercent){
            JOBOBJECT_CPU_RATE_CONTROL_INFORMATION rate{};
            rate.ControlFlags=JOB_OBJECT_CPU_RATE_CONTROL_ENABLE|JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP;
            rate.CpuRate=std::min<DWORD>(limits_.cpuPercent,100)*100; // In hundredths of a percent.
            // Refused in some environments; the plugin still runs, and cpuLimited() says it is not capped.
            cpuLimited_=SetInformationJobObject(job.value,JobObjectCpuRateControlInformation,&rate,sizeof(rate))!=FALSE;
        }
        // Likewise refused in some environments; uiRestrictions() then says so.
        JOBOBJECT_BASIC_UI_RESTRICTIONS ui{pluginUiRestrictions};
        restricted=withUiLimits&&SetInformationJobObject(job.value,JobObjectBasicUIRestrictions,&ui,sizeof(ui))!=FALSE;
        return true;
    };
    if(childError.value==INVALID_HANDLE_VALUE||!makeJob(true)){fail(L"job object unavailable");return false;}
    // The child inherits these three handles and nothing else, and is in the job from its first instruction.
    HANDLE inherited[]{childInput.value,childOutput.value,childError.value};
    DWORD64 mitigations=pluginMitigationsFor(limits_.mitigations,pluginPathOnNetwork(manifest_.entry.native(),
        GetDriveTypeW(manifest_.entry.root_path().c_str()))); // Has to outlive the attribute list.
    PROCESS_INFORMATION child{};
    for(;;){
        AttributeList attributes;
        if(!attributes.create(mitigations?3:2)||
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
        std::wstring command=L"\""+manifest_.entry.native()+L"\""; // Windows may write into it.
        DWORD refused=ERROR_SUCCESS;
        if((mitigations&&!UpdateProcThreadAttribute(attributes.list,0,PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY,
                &mitigations,sizeof(mitigations),nullptr,nullptr))||
            !CreateProcessW(manifest_.entry.c_str(),command.data(),nullptr,nullptr,TRUE,
                CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,manifest_.folder.c_str(),&startup.StartupInfo,&child))
            refused=GetLastError();
        if(refused==ERROR_SUCCESS)break;
        // Jobs with UI limits cannot be nested: a host that is in such a job itself is refused, with "not
        // supported" or "access denied". The limits go first, so that the protections are not given up for them,
        // and with a new job: one that has had them stays refused.
        if(restricted&&(refused==ERROR_NOT_SUPPORTED||refused==ERROR_ACCESS_DENIED)){
            if(makeJob(false))continue;
            fail(L"job object unavailable");return false;
        }
        // A Windows that does not know a protection refuses the whole start. Only that is tried without them.
        if(mitigations&&(refused==ERROR_INVALID_PARAMETER||refused==ERROR_NOT_SUPPORTED)){
            mitigations=0;mitigationsRefused_=true;continue;
        }
        fail(L"the plugin could not be started (error "+std::to_wstring(refused)+L")");return false;
    }
    CloseHandle(child.hThread);
    process_=child.hProcess;
    pid_=child.dwProcessId;
    job_=job.release();
    input_=ourInput.release();
    output_=ourOutput.release();
    // Our copies of the child's ends go now, so that the pipes break when the child is gone.
    childInput.close();childOutput.close();childError.close();
    try{
        reader_=std::thread([this]{readLoop();});
        writer_=std::thread([this]{writeLoop();});
    }catch(const std::system_error&){
        // The child is already running, and the reader may already be blocked in ReadFile.
        fail(L"the plugin worker could not be started");
        stop();
        return false;
    }

    JsonObject params;
    params.SetNamedValue(L"apiVersion",JsonValue::CreateNumberValue(pluginApiVersion));
    params.SetNamedValue(L"id",JsonValue::CreateStringValue(manifest_.id));
    // Older SDKs read only the two above.
    params.SetNamedValue(L"hostVersion",JsonValue::CreateStringValue(host_.version));
    JsonArray features;
    for(const auto& name:host_.features)features.Append(JsonValue::CreateStringValue(name));
    params.SetNamedValue(L"features",features);
    if(!dataFolder_.empty())params.SetNamedValue(L"dataFolder",JsonValue::CreateStringValue(dataFolder_.native()));
    const auto result=request(L"initialize",params,limits_.startMs);
    if(!result)return false;
    if(!result->HasKey(L"apiVersion")||result->GetNamedValue(L"apiVersion").ValueType()!=JsonValueType::Number||
        result->GetNamedNumber(L"apiVersion")!=pluginApiVersion){
        fail(L"the plugin speaks another API version",PluginError::protocol);return false;
    }
    // For diagnostics only, so anything but a short plain string is ignored.
    if(result->HasKey(L"sdkVersion")&&result->GetNamedValue(L"sdkVersion").ValueType()==JsonValueType::String){
        const std::wstring version{result->GetNamedString(L"sdkVersion")};
        if(luardex::wire::itemText(version,32))sdkVersion_=version;
    }
    {
        std::lock_guard lock(mutex_);
        phase_=L"running";
    }
    return true;
}

void PluginProcess::readLoop() {
    std::string buffer;
    char chunk[4096];
    for(;;){
        DWORD read{};
        if(!ReadFile(output_,chunk,sizeof(chunk),&read,nullptr)||!read)break;
        // A line arrives with its terminating newline, even while render() is waiting for its own reply.
        const auto received=GetTickCount64();
        {
            std::lock_guard lock(mutex_);
            if(stopping_)break;
        }
        buffer.append(chunk,read);
        size_t start=0,end;
        bool flooded=false,oversized=false;
        while((end=buffer.find('\n',start))!=std::string::npos){
            std::string line=buffer.substr(start,end-start);
            start=end+1;
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            if(line.empty())continue;
            if(line.size()>pluginLineBytes){oversized=true;break;}
            std::lock_guard lock(mutex_);
            if(incoming_.size()>=limits_.queuedLines||line.size()>pluginIncomingBytes-incomingBytes_){flooded=true;break;}
            incomingBytes_+=line.size();
            incoming_.push_back({std::move(line),received});
        }
        buffer.erase(0,start);
        received_.notify_all();
        if(arrival_)SetEvent(arrival_);
        if(flooded){fail(L"the plugin exceeded its input queue budget",PluginError::capacity);break;}
        if(oversized||buffer.size()>pluginLineBytes+1){fail(L"the plugin sent a line that is too long",PluginError::protocol);break;}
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
            line=std::move(outgoing_.front().line);
            outgoing_.pop_front();
            outgoingBytes_-=line.size();
        }
        for(size_t at=0;at<line.size();){
            DWORD written{};
            if(!WriteFile(input_,line.data()+at,static_cast<DWORD>(line.size()-at),&written,nullptr)||!written){
                {
                    std::lock_guard lock(mutex_);
                    if(asked_||stopping_)return; // Closing the pipe during shutdown is expected.
                }
                // No more messages can reach it, even if it keeps its output open.
                fail(L"the plugin exited",PluginError::exited);
                return;
            }
            at+=written;
        }
    }
}

bool PluginProcess::send(std::string line,std::wstring permission) {
    if(!running()||line.empty()||line.size()-1>pluginLineBytes)return false;
    bool full=false;
    {
        std::lock_guard lock(mutex_);
        if(!error_.empty()||stopping_)return false;
        if(outgoing_.size()>=outgoingLines||line.size()>pluginOutgoingBytes-outgoingBytes_)full=true;
        else{
            outgoingBytes_+=line.size();
            outgoing_.push_back({std::move(line),std::move(permission)});
            ++traffic_.sent;
        }
    }
    // It has stopped reading what is sent to it, which is not answering. One that sends too much is another matter.
    if(full){fail(L"the plugin exceeded its output queue budget",PluginError::timeout);return false;}
    queued_.notify_all();
    return true;
}

void PluginProcess::handle(const PluginMessage& message,ULONGLONG received) {
    if(message.kind==PluginMessage::Kind::request){
        // Plugins cannot ask the host for anything in this API version.
        JsonObject error,reply;
        error.SetNamedValue(L"code",JsonValue::CreateNumberValue(-32601));
        error.SetNamedValue(L"message",JsonValue::CreateStringValue(L"Method not found"));
        reply.SetNamedValue(L"jsonrpc",JsonValue::CreateStringValue(L"2.0"));
        reply.SetNamedValue(L"id",JsonValue::CreateNumberValue(message.id));
        reply.SetNamedValue(L"error",error);
        send(pluginUtf8(std::wstring_view(reply.Stringify()))+"\n");
    }else if((message.kind==PluginMessage::Kind::response||message.kind==PluginMessage::Kind::failure)&&
        message.id==searchId_&&searchId_){
        searchId_=0;
        if(!onTime(received,searchDeadline_))return;
        if(message.kind==PluginMessage::Kind::failure){searchAnswer_.emplace();return;}
        std::wstring reason;
        searchAnswer_=parsePluginSearch(message.body,reason);
        if(!searchAnswer_)fail(L"invalid search results: "+reason,PluginError::protocol);
    }else if(message.kind==PluginMessage::Kind::notification){
        if(message.method==L"invalidate"){invalidated_=true;++traffic_.invalidations;}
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

std::optional<JsonObject> PluginProcess::request(std::wstring_view method,const JsonObject& params,DWORD timeout,
    bool* refused) {
    {
        std::lock_guard lock(mutex_);
        phase_=method;
    }
    const std::stop_callback wake(cancel_,[this]{
        std::lock_guard lock(mutex_);
        received_.notify_all();
    });
    if(cancel_.stop_requested())return std::nullopt;
    nextId_=nextId_>=searchIdBase-1?1:nextId_+1;
    const int id=nextId_;
    const auto asked=std::chrono::steady_clock::now();
    if(!send(pluginRequest(id,method,params))){fail(L"the plugin is not running",PluginError::exited);return std::nullopt;}
    const auto deadline=asked+std::chrono::milliseconds(timeout);
    for(;;){
        // Checked here too: the wait below does not time out while other messages keep arriving.
        if(std::chrono::steady_clock::now()>=deadline){fail(L"the plugin did not answer in time",PluginError::timeout);return std::nullopt;}
        Incoming reply;
        {
            std::unique_lock lock(mutex_);
            if(!received_.wait_until(lock,deadline,[this]{
                return !incoming_.empty()||readerDone_||!error_.empty()||cancel_.stop_requested();
            })){
                lock.unlock();
                fail(L"the plugin did not answer in time",PluginError::timeout);
                return std::nullopt;
            }
            if(cancel_.stop_requested()||!error_.empty())return std::nullopt;
            if(incoming_.empty()){
                lock.unlock();
                fail(L"the plugin exited",PluginError::exited);
                return std::nullopt;
            }
            reply=std::move(incoming_.front());
            incoming_.pop_front();
            incomingBytes_-=reply.line.size();
        }
        ++traffic_.received;
        const auto message=parsePluginMessage(reply.line);
        if(!message){fail(L"the plugin sent an invalid message",PluginError::protocol);return std::nullopt;}
        const bool ours=message->id==id&&(message->kind==PluginMessage::Kind::response||
            message->kind==PluginMessage::Kind::failure);
        if(!ours){
            // An answer to a search, on time or late, is not an answer to this request.
            if((message->kind==PluginMessage::Kind::response||message->kind==PluginMessage::Kind::failure)&&
                message->id<searchIdBase){
                fail(L"the plugin answered with an unexpected id",PluginError::protocol);return std::nullopt;
            }
            handle(*message,reply.received);continue;
        }
        // Starting up is not a response time: it is mostly Windows loading the program.
        if(method!=L"initialize")traffic_.responses.add(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-asked).count()));
        if(message->kind==PluginMessage::Kind::failure){
            if(refused){*refused=true;return std::nullopt;} // The caller can go on without this one.
            // The child controls message/data. Use only the numeric code in diagnostics.
            const auto code=static_cast<int>(message->body.GetNamedNumber(L"code"));
            fail(L"RPC request failed ("+std::to_wstring(code)+L")",PluginError::rpc);
            return std::nullopt;
        }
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
        Incoming reply;
        {
            std::lock_guard lock(mutex_);
            if(incoming_.empty())return;
            reply=std::move(incoming_.front());
            incoming_.pop_front();
            incomingBytes_-=reply.line.size();
        }
        ++traffic_.received;
        const auto message=parsePluginMessage(reply.line);
        if(!message){fail(L"the plugin sent an invalid message",PluginError::protocol);return;}
        handle(*message,reply.received);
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
    if(!items)fail(L"invalid render result: "+reason,PluginError::protocol);
    else { std::lock_guard lock(mutex_); phase_=L"running"; }
    return items;
}

void PluginProcess::withhold(std::vector<std::wstring> permissions) {
    withheld_=std::move(permissions);
    if(withheld_.empty())return;
    bool asked=false;
    {
        std::lock_guard lock(mutex_);
        std::erase_if(outgoing_,[&](const Outgoing& waiting){
            if(waiting.permission.empty()||!withheld(waiting.permission))return false;
            outgoingBytes_-=waiting.line.size();
            --traffic_.sent;
            asked|=waiting.permission==L"launcher:query";
            return true;
        });
    }
    if(asked)abandonSearch(); // The question did not go out, so no answer comes.
}
bool PluginProcess::withheld(std::wstring_view permission) const {
    return std::find(withheld_.begin(),withheld_.end(),permission)!=withheld_.end();
}
bool PluginProcess::sendEvent(std::wstring_view name,const JsonObject& data) {
    const auto permission=L"events:"+std::wstring(name.substr(0,name.find(L'.')));
    if(!permitted(manifest_,name)||withheld(permission))return false;
    drain();
    JsonObject params;
    params.SetNamedValue(L"name",JsonValue::CreateStringValue(winrt::hstring(name)));
    params.SetNamedValue(L"data",data);
    return send(pluginNotification(L"event",params),permission);
}
bool PluginProcess::sendAction(std::wstring_view buttonId) {
    drain();
    JsonObject params;
    params.SetNamedValue(L"id",JsonValue::CreateStringValue(winrt::hstring(buttonId)));
    return send(pluginNotification(L"action",params));
}
std::optional<PluginActionResult> PluginProcess::runQuickAction(std::wstring_view id) {
    if(std::none_of(manifest_.quickActions.begin(),manifest_.quickActions.end(),
        [&](const PluginQuickActionDeclaration& action){return action.id==id;}))return std::nullopt;
    drain();
    JsonObject params;
    params.SetNamedValue(L"id",JsonValue::CreateStringValue(winrt::hstring(id)));
    bool refused=false;
    const auto answer=request(L"quickAction",params,limits_.actionMs,&refused);
    if(refused)return PluginActionResult{};
    if(!answer)return std::nullopt;
    PluginActionResult result{true};
    if(answer->HasKey(L"ok")&&answer->GetNamedValue(L"ok").ValueType()==JsonValueType::Boolean)
        result.done=answer->GetNamedBoolean(L"ok");
    if(answer->HasKey(L"message")&&answer->GetNamedValue(L"message").ValueType()==JsonValueType::String){
        result.message=std::wstring(answer->GetNamedString(L"message")).substr(0,pluginActionMessageUnits);
        if(!result.message.empty()&&result.message.back()>=0xD800&&result.message.back()<0xDC00)result.message.pop_back();
        for(auto& c:result.message)if(c<32||c==127)c=L' ';
    }
    return result;
}
std::optional<ViewNode> PluginProcess::renderPanel(std::wstring_view panel) {
    if(!manifest_.offers(L"panel"))return std::nullopt;
    JsonObject params;
    params.SetNamedValue(L"target",JsonValue::CreateStringValue(L"panel"));
    params.SetNamedValue(L"panel",JsonValue::CreateStringValue(winrt::hstring(panel)));
    return renderView(params,L"panel");
}
std::optional<ViewNode> PluginProcess::renderWidget(std::wstring_view widget,const std::vector<PluginValue>& values,
    std::optional<WidgetRoom> room,std::wstring_view style) {
    const auto* declared=manifest_.widget(widget);
    if(!declared)return std::nullopt;
    JsonObject params;
    params.SetNamedValue(L"target",JsonValue::CreateStringValue(L"widget"));
    params.SetNamedValue(L"widget",JsonValue::CreateStringValue(winrt::hstring(widget)));
    if(declared->settings)params.SetNamedValue(L"settings",pluginSettingsData(*declared->settings,values));
    if(room&&std::find(host_.features.begin(),host_.features.end(),L"widget-size")!=host_.features.end()){
        JsonObject size;
        size.SetNamedValue(L"width",JsonValue::CreateNumberValue(room->width));
        size.SetNamedValue(L"height",JsonValue::CreateNumberValue(room->height));
        params.SetNamedValue(L"size",size);
    }
    if(!declared->styles.empty()&&std::find(host_.features.begin(),host_.features.end(),L"widget-style")!=host_.features.end())
        params.SetNamedValue(L"style",JsonValue::CreateStringValue(winrt::hstring(declared->styled(style))));
    return renderView(params,L"widget");
}
std::optional<ViewNode> PluginProcess::renderView(const JsonObject& params,const wchar_t* what) {
    const auto result=request(L"render",params,limits_.requestMs);
    if(!result)return std::nullopt;
    std::wstring reason;
    auto view=parsePluginView(*result,reason);
    if(!view)fail(L"invalid "+std::wstring(what)+L" view: "+reason,PluginError::protocol);
    else { std::lock_guard lock(mutex_); phase_=L"running"; }
    return view;
}
bool PluginProcess::sendPanelInput(std::wstring_view panel,const PluginPanelInput& input) {
    return manifest_.offers(L"panel")&&sendInput(L"panel",panel,input);
}
bool PluginProcess::sendWidgetInput(std::wstring_view widget,const PluginPanelInput& input) {
    return manifest_.widget(widget)&&sendInput(L"widget",widget,input);
}
bool PluginProcess::sendInput(const wchar_t* target,std::wstring_view name,const PluginPanelInput& input) {
    drain();
    JsonObject params;
    params.SetNamedValue(L"id",JsonValue::CreateStringValue(winrt::hstring(input.id)));
    params.SetNamedValue(target,JsonValue::CreateStringValue(winrt::hstring(name)));
    if(input.number)params.SetNamedValue(L"value",JsonValue::CreateNumberValue(*input.number));
    if(input.on)params.SetNamedValue(L"value",JsonValue::CreateBooleanValue(*input.on));
    if(!input.item.empty())params.SetNamedValue(L"item",JsonValue::CreateStringValue(winrt::hstring(input.item)));
    if(input.text){
        params.SetNamedValue(L"text",JsonValue::CreateStringValue(winrt::hstring(*input.text)));
        params.SetNamedValue(L"committed",JsonValue::CreateBooleanValue(input.committed));
    }
    return send(pluginNotification(L"action",params));
}
bool PluginProcess::sendPanelState(std::wstring_view panel,bool open) {
    if(!manifest_.offers(L"panel"))return false;
    drain();
    JsonObject params;
    params.SetNamedValue(L"panel",JsonValue::CreateStringValue(winrt::hstring(panel)));
    return send(pluginNotification(open?L"panel.opened":L"panel.closed",params));
}
bool PluginProcess::sendWidgetState(std::wstring_view widget,bool shown) {
    if(!manifest_.widget(widget))return false;
    drain();
    JsonObject params;
    params.SetNamedValue(L"widget",JsonValue::CreateStringValue(winrt::hstring(widget)));
    return send(pluginNotification(shown?L"widget.shown":L"widget.hidden",params));
}
bool PluginProcess::sendSearch(std::wstring_view query,uint64_t generation) {
    if(!manifest_.offers(L"search")||!manifest_.has(L"launcher:query")||withheld(L"launcher:query")||searchId_||query.empty()||
        query.size()>luardex::wire::searchQueryUnits)return false;
    drain();
    JsonObject params;
    params.SetNamedValue(L"query",JsonValue::CreateStringValue(winrt::hstring(query)));
    params.SetNamedValue(L"generation",JsonValue::CreateNumberValue(static_cast<double>(generation)));
    params.SetNamedValue(L"limit",JsonValue::CreateNumberValue(static_cast<double>(luardex::wire::searchResults)));
    nextSearchId_=nextSearchId_==INT_MAX?searchIdBase:nextSearchId_+1;
    searchAnswer_.reset();
    searchDeadline_=GetTickCount64()+limits_.requestMs;
    if(!send(pluginRequest(nextSearchId_,L"search",params),L"launcher:query"))return false;
    searchId_=nextSearchId_;
    return true;
}
std::optional<std::vector<PluginSearchResult>> PluginProcess::takeSearch() {
    drain();
    return std::exchange(searchAnswer_,std::nullopt);
}
bool PluginProcess::cancelSearch(uint64_t generation) {
    if(!manifest_.offers(L"search"))return false;
    drain();
    JsonObject params;
    params.SetNamedValue(L"generation",JsonValue::CreateNumberValue(static_cast<double>(generation)));
    return send(pluginNotification(L"search.cancel",params));
}
void PluginProcess::abandonSearch() {
    searchId_=0;
    searchAnswer_.reset();
}
bool PluginProcess::activateSearch(std::wstring_view result,uint64_t generation) {
    if(!manifest_.offers(L"search")||!luardex::wire::buttonId(result))return false;
    drain();
    JsonObject params;
    params.SetNamedValue(L"id",JsonValue::CreateStringValue(winrt::hstring(result)));
    params.SetNamedValue(L"generation",JsonValue::CreateNumberValue(static_cast<double>(generation)));
    return send(pluginNotification(L"search.activate",params));
}
bool PluginProcess::takeInvalidated() {
    drain();
    return std::exchange(invalidated_,false);
}
std::vector<std::wstring> PluginProcess::takeLog() {
    drain();
    return std::exchange(log_,{});
}

DWORD PluginProcess::uiRestrictions() const {
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
    if(!job_||!QueryInformationJobObject(job_,JobObjectBasicUIRestrictions,&ui,sizeof(ui),nullptr))return 0;
    return ui.UIRestrictionsClass;
}
std::optional<PluginResources> PluginProcess::resources() const {
    if(!job_||!running())return std::nullopt;
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION times{};
    if(!QueryInformationJobObject(job_,JobObjectBasicAccountingInformation,&times,sizeof(times),nullptr))
        return std::nullopt;
    PluginResources result;
    result.cpuTime=static_cast<uint64_t>(times.TotalUserTime.QuadPart)+static_cast<uint64_t>(times.TotalKernelTime.QuadPart);
    // Room for more than the process limit, so that a process that is just leaving does not fail the call.
    struct { JOBOBJECT_BASIC_PROCESS_ID_LIST list; ULONG_PTR more[31]; } ids{};
    if(!QueryInformationJobObject(job_,JobObjectBasicProcessIdList,&ids,sizeof(ids),nullptr)&&
        GetLastError()!=ERROR_MORE_DATA)return result;
    for(DWORD i=0;i<ids.list.NumberOfProcessIdsInList&&i<32;++i){
        const HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,
            static_cast<DWORD>(ids.list.ProcessIdList[i]));
        if(!process)continue; // It has just left.
        PROCESS_MEMORY_COUNTERS_EX memory{sizeof(memory)};
        if(GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory))){
            result.memory+=memory.PrivateUsage;
            ++result.processes;
        }
        CloseHandle(process);
    }
    return result;
}

void PluginProcess::stop() {
    if(!job_)return;
    if(requestStop())WaitForSingleObject(process_,limits_.stopMs);
    TerminateJobObject(job_,0); // Whatever is left, including anything the plugin started.
    {
        std::lock_guard lock(mutex_);
        stopping_=true;
        outgoing_.clear();
        outgoingBytes_=0;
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
