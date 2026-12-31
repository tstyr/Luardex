#include "services/history.h"
#include "core/storage.h"
#include <wincrypt.h>
#include <fstream>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace dx {
namespace {
using namespace winrt::Windows::Data::Json;
long long stamp(const FILETIME& f){return static_cast<long long>((static_cast<ULONGLONG>(f.dwHighDateTime)<<32)|f.dwLowDateTime);}
long long oldest(){
    FILETIME f{};GetSystemTimeAsFileTime(&f);
    return stamp(f)-7LL*24*60*60*10000000;
}
// Where save() sets aside files that load() could not read; later copies add -1, -2 and so on.
fs::path preserved(fs::path file){file+=L".unreadable";return file;}
// Never replaces an earlier copy. A file that is already gone needs no copy.
bool setAside(const fs::path& file){
    for(int number=0;number<1000;++number){
        auto copy=preserved(file);
        if(number)copy+=L"-"+std::to_wstring(number);
        if(MoveFileExW(file.c_str(),copy.c_str(),0))return true;
        const auto error=GetLastError();
        if(error!=ERROR_ALREADY_EXISTS&&error!=ERROR_FILE_EXISTS)return error==ERROR_FILE_NOT_FOUND;
    }
    return false;
}
// A file that stays behind can bring removed notices back, so a failure is logged. No path, no content.
bool eraseStored(const fs::path& file,bool quiet=false){
    if(DeleteFileW(file.c_str()))return true;
    const auto error=GetLastError();
    if(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND)return true;
    if(!quiet)log(L"Notification history erase failed: "+std::to_wstring(error));
    return false;
}
// Beside a history that was to be erased and could not be. Empty: only its being there counts.
fs::path eraseMark(fs::path file){file+=L".erase";return file;}
// A history written after the mark is not the one that was to go, so the mark no longer counts.
bool marked(const fs::path& file){
    WIN32_FILE_ATTRIBUTE_DATA mark{},history{};
    if(file.empty()||!GetFileAttributesExW(eraseMark(file).c_str(),GetFileExInfoStandard,&mark))return false;
    return !GetFileAttributesExW(file.c_str(),GetFileExInfoStandard,&history)||
        stamp(history.ftLastWriteTime)<=stamp(mark.ftLastWriteTime);
}
bool mark(const fs::path& file,bool quiet){
    const auto made=CreateFileW(eraseMark(file).c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
        CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(made!=INVALID_HANDLE_VALUE){
        CloseHandle(made);
        return true;
    }
    if(!quiet)log(L"Notification history: the next start cannot be told to erase it: "+std::to_wstring(GetLastError()));
    return false;
}
// The copies set aside, and what atomicWrite() leaves when the program ends in the middle of it. Only the
// writer's thread writes the history, so none of the latter is in use when it looks here.
std::vector<WIN32_FIND_DATAW> copiesOf(const fs::path& file){
    std::vector<WIN32_FIND_DATAW> copies;
    for(const auto kind:{L".unreadable*",L".tmp-*"}){
        auto pattern=file;pattern+=kind;
        WIN32_FIND_DATAW found{};
        const auto search=FindFirstFileW(pattern.c_str(),&found);
        if(search==INVALID_HANDLE_VALUE)continue;
        do copies.push_back(found);while(FindNextFileW(search,&found));
        FindClose(search);
    }
    return copies;
}
// Deletes the copies last written before the cutoff. Each expires with the seven days of history in it.
bool eraseCopies(const fs::path& file,long long cutoff,bool quiet=false){
    bool gone=true;
    for(const auto& copy:copiesOf(file))
        if(stamp(copy.ftLastWriteTime)<cutoff)gone=eraseStored(file.parent_path()/copy.cFileName,quiet)&&gone;
    return gone;
}
}
fs::path NoticeHistory::location(){auto folder=dataPath();return folder.empty()?fs::path{}:folder/L"notification-history.dat";}
bool NoticeHistory::accept(const Notice& notice) const {
    const auto key=std::pair{notice.id,notice.time};
    return notice.time>=oldest()&&std::find(ignored.begin(),ignored.end(),key)==ignored.end();
}
void NoticeHistory::remove(const std::vector<NoticeKey>& keys) {
    for(const auto& key:keys){
        std::erase_if(entries,[&](const auto& entry){return entry.id==key.first&&entry.time==key.second;});
        if(std::find(ignored.begin(),ignored.end(),key)==ignored.end())ignored.push_back(key);
    }
    prune();
}
void NoticeHistory::prune() {
    const auto cutoff=oldest();
    std::erase_if(entries,[&](const auto& entry){return entry.time<cutoff;});
    std::erase_if(ignored,[&](const auto& entry){return entry.second<cutoff;});
    if(entries.size()>500)entries.resize(500);
    if(ignored.size()>1000)ignored.erase(ignored.begin(),ignored.end()-1000);
}
bool NoticeHistory::load(const fs::path& file) {
    if(file.empty())return false;
    eraseCopies(file,oldest());
    std::error_code error;const auto size=fs::file_size(file,error);
    // Anything but a missing or empty file must survive the next save unless it loads below.
    unreadable=error?error!=std::errc::no_such_file_or_directory:size!=0;
    if(error||size==0||size>6*1024*1024)return false;
    std::ifstream stream(file,std::ios::binary);
    std::vector<BYTE> input(static_cast<size_t>(size));
    if(!stream.read(reinterpret_cast<char*>(input.data()),static_cast<std::streamsize>(size)))return false;
    DATA_BLOB encrypted{static_cast<DWORD>(input.size()),input.data()},plain{};
    if(!CryptUnprotectData(&encrypted,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain))return false;
    bool ok=false;
    try {
        const auto value=winrt::to_hstring(std::string_view{reinterpret_cast<const char*>(plain.pbData),plain.cbData});
        auto data=JsonObject::Parse(value);
        for(auto member:data.GetNamedArray(L"ignored")){
            const auto entry=member.GetObject();
            ignored.emplace_back(static_cast<unsigned>(entry.GetNamedNumber(L"id")),std::stoll(std::wstring(entry.GetNamedString(L"time"))));
            if(ignored.size()==1000)break;
        }
        for(auto member:data.GetNamedArray(L"entries")){
            const auto entry=member.GetObject();
            Notice notice{static_cast<unsigned>(entry.GetNamedNumber(L"id")),std::stoll(std::wstring(entry.GetNamedString(L"time"))),
                std::wstring(entry.GetNamedString(L"app")),std::wstring(entry.GetNamedString(L"title")),std::wstring(entry.GetNamedString(L"body")),std::wstring(entry.GetNamedString(L"source"))};
            if(accept(notice))entries.push_back(std::move(notice));
            if(entries.size()==500)break;
        }
        prune();ok=true;unreadable=false;
    }catch(...){entries.clear();ignored.clear();}
    SecureZeroMemory(plain.pbData,plain.cbData);LocalFree(plain.pbData);
    return ok;
}
bool NoticeHistory::save(const fs::path& file) {
    if(file.empty())return false;
    try{
        JsonArray stored,hidden;
        const auto key=[](unsigned id,long long time) {
            JsonObject object;
            object.SetNamedValue(L"id",JsonValue::CreateNumberValue(id));
            object.SetNamedValue(L"time",JsonValue::CreateStringValue(std::to_wstring(time)));
            return object;
        };
        for(const auto& entry:entries){
            auto value=key(entry.id,entry.time);
            value.SetNamedValue(L"app",JsonValue::CreateStringValue(entry.app));
            value.SetNamedValue(L"title",JsonValue::CreateStringValue(entry.title));
            value.SetNamedValue(L"body",JsonValue::CreateStringValue(entry.body));
            value.SetNamedValue(L"source",JsonValue::CreateStringValue(entry.source));
            stored.Append(value);
        }
        for(const auto& entry:ignored)hidden.Append(key(entry.first,entry.second));
        JsonObject root;root.SetNamedValue(L"entries",stored);root.SetNamedValue(L"ignored",hidden);
        auto bytes=winrt::to_string(root.Stringify());
        DATA_BLOB input{static_cast<DWORD>(bytes.size()),reinterpret_cast<BYTE*>(bytes.data())},output{};
        const auto encrypted=CryptProtectData(&input,L"DesktopExtension notification history",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output);
        SecureZeroMemory(bytes.data(),bytes.size());
        if(!encrypted)return false;
        const std::string payload(reinterpret_cast<char*>(output.pbData),output.cbData);
        LocalFree(output.pbData);
        if(unreadable){
            // Move it aside once. If it cannot be moved, do not overwrite it.
            if(!setAside(file))return false;
            unreadable=false;
        }
        eraseCopies(file,oldest());
        return atomicWrite(file,payload);
    }catch(...){return false;}
}
bool HistoryWriter::startThread() {
    try{
        thread_=std::jthread([this](std::stop_token stop){
            const auto apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            try{run(stop);}catch(...){log(L"Notification history writer failed");}
            if(SUCCEEDED(apartment))CoUninitialize();
        });
    }catch(const std::system_error&){log(L"Notification history writer unavailable");return false;}
    return true;
}
void HistoryWriter::enable(bool enabled) {
    if(closed_)return;
    if(enabled==enabled_){
        // The first call of a start with it turned off: an earlier one may not have been able to erase the file.
        if(!enabled&&!thread_.joinable()&&marked(file_.empty()?NoticeHistory::location():file_)&&startThread()){
            erase_=true;
            wake_.notify_one();
        }
        return;
    }
    if(enabled){
        if(!thread_.joinable()){
            if(!startThread())return;
            // Also when something has come already: reading keeps both, and the file can hold an earlier run's.
            load_=true;
        }
        // Never reload after disabling. An old file that could not be deleted is replaced instead.
        replace_=replace_||left_;
        dirty_=!history_.entries.empty()||replace_;
        left_=false;
    }else{
        load_=dirty_=false;
        erase_=true;
        eraseTries_=0;
        history_.entries.clear();
        history_.unreadable=false; // Nothing is worth setting aside any more.
    }
    enabled_=enabled;
    wake_.notify_one();
}
void HistoryWriter::changed() {
    if(closed_||!enabled_)return;
    dirty_=true;
    wake_.notify_one();
}
void HistoryWriter::finish() {
    {
        std::lock_guard lock(mutex_);
        closed_=true;
    }
    if(thread_.joinable()){
        thread_.request_stop();
        thread_.join();
    }
}
bool HistoryWriter::wait(std::chrono::milliseconds limit) {
    const auto deadline=std::chrono::steady_clock::now()+limit;
    std::unique_lock lock(mutex_);
    const auto idle=[&]{return !erase_&&!load_&&!dirty_&&!busy_;};
    if(!idle_.wait_until(lock,deadline,idle))return false;
    if(retry_||left_){
        (left_?erase_:dirty_)=true;
        wake_.notify_one();
        if(!idle_.wait_until(lock,deadline,idle))return false;
    }
    return !retry_&&!left_;
}
void HistoryWriter::run(std::stop_token stop) {
    const auto file=file_.empty()?NoticeHistory::location():file_;
    std::unique_lock lock(mutex_);
    for(;;){
        busy_=false;
        idle_.notify_all();
        const auto asked=[&]{return erase_||load_||dirty_;};
        if(left_){
            const auto pause=std::min(eraseRetry*(1ll<<std::min(eraseTries_-1,20u)),eraseRetryLimit);
            // Also at the end of the program, which does not wait for the next try.
            if(!wake_.wait_for(lock,stop,pause,asked)&&left_)erase_=true;
        }else wake_.wait(lock,stop,asked);
        busy_=true;
        if(erase_){
            erase_=retry_=left_=replace_=false;
            const bool last=stop.stop_requested(),again=eraseTries_>0;
            lock.unlock();
            const bool gone=NoticeHistory::eraseFile(file,again);
            const bool told=!gone&&(marked(file)||mark(file,again));
            if(gone){
                eraseStored(eraseMark(file));
                if(again)log(L"Notification history erased on a later try");
            }
            lock.lock();
            if(gone)eraseTries_=0;
            else if(enabled_)dirty_=replace_=true; // Turned on again meanwhile.
            else if(!last){left_=true;++eraseTries_;}
            else log(told?L"Notification history is still there; the next start tries again":L"Notification history is still there");
            continue;
        }
        if(load_){
            load_=false;
            if(marked(file)){
                dirty_=replace_=true;
                continue;
            }
            lock.unlock();
            NoticeHistory disk;
            const bool read=loader_?loader_(disk,file):disk.load(file);
            if(!read&&disk.unreadable)log(L"Notification history could not be read");
            lock.lock();
            if(erase_||!enabled_)continue;
            // A notification can arrive or be dismissed while DPAPI is working.
            disk.remove(history_.ignored);
            for(auto& entry:history_.entries){
                if(disk.accept(entry)&&std::none_of(disk.entries.begin(),disk.entries.end(),[&](const Notice& old){
                    return old.id==entry.id&&old.time==entry.time;
                }))disk.entries.push_back(std::move(entry));
            }
            std::sort(disk.entries.begin(),disk.entries.end(),[](auto& a,auto& b){return a.time>b.time;});
            disk.prune();
            history_=std::move(disk);
            loaded_();
            continue;
        }
        // Coalesce rapid changes. Retry a failed write on the next change or once at shutdown.
        if(!dirty_&&!(retry_&&enabled_)){
            busy_=false;
            idle_.notify_all();
            return;
        }
        const bool last=stop.stop_requested(),replacing=replace_;
        dirty_=false;
        auto copy=history_;
        lock.unlock();
        const bool saved=save_?save_(copy,file):copy.save(file);
        if(!saved)log(L"Notification history save failed");
        if(saved)eraseStored(eraseMark(file)); // What is there now is to stay.
        // The copies were to go as well. One that is still in use goes with a later save, or when it expires.
        const bool replaced=saved&&replacing&&eraseCopies(file,MAXLONGLONG,true);
        lock.lock();
        if(replaced&&!erase_)replace_=false;
        if(!erase_)history_.unreadable=copy.unreadable;
        retry_=!saved&&!last;
    }
}
bool NoticeHistory::eraseFile(const fs::path& file,bool quiet){
    if(file.empty())return true;
    const bool gone=eraseStored(file,quiet);
    return eraseCopies(file,MAXLONGLONG,quiet)&&gone;
}
}
