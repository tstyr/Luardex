// The worker that watches the wireless networks, over made-up ones, and the rows made of its snapshots.
// --devices tells what this computer has, without names.
#include "WifiFakes.h"
#include "app/panels/network_rows.h"
#include <wlanapi.h>
#include <cstdio>
#include <thread>

namespace dx { void log(std::wstring_view text) {std::printf("log: %ls\n",std::wstring(text).c_str());} }

namespace {
std::atomic<int> failures=0;
bool check(bool ok,const char* what) {
    if(!ok){++failures;std::printf("FAIL %s\n",what);}
    return ok;
}
// Only a failure waits this long: a busy computer can keep a thread from running for seconds.
constexpr DWORD patience=20000;
struct Page {
    HWND window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    dx::Wifi wifi;
    explicit Page(const std::shared_ptr<fake::Air>& air){wifi.open(window,WM_APP,fake::over(air));}
    ~Page(){check(wifi.finish(patience),"the worker leaves");DestroyWindow(window);}
    bool read(int line) {
        const auto start=GetTickCount64();
        const bool ok=until([](const auto& s){return s.state==dx::WifiState::ready&&!s.scanning;});
        if(!ok){const auto s=wifi.snapshot();std::printf("line %d: state=%d scanning=%d networks=%zu after %llu ms\n",line,static_cast<int>(s->state),s->scanning,s->networks.size(),GetTickCount64()-start);}
        return ok;
    }
    bool until(const std::function<bool(const dx::WifiSnapshot&)>& what,DWORD limit=patience) {
        for(const auto end=GetTickCount64()+limit;GetTickCount64()<end;Sleep(5))if(what(*wifi.snapshot()))return true;
        return false;
    }
    dx::WifiNetwork network(const std::wstring& name) {
        const auto now=wifi.snapshot();
        for(const auto& n:now->networks)if(n.name==name)return n;
        return {};
    }
};
std::shared_ptr<fake::Air> street() {
    auto air=std::make_shared<fake::Air>();
    air->networks={{"Weak",20,true,L""},{"Home",80,true,L"Home"},{"Cafe",60,false,L""},{"Office",50,true,L"Office"},{"",90,true,L""}};
    air->saved={L"Home",L"Office",L"Far away"};
    air->link={true,false,"Home",L"Home",80};
    return air;
}
const dx::ListRow* rowOf(const dx::NetworkRows& page,const std::wstring& name) {
    for(const auto& row:page.rows)if(row.name==name)return &row;
    return nullptr;
}
bool ready(const dx::WifiSnapshot& s) {return s.state==dx::WifiState::ready&&!s.scanning;}

void lists() {
    {   // Before the first search is over, the page must not tell that there is nothing.
        auto air=street();air->networks.clear();air->saved.clear();air->link={};air->holdScan=true;
        Page page(air);
        bool early=false;
        check(page.until([&](const auto& s){early|=ready(s);return s.scanning&&air->scans==1;}),"the first search shows");
        page.until([&](const auto& s){early|=ready(s);return false;},150);
        check(!early,"nothing is said to be missing before the first search ends");
    }
    auto air=street();
    Page page(air);
    if(!check(page.read(__LINE__),"the networks are read"))return;
    const auto now=page.wifi.snapshot();
    if(!check(now->networks.size()==5,"a saved network appears once, a nameless one not at all"))return;
    check(now->networks[0].name==L"Home"&&now->networks[0].connected,"the joined network comes first");
    check(now->networks[1].name==L"Office"&&now->networks[2].name==L"Cafe"&&now->networks[3].name==L"Weak","then the saved ones and the others from strong to weak");
    check(now->networks[4].name==L"Far away"&&!now->networks[4].inRange&&now->networks[4].saved(),"and the saved ones out of range");
    check(air->scans==1,"opening searches once");
    const auto rows=dx::networkRows(*now);
    for(const auto name:{L"Home",L"Office",L"Weak",L"Cafe",L"Far away"})if(!check(rowOf(rows,name)!=nullptr,"every network has a row"))return;
    check(rowOf(rows,L"Home")->action==L"切断"&&rowOf(rows,L"Home")->current,"the joined one can be left");
    check(rowOf(rows,L"Office")->action==L"接続","a saved one can be joined");
    check(rowOf(rows,L"Weak")->action==L"設定で接続"&&rowOf(rows,L"Weak")->locked,"a new one goes to Windows");
    check(rowOf(rows,L"Cafe")->detail==L"保護なし"&&!rowOf(rows,L"Cafe")->locked,"an open network is told");
    check(rowOf(rows,L"Far away")->action.empty(),"one out of range offers nothing");
    // Changes from elsewhere.
    air->change([](fake::Air& a){a.networks.push_back({"New",70,true,L""});a.link={};});
    check(page.until([&](const auto&){return page.network(L"New").inRange&&!page.network(L"Home").connected;}),"changes arrive by themselves");
    const int reads=air->reads;
    Sleep(500);
    check(air->reads==reads,"nothing is asked while nothing changes");
    air->change([](fake::Air& a){a.adapters[0].radioOn=false;});
    check(page.until([](const auto& s){return s.state==dx::WifiState::off;}),"the radio goes off");
    air->change([](fake::Air& a){a.adapters.clear();});
    check(page.until([](const auto& s){return s.state==dx::WifiState::noAdapter;}),"the adapter goes");
    for(int i=0;i<200;++i)air->change([](fake::Air&){});
    Sleep(400);
    check(air->reads<reads+12,"a burst of events is read together");
}

void joins() {
    auto air=street();
    Page page(air);
    if(!check(page.read(__LINE__),"the networks are read"))return;
    const auto before=dx::networkRows(*page.wifi.snapshot());
    if(!check(rowOf(before,L"Office")!=nullptr,"a saved network has a row"))return;
    const auto shown=*rowOf(before,L"Office");
    check(dx::stillOffered(dx::networkRows(*page.wifi.snapshot()).rows,shown),"a row that did not change can be used");
    page.wifi.connect(page.network(L"Office").key);
    check(page.until([&](const auto&){return page.network(L"Office").connected;}),"a saved network is joined");
    check(!dx::stillOffered(dx::networkRows(*page.wifi.snapshot()).rows,shown),"\"join\" is not taken for \"leave\" once it is joined");
    check(!page.network(L"Home").connected&&air->connects==1,"and the other one left");
    page.wifi.disconnect(page.network(L"Office").key);
    check(page.until([&](const auto&){return !page.network(L"Office").connected;})&&air->disconnects==1,"and left again");
    page.wifi.connect(page.network(L"Weak").key);
    Sleep(200);
    check(air->connects==1,"a network without a profile is not tried");
    // Failures.
    air->refuse=WLAN_REASON_CODE_MSMSEC_PSK_MISMATCH_SUSPECTED;
    page.wifi.connect(page.network(L"Home").key);
    check(page.until([](const auto& s){return s.failure.find(L"パスワード")!=std::wstring::npos;}),"a wrong password is named");
    {
        const auto rows=dx::networkRows(*page.wifi.snapshot());
        bool below=false;
        for(size_t i=1;i<rows.rows.size();++i)below|=rows.rows[i].kind==dx::ListRow::Kind::note&&rows.rows[i-1].name==L"Home";
        check(below,"the failure stands below its network");
    }
    check(!page.network(L"Home").connecting,"and nothing seems to go on");
    air->refuse=WLAN_REASON_CODE_UNKNOWN;
    page.wifi.connect(page.network(L"Home").key);
    check(page.until([](const auto& s){return s.failure==L"理由の説明";}),"other reasons come from Windows");
    air->refuse=0;air->connectError=ERROR_INVALID_PARAMETER;
    page.wifi.connect(page.network(L"Home").key);
    check(page.until([](const auto& s){return s.failure.find(L"始められません")!=std::wstring::npos;}),"a call that fails is told");
    air->connectError=0;
    page.wifi.connect(page.network(L"Home").key);
    check(page.until([&](const auto& s){return page.network(L"Home").connected&&s.failure.empty();}),"success clears the failure");
    air->silent=true;
    page.wifi.connect(page.network(L"Office").key);
    check(page.until([&](const auto&){return page.network(L"Office").connecting;}),"joining shows while it lasts");
    page.wifi.disconnect(page.network(L"Office").key);
    check(page.until([&](const auto&){return !page.network(L"Office").connecting;}),"and can be stopped");
}

void states() {
    {
        auto air=street();air->listError=ERROR_ACCESS_DENIED;air->linkError=ERROR_ACCESS_DENIED;
        Page page(air);
        check(page.until(ready)&&page.wifi.snapshot()->denied,"access denied is a state of its own");
        const auto rows=dx::networkRows(*page.wifi.snapshot());
        check(rowOf(rows,L"近くのネットワークを表示できません")!=nullptr,"and is told");
        bool none=false;
        for(const auto& row:rows.rows)none|=row.key==L"none";
        check(!none,"not as no networks");
        check(rowOf(rows,L"Office")&&rowOf(rows,L"Office")->action==L"接続","saved networks can still be joined");
    }
    {
        auto air=street();air->networks.clear();air->saved.clear();air->link={};
        Page page(air);
        check(page.read(__LINE__),"the networks are read");
        bool none=false;
        for(const auto& row:dx::networkRows(*page.wifi.snapshot()).rows)none|=row.key==L"none";
        const auto now=page.wifi.snapshot();
        if(!none)std::printf("empty street: state=%d scanning=%d networks=%zu reads=%d scans=%d\n",static_cast<int>(now->state),now->scanning,now->networks.size(),air->reads.load(),air->scans.load());
        check(none&&!now->denied,"no networks");
    }
    for(const auto [error,state]:{std::pair<DWORD,dx::WifiState>{ERROR_SERVICE_NOT_ACTIVE,dx::WifiState::noService},
        {ERROR_NOT_ENOUGH_MEMORY,dx::WifiState::failed}}){
        auto air=street();air->openError=error;
        Page page(air);
        check(page.until([&](const auto& s){return s.state==state;}),"a source that does not open");
        check(!dx::networkRows(*page.wifi.snapshot()).empty.empty(),"has words for it");
    }
    { // A fault while it runs is told, and does not end the program.
        auto air=street();
        Page page(air);
        check(page.until(ready),"the networks are shown");
        air->change([](fake::Air& a){a.broken=true;});
        check(page.until([](const auto& s){return s.state==dx::WifiState::failed;}),"a worker that cannot go on says so");
        check(!dx::networkRows(*page.wifi.snapshot()).empty.empty(),"instead of loading for ever");
        for(int i=0;i<2000&&air->sources;++i)Sleep(5);
        check(!air->sources,"and lets go of Windows");
        page.wifi.close();
        air->change([](fake::Air& a){a.broken=false;});
        page.wifi.open(page.window,WM_APP,fake::over(air));
        check(page.until(ready),"opening it again starts afresh");
    }
    {
        auto air=street();air->holdScan=true;
        Page page(air);
        check(page.until([](const auto& s){return s.scanning;}),"a search shows");
        air->change([](fake::Air&){},dx::WifiNews::scanned);
        // Less than the eight seconds after which a search ends by itself: here the word from the driver has to end it.
        check(page.until([](const auto& s){return !s.scanning;},7000),"and ends");
        page.wifi.scan();
        check(page.until([](const auto& s){return s.scanning;})&&air->scans==2,"and starts again when asked");
        check(page.until([](const auto& s){return !s.scanning;}),"and ends without word from the driver");
    }
}

void closing() {
    auto air=street();
    {
        Page page(air);
        for(int i=0;i<60;++i){
            page.wifi.open(page.window,WM_APP,fake::over(air));
            if(i%3)Sleep(static_cast<DWORD>(i%7));
            if(i%2)page.wifi.scan();
            page.wifi.close();
        }
        // Some of them have not even begun. None may be left when the program ends.
        check(page.wifi.finish(20000)&&!air->sources,"every worker lets go of Windows");
        check(page.wifi.finish(0),"and nothing is left to wait for");
    }
    Page page(air);
    check(page.read(__LINE__),"the networks are read");
    page.wifi.close();
    const auto left=air;
    left->change([](fake::Air&){});
    check(page.wifi.snapshot()->state==dx::WifiState::loading,"nothing is kept after closing");
}

void names() {
    check(dx::wifiName("\xE3\x82\xAB\xE3\x83\x95\xE3\x82\xA7")==L"カフェ","UTF-8 names");
    check(!dx::wifiName("\x83\x4A\x83\x74\x83\x46").empty(),"names in another encoding");
    check(dx::wifiName("a\nb")==L"a b","control characters");
    check(dx::wifiBars(100)==3&&dx::wifiBars(60)==2&&dx::wifiBars(20)==1&&dx::wifiBars(0)==0,"bars");
    check(dx::listScrollTo(0,100,150,40)==90&&dx::listScrollTo(200,100,150,40)==150,"scrolling to a row");
    const auto thumb=dx::listThumb(300,400,100,20);
    check(thumb.top+thumb.height==100&&dx::listScrollAtThumb(thumb.top,400,100,20)==300,"the thumb and back");
}
// The overview only watches: no search until the page of the networks asks for one. Waits long, for a busy computer.
void watches() {
    auto air=street();
    const auto window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    {
        dx::Wifi wifi;
        wifi.open(window,WM_APP,fake::over(air),dx::WifiSearch::later);
        const auto until=[&](const auto& what){
            for(const auto end=GetTickCount64()+30000;GetTickCount64()<end;Sleep(5))if(what(*wifi.snapshot()))return true;
            return false;
        };
        check(until([](const auto& s){return s.state==dx::WifiState::ready;}),"the networks are read without a search");
        const auto first=wifi.snapshot();
        check(air->scans==0&&!first->scanning&&first->unsearched,"and none is asked for");
        check(!first->networks.empty()&&first->networks[0].connected,"the joined network is known all the same");
        const int reads=air->reads;
        air->change([](fake::Air&){});
        check(until([&](const auto&){return air->reads>reads;})&&air->scans==0,"a change does not start a search either");
        wifi.scan();
        check(until([&](const auto& s){return air->scans==1&&!s.scanning&&!s.unsearched;}),"one is made when asked");
        check(wifi.finish(30000),"the worker leaves");
    }
    DestroyWindow(window);
    dx::WifiSnapshot early;
    early.state=dx::WifiState::ready;early.unsearched=true;
    const auto page=dx::networkRows(early);
    check(!page.rows.empty()&&page.rows.back().name==L"ネットワークを探しています…","nothing is not said to be missing before a search");
}
}

int wmain(int argc,wchar_t** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);   // What failed is still told when CTest ends a run that takes too long.
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(argc>1&&!wcscmp(argv[1],L"--devices")){
        const auto window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
        dx::Wifi wifi;
        wifi.open(window,WM_APP);
        for(int i=0;i<2000&&(wifi.snapshot()->state==dx::WifiState::loading||wifi.snapshot()->scanning);++i)Sleep(5);
        const auto now=wifi.snapshot();
        int saved=0,joined=0;
        for(const auto& n:now->networks){saved+=n.saved();joined+=n.connected;}
        std::printf("state=%d error=%lu denied=%d networks=%zu saved=%d joined=%d\n",static_cast<int>(now->state),now->error,
            now->denied,now->networks.size(),saved,joined);
        return 0;
    }
    names();
    watches();
    std::thread first(lists),second(joins),third(states);
    closing();
    first.join();second.join();third.join();
    std::printf("%d failures\n",failures.load());
    return failures?1:0;
}
