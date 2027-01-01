#include "services/startup_entry.h"
#include "core/common.h"
#include <appmodel.h>
#include <array>
#include <optional>

namespace dx {
namespace {
struct Key {
    HKEY value{};
    Key()=default;
    Key(const Key&)=delete;
    Key& operator=(const Key&)=delete;
    ~Key() { if(value)RegCloseKey(value); }
};
std::wstring runKey(const StartupPlace& place) { return place.registry+L"\\Run"; }

// Null when there is none; failed is set when that is not known.
std::optional<std::wstring> written(const StartupPlace& place,bool& failed) {
    std::array<wchar_t,2048> text{};
    DWORD bytes=static_cast<DWORD>(text.size()*sizeof(wchar_t));
    const auto error=RegGetValueW(HKEY_CURRENT_USER,runKey(place).c_str(),place.name.c_str(),RRF_RT_REG_SZ,nullptr,text.data(),&bytes);
    failed=error!=ERROR_SUCCESS&&error!=ERROR_FILE_NOT_FOUND&&error!=ERROR_UNSUPPORTED_TYPE&&error!=ERROR_MORE_DATA;
    if(error==ERROR_UNSUPPORTED_TYPE||error==ERROR_MORE_DATA)return std::wstring{}; // Something else is there.
    return error==ERROR_SUCCESS?std::optional<std::wstring>(text.data()):std::nullopt;
}
bool same(const std::wstring& a,const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;
}
// Windows writes here what the user switches in "startup apps": an odd first byte is off, and no value is on.
bool switchedOff(const StartupPlace& place) {
    std::array<BYTE,64> state{};
    DWORD bytes=static_cast<DWORD>(state.size());
    return RegGetValueW(HKEY_CURRENT_USER,(place.registry+L"\\Explorer\\StartupApproved\\Run").c_str(),place.name.c_str(),
        RRF_RT_REG_BINARY,nullptr,state.data(),&bytes)==ERROR_SUCCESS&&bytes&&(state[0]&1);
}
}

std::wstring startupCommand(const std::filesystem::path& program,bool development) {
    return L"\""+program.wstring()+L"\""+(development?L" --dev-profile":L"");
}

StartupPlace startupPlace(const std::filesystem::path& program,bool development) {
    StartupPlace place;
    UINT32 size{};
    if(program.empty()||GetCurrentPackageFullName(&size,nullptr)==ERROR_INSUFFICIENT_BUFFER)return place;
    place.name=development?L"Luardex Dev":L"Luardex"; // As Places::product of the installer.
    place.command=startupCommand(program,development);
    return place;
}

StartupEntry readStartup(const StartupPlace& place) {
    if(place.name.empty())return StartupEntry::unavailable;
    bool failed{};
    const auto entry=written(place,failed);
    if(failed)return StartupEntry::unavailable;
    if(!entry)return StartupEntry::off;
    if(!same(*entry,place.command))return StartupEntry::elsewhere;
    return switchedOff(place)?StartupEntry::stopped:StartupEntry::on;
}

bool writeStartup(const StartupPlace& place,bool on) {
    if(place.name.empty())return false;
    Key key;
    if(on){
        const auto bytes=static_cast<DWORD>((place.command.size()+1)*sizeof(wchar_t));
        return RegCreateKeyExW(HKEY_CURRENT_USER,runKey(place).c_str(),0,nullptr,0,KEY_SET_VALUE,nullptr,&key.value,nullptr)==ERROR_SUCCESS&&
            RegSetValueExW(key.value,place.name.c_str(),0,REG_SZ,reinterpret_cast<const BYTE*>(place.command.c_str()),bytes)==ERROR_SUCCESS;
    }
    bool failed{};
    const auto entry=written(place,failed);
    if(failed)return false;
    if(!entry||!same(*entry,place.command))return true;
    return RegOpenKeyExW(HKEY_CURRENT_USER,runKey(place).c_str(),0,KEY_SET_VALUE,&key.value)==ERROR_SUCCESS&&
        RegDeleteValueW(key.value,place.name.c_str())==ERROR_SUCCESS;
}
} // namespace dx
