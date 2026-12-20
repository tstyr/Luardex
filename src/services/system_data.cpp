#include "services/system_data.h"
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <pdhmsg.h>
#include <oledb.h>
#include <msdasc.h>
#include <msdaguid.h>
#include <shlwapi.h>
#include <map>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Devices.Radios.h>

namespace dx {
std::vector<AudioStream> audioStreams() {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> endpoint;
    ComPtr<IAudioSessionManager2> manager;
    ComPtr<IAudioSessionEnumerator> sessions;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&devices)))||
        FAILED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint))||
        FAILED(endpoint->Activate(__uuidof(IAudioSessionManager2),CLSCTX_INPROC_SERVER,nullptr,
            reinterpret_cast<void**>(manager.GetAddressOf())))||FAILED(manager->GetSessionEnumerator(&sessions)))return {};
    std::vector<AudioStream> result;
    int count{};
    if(FAILED(sessions->GetCount(&count)))return result;
    for(int i=0;i<count&&result.size()<24;++i){
        ComPtr<IAudioSessionControl> session;ComPtr<IAudioSessionControl2> session2;ComPtr<ISimpleAudioVolume> volume;
        AudioSessionState state{};
        if(FAILED(sessions->GetSession(i,&session))||FAILED(session->GetState(&state))||state==AudioSessionStateExpired||
           FAILED(session.As(&session2))||FAILED(session.As(&volume)))continue;
        LPWSTR title{}; session->GetDisplayName(&title);
        std::wstring name=title?title:L"";CoTaskMemFree(title);
        std::wstring path;
        DWORD pid{};
        if(SUCCEEDED(session2->GetProcessId(&pid))&&pid){
            HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
            if(process){
                wchar_t buffer[32768];DWORD size=static_cast<DWORD>(std::size(buffer));
                if(QueryFullProcessImageNameW(process,0,buffer,&size))path.assign(buffer,size);
                CloseHandle(process);
            }
        }
        if(session2->IsSystemSoundsSession()==S_OK)name=L"システム サウンド";
        else if((name.empty()||name.starts_with(L"@"))&&!path.empty())name=fs::path(path).stem().wstring();
        if(name.empty()||name.starts_with(L"@"))name=L"オーディオ セッション";
        float level{}; BOOL muted{};
        if(SUCCEEDED(volume->GetMasterVolume(&level))&&SUCCEEDED(volume->GetMute(&muted)))
            result.push_back({std::move(name),std::move(path),std::move(volume),level,muted!=FALSE});
    }
    return result;
}
RadioStatus readRadioStatus() {
    RadioStatus result;
    bool hasWifi=false,wifiConnected=false,ethernetConnected=false;
    PMIB_IF_TABLE2 interfaces{};
    const bool interfacesKnown=GetIfTable2(&interfaces)==NO_ERROR;
    if(interfacesKnown){
        for(ULONG i=0;i<interfaces->NumEntries;++i){
            const auto& row=interfaces->Table[i];
            if(!row.InterfaceAndOperStatusFlags.HardwareInterface||row.OperStatus==IfOperStatusNotPresent)continue;
            const auto medium=row.PhysicalMediumType;
            if(row.Type==IF_TYPE_IEEE80211||medium==NdisPhysicalMediumWirelessLan||medium==NdisPhysicalMediumNative802_11){
                hasWifi=true;
                wifiConnected|=row.OperStatus==IfOperStatusUp;
            }else if(row.Type==IF_TYPE_ETHERNET_CSMACD&&row.OperStatus==IfOperStatusUp&&
                     (medium==NdisPhysicalMedium802_3||medium==NdisPhysicalMediumUnspecified)){
                ethernetConnected=true;
            }
        }
        FreeMibTable(interfaces);
    }
    using namespace winrt::Windows::Networking::Connectivity;
    using namespace winrt::Windows::Devices::Radios;
    try {
        auto profile=NetworkInformation::GetInternetConnectionProfile();
        if(profile&&profile.IsWlanConnectionProfile()){
            hasWifi=true;
            wifiConnected=true;
        }
    } catch (...) {}
    if(hasWifi)result.wifi=wifiConnected?L"接続済み":L"未接続";
    try {
        for(auto radio:Radio::GetRadiosAsync().get()){
            auto state=radio.State();
            std::wstring text=state==RadioState::On?L"オン":state==RadioState::Off?L"オフ":L"利用できません";
            if(radio.Kind()==RadioKind::Bluetooth)result.bluetooth=text;
            if(radio.Kind()==RadioKind::WiFi){
                hasWifi=true;
                if(!wifiConnected)result.wifi=text;
            }
        }
    } catch (...) {}
    if(interfacesKnown&&!hasWifi)result.ethernet=ethernetConnected?L"接続済み":L"未接続";
    SYSTEM_POWER_STATUS power{};
    if(GetSystemPowerStatus(&power)&&power.BatteryFlag!=255&&!(power.BatteryFlag&128)&&power.BatteryLifePercent!=255)
        result.battery=std::to_wstring(power.BatteryLifePercent)+L"%"+(power.ACLineStatus==1?L" · 電源接続中":L"");
    return result;
}
int monitorBrightness(HMONITOR monitor,int requested) {
    DWORD count{};
    if(!monitor||!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor,&count)||!count||count>16)return -1;
    std::vector<PHYSICAL_MONITOR> displays(count);
    if(!GetPhysicalMonitorsFromHMONITOR(monitor,count,displays.data()))return -1;
    int result=-1;
    for(auto& device:displays){
        DWORD caps{},temperatures{},min{},value{},max{};
        if(!GetMonitorCapabilities(device.hPhysicalMonitor,&caps,&temperatures)||!(caps&MC_CAPS_BRIGHTNESS)||
           !GetMonitorBrightness(device.hPhysicalMonitor,&min,&value,&max)||max<=min)continue;
        if(requested>=0){
            const auto mapped=min+(max-min)*static_cast<DWORD>(std::clamp(requested,0,100))/100;
            if(!SetMonitorBrightness(device.hPhysicalMonitor,mapped))break;
            value=mapped;
        }
        result=static_cast<int>(100.0*(value-min)/(max-min));
        break;
    }
    DestroyPhysicalMonitors(count,displays.data());
    return result;
}
SystemTelemetry::~SystemTelemetry(){update(false);}
void SystemTelemetry::update(bool visible) {
    if(!visible){
        if(query_)PdhCloseQuery(query_);
        query_=nullptr;engine_=nullptr;gpu=-1;time_=0;counters_.clear();networkAvailable=false;
        return;
    }
    if(!query_&&PdhOpenQueryW(nullptr,0,&query_)==ERROR_SUCCESS)
        PdhAddEnglishCounterW(query_,L"\\GPU Engine(*)\\Utilization Percentage",0,&engine_);
    if(engine_&&PdhCollectQueryData(query_)==ERROR_SUCCESS){
        DWORD bytes{},count{};
        if(PdhGetFormattedCounterArrayW(engine_,PDH_FMT_DOUBLE,&bytes,&count,nullptr)==PDH_MORE_DATA&&bytes<=2*1024*1024){
            std::vector<std::max_align_t> buffer((bytes+sizeof(std::max_align_t)-1)/sizeof(std::max_align_t));
            auto values=reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
            if(PdhGetFormattedCounterArrayW(engine_,PDH_FMT_DOUBLE,&bytes,&count,values)==ERROR_SUCCESS){
                std::map<std::wstring,double> totals;
                for(DWORD i=0;i<count;++i){
                    const std::wstring_view instance=values[i].szName;
                    const auto luid=instance.find(L"_luid_");
                    if(luid==std::wstring_view::npos||!instance.ends_with(L"_engtype_3D"))continue;
                    const auto& value=values[i].FmtValue;
                    if(value.CStatus==PDH_CSTATUS_NEW_DATA||value.CStatus==PDH_CSTATUS_VALID_DATA)
                        totals[std::wstring(instance.substr(luid))]+=value.doubleValue;
                }
                if(!totals.empty()){
                    auto busiest=std::max_element(totals.begin(),totals.end(),[](auto& a,auto& b){return a.second<b.second;});
                    gpu=static_cast<int>(std::lround(std::clamp(busiest->second,0.0,100.0)));
                }
            }
        }
    }
    PMIB_IF_TABLE2 table{};
    if(GetIfTable2(&table)!=NO_ERROR)return;
    // Differences are taken per adapter: one that just connected brings its total since boot with it.
    std::vector<Counter> counters;
    ULONGLONG inbound{},outbound{};
    for(ULONG i=0;i<table->NumEntries;++i){
        const auto& row=table->Table[i];
        if(row.OperStatus!=IfOperStatusUp||(row.Type!=IF_TYPE_ETHERNET_CSMACD&&row.Type!=IF_TYPE_IEEE80211)||
            !row.InterfaceAndOperStatusFlags.HardwareInterface)continue;
        const Counter current{row.InterfaceLuid.Value,row.InOctets,row.OutOctets};
        counters.push_back(current);
        const auto previous=std::find_if(counters_.begin(),counters_.end(),
            [&](const Counter& item){return item.interfaceId==current.interfaceId;});
        if(previous==counters_.end()||current.read<previous->read||current.written<previous->written)continue;
        inbound+=current.read-previous->read;outbound+=current.written-previous->written;
    }
    FreeMibTable(table);
    auto now=ticks();
    networkAvailable=time_&&now>time_;
    if(networkAvailable) {
        received=inbound*1000.0/(now-time_);sent=outbound*1000.0/(now-time_);
    }
    time_=now;counters_=std::move(counters);
}
FileQueryResult searchFiles(std::wstring_view text,FileSearchMode mode) {
    // Pass only an escaped literal to the local Windows Search provider.
    const auto sql=fileSearchSql(text,mode);
    FileQueryResult result;
    ComPtr<IDataInitialize> initializer;ComPtr<IDBInitialize> db;ComPtr<IDBCreateSession> sessions;
    ComPtr<IDBCreateCommand> commands;ComPtr<ICommandText> command;ComPtr<IRowset> rows;
    auto check=[&](HRESULT hr){result.status=hr;return SUCCEEDED(hr);};
    if(!check(CoCreateInstance(CLSID_MSDAINITIALIZE,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&initializer)))||
       !check(initializer->GetDataSource(nullptr,CLSCTX_INPROC_SERVER,
           L"Provider=Search.CollatorDSO;Extended Properties='Application=Windows';",IID_IDBInitialize,
           reinterpret_cast<IUnknown**>(db.GetAddressOf())))||!check(db->Initialize())||
       !check(db.As(&sessions))||!check(sessions->CreateSession(nullptr,IID_IDBCreateCommand,
           reinterpret_cast<IUnknown**>(commands.GetAddressOf())))||
       !check(commands->CreateCommand(nullptr,IID_ICommandText,reinterpret_cast<IUnknown**>(command.GetAddressOf())))||
       !check(command->SetCommandText(DBGUID_DEFAULT,sql.c_str()))||
       !check(command->Execute(nullptr,IID_IRowset,nullptr,nullptr,reinterpret_cast<IUnknown**>(rows.GetAddressOf()))))return result;
    ComPtr<IAccessor> accessor;
    if(!check(rows.As(&accessor)))return result;
    struct Cell { DBSTATUS status; DBLENGTH length; wchar_t text[2048]; };
    std::array<DBBINDING,2> bindings{};
    for(size_t i=0;i<bindings.size();++i){
        auto& binding=bindings[i];
        binding.iOrdinal=i+1;binding.obStatus=i*sizeof(Cell)+offsetof(Cell,status);
        binding.obLength=i*sizeof(Cell)+offsetof(Cell,length);binding.obValue=i*sizeof(Cell)+offsetof(Cell,text);
        binding.dwPart=DBPART_STATUS|DBPART_LENGTH|DBPART_VALUE;binding.dwMemOwner=DBMEMOWNER_CLIENTOWNED;
        binding.cbMaxLen=sizeof(Cell::text);binding.wType=DBTYPE_WSTR;
    }
    HACCESSOR read{};
    if(!check(accessor->CreateAccessor(DBACCESSOR_ROWDATA,bindings.size(),bindings.data(),sizeof(Cell)*2,&read,nullptr)))return result;
    for(;;){
        DBCOUNTITEM count{};HROW* handles{};
        const HRESULT hr=rows->GetNextRows(DB_NULL_HCHAPTER,0,8,&count,&handles);
        if(FAILED(hr)){result.status=hr;break;}
        for(DBCOUNTITEM i=0;i<count;++i){
            Cell values[2]{};
            if(SUCCEEDED(rows->GetData(handles[i],read,values))&&values[0].status==DBSTATUS_S_OK&&values[1].status==DBSTATUS_S_OK){
                // The display path can contain translated folder names. Use the item's file URL.
                if(!UrlIsW(values[1].text,URLIS_FILEURL))continue;
                std::array<wchar_t,2048> path{};
                DWORD length=static_cast<DWORD>(path.size());
                if(SUCCEEDED(PathCreateFromUrlW(values[1].text,path.data(),&length,0))&&
                    fs::path(path.data()).is_absolute())result.items.push_back({values[0].text,path.data()});
            }
        }
        if(count)rows->ReleaseRows(count,handles,nullptr,nullptr,nullptr);
        CoTaskMemFree(handles);
        if(hr!=S_OK||!count)break;
    }
    accessor->ReleaseAccessor(read,nullptr);
    return result;
}
}
