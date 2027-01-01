// The entry that starts Luardex after the sign-in, below a key of this test alone: nothing is registered for real.
#include "services/startup_entry.h"
#include "core/common.h"
#include <cstdio>

namespace {
int failures{};
void require(bool held,const char* what) {
    if(held)return;
    ++failures;
    std::fprintf(stderr,"FAILED: %s\n",what);
}
void approve(const dx::StartupPlace& place,BYTE first) {
    const BYTE state[12]{first};
    require(RegSetKeyValueW(HKEY_CURRENT_USER,(place.registry+L"\\Explorer\\StartupApproved\\Run").c_str(),place.name.c_str(),
        REG_BINARY,state,sizeof(state))==ERROR_SUCCESS,"the switch of Windows is written");
}
}

int main() {
    using namespace dx;
    const auto made=startupPlace(L"C:\\Apps\\Luardex\\Luardex.exe",false);
    require(made.name==L"Luardex"&&made.command==L"\"C:\\Apps\\Luardex\\Luardex.exe\"","the entry is the one of the installer");
    const auto development=startupPlace(L"C:\\Apps\\Luardex\\Luardex.exe",true);
    require(development.name==L"Luardex Dev"&&development.command==L"\"C:\\Apps\\Luardex\\Luardex.exe\" --dev-profile","development has its own");
    require(startupPlace({},false).name.empty()&&readStartup({})==StartupEntry::unavailable&&!writeStartup({},true),"without a program there is none");

    const auto root=L"Software\\LuardexStartupTest"+std::to_wstring(GetCurrentProcessId());
    StartupPlace place{root,L"Luardex",made.command};
    auto other=place;
    other.command=L"\"D:\\Other\\Luardex.exe\"";
    require(readStartup(place)==StartupEntry::off,"nothing is registered at first");
    require(writeStartup(place,false)&&readStartup(place)==StartupEntry::off,"off without an entry is no failure");
    require(writeStartup(place,true)&&readStartup(place)==StartupEntry::on,"switched on");
    require(readStartup(other)==StartupEntry::elsewhere,"another copy sees that it is not its own");
    require(writeStartup(other,false)&&readStartup(place)==StartupEntry::on,"and does not remove it");
    approve(place,3);
    require(readStartup(place)==StartupEntry::stopped,"switched off in Windows");
    require(writeStartup(place,true)&&readStartup(place)==StartupEntry::stopped,"which writing the entry again does not undo");
    approve(place,2);
    require(readStartup(place)==StartupEntry::on,"switched on again in Windows");
    require(writeStartup(other,true)&&readStartup(other)==StartupEntry::on&&readStartup(place)==StartupEntry::elsewhere,"the other copy takes its place when asked");
    require(writeStartup(other,false)&&readStartup(other)==StartupEntry::off,"switched off");
    const DWORD number=1;
    RegSetKeyValueW(HKEY_CURRENT_USER,(root+L"\\Run").c_str(),L"Luardex",REG_DWORD,&number,sizeof(number));
    require(readStartup(place)==StartupEntry::elsewhere&&writeStartup(place,false)&&readStartup(place)==StartupEntry::elsewhere,
        "a value of another kind is not ours");
    require(RegDeleteTreeW(HKEY_CURRENT_USER,root.c_str())==ERROR_SUCCESS,"the key of the test is removed");
    return failures?1:0;
}
