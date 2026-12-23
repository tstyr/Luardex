#include "services/media_source.h"
#include "core/storage.h"
#include "services/app_catalog.h"
#include <appmodel.h>
#include <dwmapi.h>
#include <propkey.h>
#include <propsys.h>
#include <shellapi.h>
#include <shobjidl.h>

namespace dx {
namespace {
std::wstring windowAppId(HWND window) {
    ComPtr<IPropertyStore> properties;
    std::wstring id;
    if(FAILED(SHGetPropertyStoreForWindow(window,IID_PPV_ARGS(&properties))))return id;
    PROPVARIANT value{};
    if(SUCCEEDED(properties->GetValue(PKEY_AppUserModel_ID,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)id=value.pwszVal;
    PropVariantClear(&value);
    return id;
}
std::wstring processAppId(DWORD pid) {
    std::wstring id;
    const auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process)return id;
    wchar_t text[APPLICATION_USER_MODEL_ID_MAX_LENGTH]{};
    UINT32 length=static_cast<UINT32>(std::size(text));
    if(GetApplicationUserModelId(process,&length,text)==ERROR_SUCCESS)id=text;
    CloseHandle(process);
    return id;
}
struct Search {
    std::wstring_view session,title;
    HWND found{};
    int best{};
};
BOOL CALLBACK consider(HWND window,LPARAM data) {
    auto& search=*reinterpret_cast<Search*>(data);
    const auto style=GetWindowLongPtrW(window,GWL_EXSTYLE);
    if(!IsWindowVisible(window)||(style&WS_EX_TOOLWINDOW)||(GetWindow(window,GW_OWNER)&&!(style&WS_EX_APPWINDOW)))return TRUE;
    DWORD pid{};
    GetWindowThreadProcessId(window,&pid);
    if(!pid||pid==GetCurrentProcessId())return TRUE;
    const auto caption=windowText(window);
    if(caption.empty())return TRUE;
    const int rank=mediaSourceRank(search.session,windowAppId(window),processAppId(pid),
        fs::path(processPath(window)).filename().wstring());
    if(!rank)return TRUE;
    // A window on another virtual desktop is cloaked, and so is a suspended app without one of its own.
    DWORD cloaked{};
    DwmGetWindowAttribute(window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
    const bool titled=!search.title.empty()&&caption.find(search.title)!=std::wstring::npos;
    const int score=rank*4+(titled?2:0)+(cloaked?0:1);
    // Windows arrive from the top down, so the first of equals is the one used last.
    if(score>search.best){search.best=score;search.found=window;}
    return TRUE;
}
}

int mediaSourceRank(std::wstring_view session,std::wstring_view windowId,std::wstring_view processId,std::wstring_view exe) {
    if(session.empty())return 0;
    if(equal(session,windowId))return 3;
    if(equal(session,processId)||equal(session,exe))return 2;
    // A browser can add the profile to one of the two: "Chrome" and "Chrome.UserData.Profile1". An app that a
    // browser installed has an ID of its own and is not the browser.
    const auto extends=[](std::wstring_view longer,std::wstring_view shorter){
        return !shorter.empty()&&longer.size()>shorter.size()&&longer.starts_with(shorter)&&longer[shorter.size()]==L'.'&&
            longer.find(L"_crx_")==std::wstring_view::npos;
    };
    return extends(windowId,session)||extends(session,windowId)?1:0;
}

bool showMediaSource(const std::wstring& session,const std::wstring& title) {
    if(session.empty())return false;
    Search search{session,title};
    EnumWindows(consider,reinterpret_cast<LPARAM>(&search));
    if(search.found){
        // A minimised window comes forward by itself once it is restored, which its own thread does later.
        const bool minimised=IsIconic(search.found)!=FALSE;
        if(minimised)ShowWindowAsync(search.found,SW_RESTORE);
        if(SetForegroundWindow(search.found)||minimised)return true;
        log(L"Media source window could not come forward");
        return false;
    }
    // Only an app the Start menu knows is started; opening it again also shows one hidden in the notification area.
    const auto entry=L"shell:AppsFolder\\"+session;
    ComPtr<IShellItem> item;
    if(FAILED(SHCreateItemFromParsingName(entry.c_str(),nullptr,IID_PPV_ARGS(&item)))){
        log(L"Media source has no window and no Start menu entry");
        return false;
    }
    return launchTarget(entry);
}
}
