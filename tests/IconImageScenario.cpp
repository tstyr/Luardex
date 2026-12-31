#include "graphics/icon_images.h"
#include "app/tool/launcher_icons.h"
#include <atomic>
#include <cstdio>
#include <objbase.h>
#include <psapi.h>
#include <thread>
#include <type_traits>

namespace {
// How far two pictures are apart: steps of 255 for each channel, on average.
double apart(const dx::DockImages::Image& a,const dx::DockImages::Image& b) {
    if(!EqualRect(&a.visible,&b.visible)||!a.pixels!=!b.pixels)return 255;
    const auto size=dx::DockImages::bytes(a);
    unsigned long long sum=0;
    for(size_t at=0;at<size;++at)sum+=std::abs(a.pixels[at]-b.pixels[at]);
    return size?static_cast<double>(sum)/size:0;
}
// The same icon, as far as anyone can see. The shell gives it from its file or from its cache on the disk, which
// Windows empties at times, and the two were rounded differently: up to 2.3 steps apart, on an icon of 48 pixels.
bool alike(const dx::DockImages::Image& a,const dx::DockImages::Image& b) { return apart(a,b)<=5; }
// The pictures of many programs, loaded by one thread and then by four at once. The shell's own list of large
// icons is emptied behind each load: no thread may get the picture of another program for that, and the list
// must not hold what has been read.
int loadTogether(const std::wstring& folder) {
    const auto held=[]{
        PROCESS_MEMORY_COUNTERS_EX counters{sizeof(counters)};
        GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),sizeof(counters));
        return counters.PrivateUsage/1048576.;
    };
    std::vector<std::wstring> files;
    std::error_code error;
    for(const auto& entry:std::filesystem::directory_iterator(folder,std::filesystem::directory_options::skip_permission_denied,error))
        if(files.size()<90&&entry.path().extension()==L".exe")files.push_back(entry.path().wstring());
    // One of each kind is kept, and for every file which kind it is: most programs of Windows have the same icon.
    std::vector<dx::DockImages::Image> kinds;
    std::vector<size_t> kindOf;
    const double before=held();
    {
        dx::DockImages images;
        for(const auto& file:files){
            auto image=images.load(file);
            size_t kind=0;
            while(kind<kinds.size()&&!alike(kinds[kind],image))++kind;
            if(kind==kinds.size())kinds.push_back(std::move(image));
            kindOf.push_back(kind);
        }
    }
    size_t ours=0;
    for(const auto& kind:kinds)ours+=dx::DockImages::bytes(kind);
    const double grown=held()-before-ours/1048576.;
    std::atomic<int> wrong{};
    std::vector<std::thread> loaders;
    for(size_t loader=0;loader<4;++loader)loaders.emplace_back([&,loader]{
        const bool joined=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        {
            dx::DockImages images;
            for(int round=0;round<2;++round)for(size_t at=0;at<files.size();++at){
                const auto which=(at*(loader+1)+round)%files.size();
                if(!alike(images.load(files[which]),kinds[kindOf[which]]))++wrong;
            }
        }
        if(joined)CoUninitialize();
    });
    for(auto& loader:loaders)loader.join();
    // A quarter of a megabyte for every different icon is what the list of the shell would hold.
    const double kept=kinds.size()*.25;
    std::printf("loading together: %zu files, %zu pictures, %d wrong; %.2f MB more after one round, %.2f MB if the shell kept them; %u not let go\n",
        files.size(),kinds.size(),wrong.load(),grown,kept,dx::DockImages::listFailures());
    if(wrong||dx::DockImages::listFailures())return 1;
#ifdef __SANITIZE_ADDRESS__
    return 0; // It holds on to what is given back for a while, so the growth says nothing.
#else
    return kinds.size()>=12&&grown>kept*.5?1:0;
#endif
}
}

// A late mixer worker can both load and release an icon outside the UI's GDI+ lifetime.
int main() {
    static_assert(std::is_same_v<decltype(dx::DockImages::Image::pixels),std::unique_ptr<BYTE[]>>);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows,MAX_PATH);
    std::vector<dx::DockImages::Image> loaded;
    std::vector<std::wstring> loadedPaths;
    int failures=0;
    for(const wchar_t* name:{L"\\explorer.exe",L"\\System32\\cmd.exe",L"\\System32\\notepad.exe"}){
        const auto fullPath=std::wstring(windows)+name;
        auto image=dx::DockImages{}.load(fullPath);
        if(!image.pixels)continue;
        const int w=dx::width(image.visible),h=dx::height(image.visible);
        std::printf("%ls: held %d x %d\n",name,w,h);
        if(w<=0||h<=0||w>128||h>128)++failures;
        const auto fresh=dx::DockImages{}.loadFresh(fullPath);
        if(!fresh.pixels||dx::width(fresh.visible)>128||dx::height(fresh.visible)>128)++failures;
        // On request an icon comes larger than the size that is kept, for a picture that is drawn that large:
        // never above what was asked for, and never smaller than the kept one.
        for(const int side:{144,256}){
            const auto large=dx::DockImages{}.load(fullPath,side);
            const int lw=dx::width(large.visible),lh=dx::height(large.visible);
            std::printf("%ls: at %d held %d x %d\n",name,side,lw,lh);
            if(!large.pixels||lw>side||lh>side||std::max(lw,lh)<std::max(w,h))++failures;
        }
        loaded.push_back(std::move(image));
        loadedPaths.push_back(fullPath);
    }
    if(dx::DockImages{}.loadFresh(std::wstring(windows)+L"\\no such file.exe").pixels)++failures;
    if(loaded.size()>=2&&!alike(loaded[0],loaded[1])){
        wchar_t tempDir[MAX_PATH]{};
        if(GetTempPathW(MAX_PATH,tempDir)){
            const auto tempExe=std::filesystem::path(tempDir)/
                (L"luardex_icon_fresh_"+std::to_wstring(GetCurrentProcessId())+L"_"+std::to_wstring(GetTickCount64())+L".exe");
            dx::DockImages images;
            if(CopyFileW(loadedPaths[0].c_str(),tempExe.c_str(),FALSE)){
                const auto first=images.loadFresh(tempExe.wstring());
                if(CopyFileW(loadedPaths[1].c_str(),tempExe.c_str(),FALSE)){
                    const auto second=images.loadFresh(tempExe.wstring());
                    const bool changed=first.pixels&&second.pixels&&!alike(first,second);
                    std::printf("loadFresh in-place replace: changed=%d\n",changed?1:0);
                    if(!changed)++failures;
                }else ++failures;
                std::error_code ec;
                std::filesystem::remove(tempExe,ec);
            }else ++failures;
        }
    }
    failures+=loadTogether(std::wstring(windows)+L"\\System32");
    // 192 kept icons of 128 pixels are 12.6 MB at most. A larger kept size has to be weighed against the idle target.
    static_assert(dx::DockImages::keptSide==128);
    {
        // The loader of the launcher: asked from here, loaded on its own thread, taken once.
        const UINT ready=WM_APP+1;
        const HWND owner=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
        dx::launcher::SharpIcons icons;
        icons.attach(owner,ready);
        const auto notepad=std::wstring(windows)+L"\\System32\\notepad.exe",missing=std::wstring(windows)+L"\\no such file.exe";
        if(!owner||!icons.ask(notepad,144)||!icons.ask(missing,144)||icons.ask(L"",144)||icons.ask(notepad,0))++failures;
        std::vector<dx::launcher::SharpIcons::Icon> taken;
        const auto until=GetTickCount64()+20000;
        while(taken.size()<2&&GetTickCount64()<until){
            MSG msg{};
            if(MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT)!=WAIT_OBJECT_0)continue;
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
                if(msg.hwnd==owner&&msg.message==ready)for(auto& icon:icons.take())taken.push_back(std::move(icon));
                else DispatchMessageW(&msg);
            }
        }
        bool found=false,blank=false;
        for(const auto& icon:taken){
            const int side=std::max(dx::width(icon.image.visible),dx::height(icon.image.visible));
            if(icon.target==notepad)found=icon.side==144&&icon.image.pixels&&side<=144&&side>0;
            if(icon.target==missing)blank=true; // Answered also where nothing could be loaded.
        }
        std::printf("launcher loader: %zu answers, notepad %d, missing file answered %d\n",taken.size(),found?1:0,blank?1:0);
        if(taken.size()!=2||!found||!blank||!icons.take().empty())++failures;
        // What is cancelled is neither loaded nor handed over later.
        icons.ask(notepad,144);
        icons.cancel();
        Sleep(300);
        if(!icons.take().empty())++failures;
        if(owner)DestroyWindow(owner);
    }
    CoUninitialize();
    {
        // A picture made smaller: the mean of what each pixel covers, in the same shape.
        const auto make=[](int w,int h,auto&& colour){
            dx::DockImages::Image image{std::make_unique<BYTE[]>(static_cast<size_t>(w)*h*4),{0,0,w,h},0};
            for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                const DWORD value=colour(x,y);
                std::memcpy(image.pixels.get()+(static_cast<size_t>(y)*w+x)*4,&value,4);
            }
            return image;
        };
        const auto pixel=[](const dx::DockImages::Image& image,int x,int y){
            DWORD value{};
            std::memcpy(&value,image.pixels.get()+(static_cast<size_t>(y)*dx::width(image.visible)+x)*4,4);
            return value;
        };
        const auto plain=make(128,96,[](int,int){return 0x80402010u;});
        const auto half=dx::DockImages::reduced(plain,64);
        if(!half.pixels||dx::width(half.visible)!=64||dx::height(half.visible)!=48||pixel(half,0,0)!=0x80402010u||
            pixel(half,63,47)!=0x80402010u||dx::DockImages::bytes(half)!=64*48*4)++failures;
        // Left half opaque white, right half clear: the pixel across the border is half of each.
        const auto split=make(100,100,[](int x,int){return x<50?0xFFFFFFFFu:0u;});
        const auto third=dx::DockImages::reduced(split,33);
        const auto across=third.pixels?pixel(third,16,10):0;
        std::printf("reduced: %d x %d, border pixel %08lX\n",dx::width(third.visible),dx::height(third.visible),static_cast<unsigned long>(across));
        if(!third.pixels||dx::width(third.visible)!=33||pixel(third,0,0)!=0xFFFFFFFFu||pixel(third,32,32)!=0u||
            (across>>24)<100||(across>>24)>160||(across&255)>(across>>24))++failures;
        if(dx::DockImages::reduced(plain,128).pixels||dx::DockImages::reduced(plain,400).pixels||dx::DockImages::reduced({},64).pixels)++failures;

        // The icons of the pages: each at the size it is wanted, within a budget, and packed at rest.
        using dx::launcher::IconShelf;
        IconShelf shelf;
        const auto check=[&](bool holds,const char* what){if(!holds){++failures;std::fprintf(stderr,"shelf: %s\n",what);}};
        const auto large=std::make_shared<const dx::DockImages::Image>(make(128,128,[](int,int){return 0xFF336699u;}));
        const auto blank=std::make_shared<const dx::DockImages::Image>();
        const size_t one=72*72*4,budget=3*one,plenty=size_t{1}<<24;
        shelf.put(L"a",large,72,budget);
        check(shelf.count()==1&&shelf.bytes()==one&&shelf.side(L"a")==72&&shelf.find(L"a")&&dx::width(shelf.find(L"a")->visible)==72,"one icon at its size");
        shelf.put(L"a",large,20,budget);
        check(shelf.side(L"a")==72&&shelf.bytes()==one,"wanted smaller as well, the larger one serves");
        shelf.put(L"none",blank,72,budget);
        check(shelf.side(L"none")==72&&shelf.find(L"none")&&!shelf.find(L"none")->pixels&&shelf.bytes()==one,"an icon that is not there is remembered, without bytes");
        shelf.put(L"a",blank,128,budget);
        check(shelf.side(L"a")==72&&shelf.find(L"a")->pixels,"a failure does not replace an icon that is there");
        shelf.put(L"b",large,72,budget);
        shelf.put(L"c",large,72,budget);
        shelf.find(L"a"); // Used: the next one that makes way is b.
        check(!shelf.packedBytes(),"nothing is packed while there is room");
        shelf.put(L"d",large,72,budget);
        check(shelf.packedBytes()&&shelf.bytes()-shelf.packedBytes()==budget,"an icon that makes way is packed");
        check(shelf.side(L"a")&&shelf.side(L"b")&&shelf.side(L"c")&&shelf.side(L"d"),"and none has to be loaded again");
        shelf.put(L"huge",large,128,one);
        check(shelf.side(L"huge")==128&&shelf.bytes()-shelf.packedBytes()==128*128*4,"more than the budget alone stays, the others make way");

        // A lower display scale can shrink the budget without replacing any of the pictures.
        shelf.clear();
        for(const auto name:{L"a",L"b",L"c"})shelf.put(name,large,72,budget);
        shelf.put(L"a",large,20,one);
        check(shelf.side(L"a")==72&&shelf.bytes()-shelf.packedBytes()==one&&shelf.packedBytes()<=one/IconShelf::packedShare,
            "a cache hit still applies a smaller budget");

        // Pictures that are not alike, as icons are: each comes back from being packed as it was.
        const auto drawn=[&](unsigned seed){return std::make_shared<const dx::DockImages::Image>(make(108,96,[=](int x,int y){
            const DWORD alpha=x<12||x>=96||y<8?0u:255u,part=alpha?(x/12*seed*7+y)&255:0;
            return alpha<<24|part<<16|(part/2)<<8|alpha;
        }));};
        shelf.clear();
        check(!shelf.count()&&!shelf.bytes(),"cleared");
        std::vector<IconShelf::Picture> pictures;
        std::vector<std::wstring> names;
        for(unsigned at=0;at<60;++at){
            pictures.push_back(drawn(at+1));names.push_back(L"icon"+std::to_wstring(at));
            shelf.put(names.back(),pictures.back(),108,plenty);
        }
        shelf.put(L"none",blank,108,plenty);
        const auto open=shelf.bytes();
        int parts=1;
        while(!shelf.rest({{L"icon0",108},{L"none",108},{L"missing",108}},plenty,24)&&parts<20)++parts;
        std::printf("shelf at rest: %zu icons, %zu bytes of %zu, in %d parts\n",shelf.count(),shelf.bytes(),open,parts);
        check(parts==3,"packed a part at a time");
        check(shelf.count()==60&&shelf.bytes()==shelf.packedBytes()&&shelf.bytes()<open/2,"at rest every icon is there, packed");
        check(!shelf.side(L"none")&&!shelf.find(L"none"),"one that could not be loaded is asked for again");
        for(size_t at=0;at<names.size();++at){
            const auto* back=shelf.find(names[at]);
            check(shelf.side(names[at])==108&&back&&apart(*back,*pictures[at])==0,"an icon comes back as it was");
        }
        const auto packed=shelf.packedBytes();
        check(shelf.bytes()==open+packed,"opened again, both forms are there");
        check(shelf.rest({},plenty)&&shelf.packedBytes()==packed&&shelf.bytes()==packed,"packed once and not at every closing");
        shelf.put(names[1],large,128,plenty);
        check(shelf.side(names[1])==128&&dx::width(shelf.find(names[1])->visible)==128&&shelf.packedBytes()<packed,"a larger one replaces the packed one");

        // Noise cannot be packed smaller. The store keeps its limit, and what the launcher shows first goes last.
        const auto noise=[&](unsigned seed){return std::make_shared<const dx::DockImages::Image>(make(72,72,[state=seed*2654435761u+1](int,int)mutable{
            state^=state<<13;state^=state>>17;state^=state<<5;return static_cast<DWORD>(state);
        }));};
        shelf.clear();
        for(unsigned at=0;at<20;++at)shelf.put(names[at],noise(at+1),72,plenty);
        const size_t room=12*one; // A third of it for packed ones: three, as they take a little more than before.
        check(shelf.rest({{names[2],72},{names[5],72}},room),"all at once where nothing limits it");
        std::printf("noise at rest: %zu icons, %zu bytes\n",shelf.count(),shelf.bytes());
        check(shelf.bytes()<=room/IconShelf::packedShare&&shelf.count()==3&&shelf.side(names[2])&&shelf.side(names[5]),"the limit at rest");
        shelf.put(names[2],blank,20,one);
        check(shelf.bytes()==one&&!shelf.packedBytes()&&shelf.count()==1&&shelf.side(names[2])==72&&
            shelf.find(names[2])&&apart(*shelf.find(names[2]),*noise(3))==0,
            "an oversized packed hit keeps its pixels after the budget shrinks");
        // A search has shown files, after the pages: closed, they go. The first page stays when more come after it.
        shelf.clear();
        for(unsigned at=0;at<20;++at)shelf.put(names[at],noise(at+1),72,plenty);
        for(unsigned at=0;at<20;++at)shelf.put(L"file"+std::to_wstring(at),noise(at+30),72,plenty);
        const std::vector<IconShelf::Want> page{{names[0],72},{names[1],72}};
        shelf.retain([](const std::wstring& target){return target.starts_with(L"icon");},page);
        check(shelf.count()==20&&shelf.bytes()==20*one&&!shelf.side(L"file0")&&shelf.side(names[19]),"what only a search has shown goes");
        shelf.put(names[20],noise(21),72,room);
        check(shelf.rest(page,room)&&shelf.count()==3&&shelf.side(names[0])&&shelf.side(names[1]),"the first page stays for what is put after it");
        shelf.clear();
        for(unsigned at=0;at<40;++at){
            shelf.put(names[at],noise(at+1),72,budget);
            check(shelf.bytes()<=budget+budget/IconShelf::packedShare&&shelf.side(names[at])==72,"the limit while open");
            if(const auto* seen=shelf.find(names[at/2]);seen&&seen->pixels)check(apart(*seen,*noise(at/2+1))==0,"no icon gets the pixels of another");
        }

        // What is asked for when the loaders have room: every missing icon once, however many times it is tried.
        std::vector<std::wstring> wanted;
        for(int at=0;at<315;++at)wanted.push_back(L"icon"+std::to_wstring(at));
        std::unordered_set<std::wstring> asked,held;
        size_t rounds=0,requests=0;
        for(;rounds<100;++rounds){
            const auto next=dx::launcher::iconsToAsk(wanted,asked,96,[&](const std::wstring& target){return held.contains(target);});
            if(next.empty())break;
            requests+=next.size();
            // Only 192 are kept: every arrival beyond that pushes an older one out.
            for(const auto& target:next){held.insert(target);if(held.size()>192)held.erase(held.begin());}
        }
        std::printf("asking for 315 icons with room for 192: %zu rounds, %zu requests\n",rounds,requests);
        if(rounds!=4||requests!=315)++failures;
        asked.clear(); // The page is shown again: what is missing is asked for once more, and no more.
        if(dx::launcher::iconsToAsk(wanted,asked,96,[&](const std::wstring& target){return held.contains(target);}).size()!=96)++failures;
        if(dx::launcher::SharpIcons::sideFor(300)!=256||dx::launcher::SharpIcons::sideFor(144)!=144)++failures;
    }
    {
        // Before the launcher opens for the first time: its first pages are asked for a few icons at a time.
        const auto check=[&](bool holds,const char* what){if(!holds){++failures;std::fprintf(stderr,"ahead: %s\n",what);}};
        using dx::launcher::IconsAhead;
        using Want=dx::launcher::IconShelf::Want;
        std::unordered_map<std::wstring,int> held{{L"first",72},{L"small",20}};
        const auto has=[&](const Want& want){const auto found=held.find(want.target);return found!=held.end()&&found->second>=want.side;};
        const std::vector<Want> pages{{L"first",72},{L"small",72},{L"twice",20},{L"twice",72},{L"a",72},{L"b",72},{L"c",72},{L"beyond",72}};
        IconsAhead ahead;
        ahead.look(5,2); // The catalog still brings its own.
        check(!ahead.over()&&!ahead.planned()&&ahead.next(2,has).empty(),"nothing is asked for before there is a plan");
        ahead.plan(pages,6);
        check(ahead.next(3,has)==std::vector<std::wstring>{L"small",L"twice",L"a"},"in the order of the pages, and only what is not there as large as it is needed");
        ahead.look(3,2);
        check(!ahead.over(),"what was asked for is waited for");
        held[L"small"]=held[L"twice"]=72;
        check(ahead.next(1,has)==std::vector<std::wstring>{L"b"}&&ahead.next(3,has)==std::vector<std::wstring>{L"c"},"no more than there is room for, each once, and no more in all than the shelf holds");
        ahead.look(1,6);
        check(!ahead.over()&&ahead.asked()==5,"the last one is waited for");
        ahead.look(0,6); // It could not be read, or has been packed already.
        check(ahead.over()&&ahead.next(3,has).empty(),"it ends when the loaders have nothing left");

        IconsAhead stuck;
        stuck.plan({{L"gone",72},{L"never",72}},160);
        stuck.next(1,has);
        for(int look=0;look<IconsAhead::stillMost;++look)stuck.look(1,7);
        check(!stuck.over(),"a slow drive has time");
        stuck.look(1,8); // Something else has come: the loaders are at work.
        for(int look=0;look<IconsAhead::stillMost-1;++look)stuck.look(1,8);
        check(!stuck.over(),"an icon that came starts the wait anew");
        stuck.look(1,8);
        check(stuck.over(),"loaders that bring nothing any more end it");

        IconsAhead changed;
        changed.plan(pages,160);
        changed.next(3,has);
        changed.forget();
        check(!changed.planned()&&!changed.over(),"a window that opens ends the plan, not the loading ahead");
        changed.plan({{L"first",72}},160);
        check(changed.next(3,has).empty(),"what is there is not asked for");
        changed.look(0,7);
        check(changed.over(),"nothing more to load ends it at once");
        changed.again();
        changed.plan({{L"first",108}},160); // Larger tiles have been chosen.
        check(!changed.over()&&changed.next(3,has)==std::vector<std::wstring>{L"first"}&&changed.asked()==1,"the settings start it anew");
    }
    if(loaded.empty()){std::puts("no icon could be loaded");return 1;}

    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput input;
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)return 1;
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=CreateBitmap(64,64,1,32,nullptr);
    auto old=SelectObject(dc,bitmap);
    for(const auto& image:loaded)
        if(!old||!dx::DockImages::draw(dc,{0,0,64,64},image))++failures;
    SelectObject(dc,old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    Gdiplus::GdiplusShutdown(token);
    loaded.clear();
    return failures?1:0;
}
