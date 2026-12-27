#include "services/tray_registry.h"
#include <cstdio>

namespace {
int failures{};
void check(bool ok,const char* what) {
    if(ok)return;
    ++failures;std::printf("FAILED: %s\n",what);
}
}

int main() {
    using namespace dx;
    std::wstring folder,rest;
    check(splitKnownFolder(L"{6D809377-6AF0-444B-8957-A3773F02200E}\\Vendor\\App\\app.exe",folder,rest)&&
        folder==L"{6D809377-6AF0-444B-8957-A3773F02200E}"&&rest==L"Vendor\\App\\app.exe","a recorded known folder is split off");
    check(!splitKnownFolder(L"C:\\Apps\\app.exe",folder,rest),"a plain path is left alone");
    check(!splitKnownFolder(L"{short}\\app.exe",folder,rest),"a brace that is not a GUID is not a known folder");

    check(insideFolder(L"C:\\Windows\\System32\\app.exe",L"c:\\windows"),"inside the Windows folder, without case");
    check(insideFolder(L"C:\\Windows\\app.exe",L"C:\\Windows\\"),"a trailing separator on the folder is ignored");
    check(!insideFolder(L"C:\\WindowsApps\\app.exe",L"C:\\Windows"),"a folder that only starts the same is outside");
    check(!insideFolder(L"C:\\Windows\\app.exe",L""),"an unknown Windows folder excludes nothing");

    check(firstLine(L"  Sync: Connected\nClick for options")==L"Sync: Connected","only the first tooltip line is kept");
    check(firstLine(std::wstring(300,L'a')).size()==128,"a long tooltip is limited");

    const std::wstring windows=L"C:\\Windows";
    std::vector<RegisteredTrayIcon> entries{
        {L"C:\\Apps\\sync.exe",L"Sync",false,{}},          // 0 running, hidden: listed
        {L"C:\\Apps\\pinned.exe",L"Pinned",true,{}},       // 1 shown on the taskbar
        {L"C:\\Apps\\closed.exe",L"Closed",false,{}},      // 2 not running
        {L"C:\\Windows\\System32\\os.exe",L"OS",false,{}}, // 3 part of Windows
        {L"C:\\APPS\\SYNC.EXE",L"Sync again",false,{}},    // 4 the same app recorded twice
        {L"C:\\Apps\\chat.exe",L"Chat",false,{}},          // 5 Explorer already lists it
        {L"C:\\Apps\\twin.exe",L"sync",false,{}},          // 6 the same name as a kept row
        {L"C:\\Apps\\noname.exe",L"",false,{}},            // 7 no name could be found
    };
    const std::vector<std::wstring> running{L"c:\\apps\\sync.exe",L"C:\\Apps\\pinned.exe",
        L"C:\\Windows\\System32\\os.exe",L"C:\\Apps\\chat.exe",L"C:\\Apps\\twin.exe",L"C:\\Apps\\noname.exe"};
    check(trayNameMatches(L"chat ",L"Chat")&&trayNameMatches(L"Chat : Connected",L"Chat")&&
        trayNameMatches(L"Chat\uFF1AConnected",L"Chat"),"match the whole name and colon-delimited statuses");
    check(!trayNameMatches(L"ChatGPT",L"Chat")&&!trayNameMatches(L"Chat Helper",L"Chat"),
        "a different app can start with the same letters");
    check(hiddenTrayEntries(entries,running,windows,{L"ChatGPT"}).size()==2,
        "an unrelated listed app with the same prefix does not hide Chat");
    const auto kept=hiddenTrayEntries(entries,running,windows,{L"Chat: 2 unread"});
    check(kept.size()==1&&kept[0]==0,"only a running, hidden, non-Windows app with a new name is listed");
    check(hiddenTrayEntries(entries,running,windows,{}).size()==2,"without Explorer's rows, the listed app is kept too");
    check(hiddenTrayEntries(entries,{},windows,{}).empty(),"nothing is listed when no recorded app runs");
    return failures?1:0;
}
