// The worker that watches the Bluetooth devices, over made-up ones, and the rows made of its snapshots.
// --devices tells what this computer has, without names.
#include "BluetoothFakes.h"
#include "app/panels/bluetooth_rows.h"
#include <propsys.h>
#include <cstdio>
#include <thread>
#include <winrt/Windows.Foundation.h>

namespace dx { void log(std::wstring_view text) {std::printf("log: %ls\n",std::wstring(text).c_str());} }

namespace {
using dx::BluetoothKind;using dx::BluetoothState;
int failures=0;
void check(bool ok,const char* what) {if(!ok){++failures;std::printf("FAIL %s\n",what);}}
struct Page {
    HWND window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    dx::Bluetooth bluetooth;
    explicit Page(const std::shared_ptr<bluetoothfake::Room>& room){bluetooth.open(window,WM_APP,bluetoothfake::over(room));}
    ~Page(){check(bluetooth.finish(5000),"the worker leaves");DestroyWindow(window);}
    bool until(const std::function<bool(const dx::BluetoothSnapshot&)>& what,DWORD limit=15000) {
        for(const auto end=GetTickCount64()+limit;GetTickCount64()<end;Sleep(5))if(what(*bluetooth.snapshot()))return true;
        return false;
    }
    dx::BluetoothDevice device(const std::wstring& name) {
        const auto now=bluetooth.snapshot();
        for(const auto& d:now->devices)if(d.name==name)return d;
        return {};
    }
    dx::BluetoothRows rows() {return dx::bluetoothRows(*bluetooth.snapshot());}
};
const dx::ListRow* rowOf(const dx::BluetoothRows& page,const std::wstring& name) {
    for(const auto& row:page.rows)if(row.name.find(name)!=std::wstring::npos)return &row;
    return nullptr;
}
bool ready(const dx::BluetoothSnapshot& s) {return s.state==BluetoothState::ready;}
std::shared_ptr<bluetoothfake::Room> desk() {
    auto room=std::make_shared<bluetoothfake::Room>();
    room->paired={{L"m",L"{1}",L"Mouse",BluetoothKind::mouse,true,false,false,-1},
        {L"h-le",L"{2}",L"",BluetoothKind::other,true,true,false,80},{L"h",L"{2}",L"Headphones",BluetoothKind::audio,true,true,false,-1},
        {L"k",L"",L"Keyboard",BluetoothKind::keyboard,true,true,false,-1}};
    room->around={{L"p",L"{3}",L"Phone",BluetoothKind::phone,false,false,true,-1},{L"x",L"{4}",L"",BluetoothKind::other,false,false,true,-1},
        {L"b",L"{5}",L"Busy",BluetoothKind::other,false,false,false,-1}};
    return room;
}

void lists() {
    auto room=desk();
    Page page(room);
    check(page.until(ready),"the devices are read");
    const auto now=page.bluetooth.snapshot();
    check(now->devices.size()==3,"both halves of a device are one");
    check(now->devices[0].name==L"Headphones"&&now->devices[0].battery==80&&now->devices[0].kind==BluetoothKind::audio,"with what either half tells");
    check(now->devices[1].name==L"Keyboard"&&now->devices[2].name==L"Mouse","the connected ones come first, by name");
    const auto rows=page.rows();
    check(rowOf(rows,L"Headphones")->detail==L"電池 80%"&&rowOf(rows,L"Headphones")->current,"the battery shows");
    check(rowOf(rows,L"Keyboard")->detail==L"接続済み","a device without a battery only is connected");
    check(rowOf(rows,L"Mouse")->detail==L"未接続"&&rowOf(rows,L"Mouse")->action.empty(),"no button for what Windows cannot do");
    check(rowOf(rows,L"Windows の設定")!=nullptr,"which is told");
    check(room->searches==0&&!rowOf(rows,L"見つかった機器"),"nothing is searched for by itself");
    room->change([](bluetoothfake::Room& r){r.paired[0].connected=true;});
    check(page.until([&](const auto&){return page.device(L"Mouse").connected;}),"a device that connects moves up by itself");
    const int reads=room->reads;
    Sleep(500);
    check(room->reads==reads,"nothing is asked while nothing changes");
    for(int i=0;i<200;++i)room->change([](bluetoothfake::Room&){});
    Sleep(400);
    check(room->reads<reads+12,"a burst of events is read together");
    room->change([](bluetoothfake::Room& r){r.radio=dx::BluetoothRadio::off;});
    check(page.until([](const auto& s){return s.state==BluetoothState::off&&s.devices.empty();})&&!page.rows().empty.empty(),"the radio goes off");
    room->change([](bluetoothfake::Room& r){r.radio=dx::BluetoothRadio::none;});
    check(page.until([](const auto& s){return s.state==BluetoothState::noAdapter;}),"the adapter goes");
    room->change([](bluetoothfake::Room& r){r.radio=dx::BluetoothRadio::on;r.paired.clear();});
    check(page.until(ready)&&rowOf(page.rows(),L"ペアリング済みの機器はありません"),"none paired is told");
}

void pairs() {
    auto room=desk();
    Page page(room);
    check(page.until(ready),"the devices are read");
    page.bluetooth.search(true);
    check(page.until([](const auto& s){return s.looked&&!s.searching&&s.devices.size()==5;}),"a search finds those with a name");
    auto rows=page.rows();
    check(rowOf(rows,L"Phone")->action==L"ペアリング","one that can be paired has the button");
    check(rowOf(rows,L"Busy")->action.empty()&&!rowOf(rows,L"Busy")->detail.empty(),"one that cannot has none");
    page.bluetooth.pair(page.device(L"Mouse").key);page.bluetooth.pair(page.device(L"Busy").key);
    Sleep(200);
    check(room->pairs==0,"neither a paired one nor one that cannot is tried");
    // Failures.
    const auto phone=page.device(L"Phone").key;
    room->refuse=L"機器の認証に失敗しました";
    page.bluetooth.pair(phone);
    check(page.until([&](const auto& s){return s.failed==phone;})&&rowOf(page.rows(),L"認証に失敗"),"a failure is told");
    check(!page.device(L"Phone").pairing,"and nothing seems to go on");
    room->refuse.clear();room->pairError=E_ACCESSDENIED;
    page.bluetooth.pair(phone);
    check(page.until([](const auto& s){return s.failure.find(L"始められません")!=std::wstring::npos;}),"a call that fails is told");
    room->pairError=S_OK;room->silent=true;
    page.bluetooth.pair(phone);
    check(page.until([&](const auto& s){return page.device(L"Phone").pairing&&s.failure.empty();}),"pairing shows while it lasts");
    check(rowOf(page.rows(),L"Phone")->action==L"中止","with a way out");
    page.bluetooth.stopPairing();
    check(page.until([&](const auto&){return !page.device(L"Phone").pairing;})&&room->gaveUp==1,"which stops it");
    room->change([](bluetoothfake::Room&){},{dx::BluetoothNews::failed,L"p",{},false,L"late"});
    Sleep(200);
    check(page.bluetooth.snapshot()->failure.empty(),"what a stopped one still says is not told");
    // Numbers.
    room->silent=false;room->pin=L"123456";
    page.bluetooth.pair(phone);
    check(page.until([](const auto& s){return s.pin==L"123456"&&!s.answer;})&&rowOf(page.rows(),L"123456 を入力"),"a number to type on the device shows");
    page.bluetooth.answer(true);
    Sleep(150);
    check(room->yes==0,"and has no answer to give");
    page.bluetooth.stopPairing();
    check(page.until([](const auto& s){return s.pin.empty();}),"and goes with the pairing");
    room->answer=true;
    page.bluetooth.pair(phone);
    check(page.until([](const auto& s){return s.answer;})&&rowOf(page.rows(),L"番号 123456")->action==L"同じ番号","a number to compare asks");
    {
        auto later=page.rows().rows;
        const auto shown=*rowOf(page.rows(),L"番号 123456");
        check(dx::stillOffered(later,shown),"the number on the screen can be confirmed");
        for(auto& row:later)if(row.key==dx::samePinRow)row.name=L"番号 654321 が機器にも出ていますか";
        check(!dx::stillOffered(later,shown),"another number is not confirmed unseen");
    }
    check(!page.device(L"Phone").paired,"and nothing is paired before the answer");
    page.bluetooth.answer(true);
    check(page.until([&](const auto& s){const auto d=page.device(L"Phone");return d.paired&&d.connected&&!d.pairing&&s.pin.empty();})&&room->yes==1,"the answer pairs it");
}

void ends() {
    {
        auto room=desk();room->holdSearch=true;
        Page page(room);
        check(page.until(ready),"the devices are read");
        page.bluetooth.search(true);
        check(page.until([](const auto& s){return s.searching;}),"a search shows while it lasts");
        page.bluetooth.search(false);
        check(page.until([](const auto& s){return !s.searching&&s.devices.size()==5;})&&room->stops==1,"it can be stopped, and what was found stays");
    }
    for(const bool lasting:{true,false}){
        auto room=desk();room->holdSearch=lasting;
        Page page(room);
        check(page.until(ready),"the devices are read");
        page.bluetooth.search(true);
        check(page.until([&](const auto& s){return s.looked&&s.searching==lasting;}),"a search is on, or has had its round");
        room->change([](bluetoothfake::Room& r){r.radio=dx::BluetoothRadio::off;});
        check(page.until([](const auto& s){return s.state==BluetoothState::off&&!s.looked;})&&room->stops==1,"it ends with the radio");
        room->change([](bluetoothfake::Room& r){r.radio=dx::BluetoothRadio::on;});
        check(page.until([](const auto& s){return s.state==BluetoothState::ready&&!s.looked;})&&room->stops==1&&room->searches==1,
            "and does not come back with it");
    }
    {
        auto room=desk();room->openError=E_FAIL;
        Page page(room);
        check(page.until([](const auto& s){return s.state==BluetoothState::failed;})&&!page.rows().empty.empty(),"no access to Bluetooth is told");
    }
    {
        auto room=desk();room->listError=E_FAIL;
        Page page(room);
        check(page.until([](const auto& s){return s.state==BluetoothState::failed;}),"a list that cannot be read as well");
        room->change([](bluetoothfake::Room& r){r.listError=S_OK;});
        check(page.until(ready),"and comes back");
    }
    auto room=desk();
    HWND window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    dx::Bluetooth bluetooth;
    for(int i=0;i<60;++i){
        bluetooth.open(window,WM_APP,bluetoothfake::over(room));
        if(i%3)Sleep(static_cast<DWORD>(i%7));
        bluetooth.search(true);
        bluetooth.close();
    }
    // Some of them have not even begun. None may be left when the program ends.
    check(bluetooth.finish(20000)&&room->sources==0,"every worker leaves");
    check(bluetooth.finish(0),"and nothing is left to wait for");
    DestroyWindow(window);
}

void kinds() {
    using dx::bluetoothKind;using dx::bluetoothAppearance;
    static_assert(bluetoothKind(4,6)==BluetoothKind::audio&&bluetoothKind(2,3)==BluetoothKind::phone&&bluetoothKind(1,3)==BluetoothKind::computer);
    static_assert(bluetoothKind(5,16)==BluetoothKind::keyboard&&bluetoothKind(5,32)==BluetoothKind::mouse&&bluetoothKind(5,2)==BluetoothKind::gamepad);
    static_assert(bluetoothKind(-1,-1)==BluetoothKind::other&&bluetoothAppearance(15,2)==BluetoothKind::mouse&&bluetoothAppearance(37,1)==BluetoothKind::audio);
    // A name Windows does not know would make every search for devices fail.
    for(const auto* name:{L"System.Devices.Aep.ContainerId",L"System.Devices.Aep.IsConnected",L"System.Devices.Aep.Bluetooth.Cod.Major",
        L"System.Devices.Aep.Bluetooth.Cod.Minor",L"System.Devices.Aep.Bluetooth.Le.Appearance.Category",
        L"System.Devices.Aep.Bluetooth.Le.Appearance.Subcategory",L"System.Devices.BatteryLife"}){
        PROPERTYKEY key{};
        if(FAILED(PSGetPropertyKeyFromName(name,&key))){++failures;std::printf("FAIL unknown property %ls\n",name);}
    }
}

// As Windows gives them: the class of a device is a UInt16, its battery a UInt8.
void numbers() {
    using winrt::Windows::Foundation::PropertyValue;
    check(dx::bluetoothNumber(PropertyValue::CreateUInt8(80))==80,"a battery is read");
    check(dx::bluetoothNumber(PropertyValue::CreateUInt16(4))==4,"the class of a device is read");
    check(dx::bluetoothNumber(PropertyValue::CreateInt32(37))==37,"and a wider number");
    check(dx::bluetoothNumber(nullptr)==-1,"a missing property is no number");
    check(dx::bluetoothNumber(PropertyValue::CreateString(L"none"))==-1&&
        dx::bluetoothNumber(PropertyValue::CreateGuid({}))==-1,"nor is a text or an identifier");
}
void real() {
    // Without an adapter the real source must say so, and neither fail nor hang.
    HWND window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    dx::Bluetooth bluetooth;
    bluetooth.open(window,WM_APP);
    const auto start=GetTickCount64();
    while(bluetooth.snapshot()->state==BluetoothState::loading&&GetTickCount64()-start<15000)Sleep(10);
    const auto now=bluetooth.snapshot();
    std::printf("state=%d error=%08lx devices=%zu after %llu ms\n",static_cast<int>(now->state),static_cast<unsigned long>(now->error),now->devices.size(),GetTickCount64()-start);
    if(now->state==BluetoothState::ready){
        bluetooth.search(true);Sleep(12000);
        for(const auto& d:bluetooth.snapshot()->devices)std::printf("device kind=%d paired=%d connected=%d pairable=%d battery=%d\n",static_cast<int>(d.kind),d.paired,d.connected,d.pairable,d.battery);
    }
    bluetooth.close();
    Sleep(500);
    DestroyWindow(window);
}
}

int wmain(int argc,wchar_t** argv) {
    if(argc>1&&std::wstring_view(argv[1])==L"--devices"){real();return 0;}
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    kinds();numbers();lists();pairs();ends();
    std::printf("%d failures\n",failures);
    return failures?1:0;
}
