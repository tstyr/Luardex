// The lists of the wallpaper page and the pictures behind them. Works in a folder of its own.
#include "desktop/video_losses.h"
#include "graphics/thumbnails.h"
#include "services/wallpaper_library.h"
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace dx { void log(std::wstring_view) {} }

namespace {
int failures=0;
void check(bool ok,const char* what) {
    if(!ok){++failures;std::printf("FAIL %s\n",what);}
}
using Paths=std::vector<std::wstring>;

void lists() {
    Paths history{L"C:\\a.jpg",L"C:\\b.jpg"};
    dx::rememberWallpaper(history,L"c:\\B.JPG");
    check(history==Paths{L"c:\\B.JPG",L"C:\\a.jpg"},"the same file in another spelling is one entry");
    dx::rememberWallpaper(history,history[1]);
    check(history==Paths{L"C:\\a.jpg",L"c:\\B.JPG"},"an element of the list itself can be remembered");
    for(int i=0;i<60;++i)dx::rememberWallpaper(history,L"C:\\"+std::to_wstring(i)+L".jpg");
    check(history.size()==dx::wallpaperHistoryMost&&history.front()==L"C:\\59.jpg","the history has a limit");

    Paths gallery,favorites{L"D:\\0.png"};
    for(int i=0;i<200;++i)dx::keepInGallery(gallery,favorites,L"D:\\"+std::to_wstring(i)+L".png",true);
    check(gallery.size()==dx::wallpaperGalleryMost,"the gallery has a limit");
    check(dx::holdsPath(gallery,L"D:\\0.png"),"a favorite is not pushed out of it");
    const auto before=gallery;
    dx::keepInGallery(gallery,favorites,gallery[5],false);
    check(gallery==before,"using a picture leaves its place");
    dx::keepInGallery(gallery,favorites,gallery[5],true);
    check(gallery.front()==before[5]&&gallery.size()==before.size(),"adding it again brings it to the front");
    favorites=gallery;
    dx::keepInGallery(gallery,favorites,L"D:\\new.png",true);
    check(gallery.size()==dx::wallpaperGalleryMost&&gallery.front()==L"D:\\new.png","favorites alone do not go beyond the limit");

    Paths stars;
    for(int i=0;i<200;++i)check(dx::switchFavorite(stars,L"E:\\"+std::to_wstring(i)+L".png")==(i<static_cast<int>(dx::wallpaperGalleryMost)),
        "favorites are refused beyond the limit");
    check(stars.size()==dx::wallpaperGalleryMost,"a refused favorite changes nothing");
    check(dx::switchFavorite(stars,stars[3])&&stars.size()==dx::wallpaperGalleryMost-1&&!dx::holdsPath(stars,L"e:\\3.PNG"),
        "a full list still lets go of one");
    check(dx::switchFavorite(stars,L"E:\\new.png")&&stars.back()==L"E:\\new.png","and takes another in its place");

    Paths twice{L"a",L"B",L"A",L"b",L"c"};
    dx::dropRepeats(twice);
    check(twice==Paths{L"a",L"B",L"c"},"repeats leave");
    check(dx::settledOrder({L"a",L"b",L"c"},{L"c",L"n",L"a"})==Paths{L"n",L"a",L"c"},"what is shown keeps its order");
    check(dx::dropPath(twice,L"A")&&!dx::dropPath(twice,L"A"),"taking out tells whether it was there");
}

void inUse() {
    const std::wstring video=L"C:\\v.mp4",now=L"C:\\now.jpg",chosen=L"C:\\chosen.jpg",none;
    check(dx::wallpaperInUse(video,now,true,chosen)==video,"a video covers the picture");
    check(dx::wallpaperInUse(none,now,true,chosen)==now,"another program may have set the picture");
    check(dx::wallpaperInUse(none,none,false,chosen)==chosen,"the last choice counts until Windows answers");
    check(dx::wallpaperInUse(none,none,true,chosen).empty(),"a plain colour is no picture");
    check(dx::wallpaperSettled(L"c:\\NOW.jpg",now,false,false)&&!dx::wallpaperSettled(chosen,now,false,false),"a picture in use");
    check(dx::wallpaperSettled(video,video,true,true)&&!dx::wallpaperSettled(video,video,true,false),
        "a video that does not play can be chosen again");
}

void trials() {
    dx::VideoTrial trial;
    check(!trial.refused()&&!trial.open(),"nothing was tried");
    trial.begin(L"C:\\b.mp4",L"C:\\a.mp4");
    check(trial.open(),"it is tried");
    check(trial.refused()==L"C:\\a.mp4","the one before comes back");
    check(!trial.open()&&!trial.refused(),"once");
    trial.begin(L"C:\\b.mp4",L"C:\\a.mp4");
    trial.end();
    check(!trial.refused(),"one that has played is kept when it stops later");
    trial.begin(L"C:\\b.mp4",L"C:\\a.mp4");
    trial.begin(L"C:\\c.mp4",L"C:\\b.mp4");
    check(trial.refused()==L"C:\\a.mp4","not the one that was still being tried");
    trial.begin(L"C:\\b.mp4",L"");
    check(trial.refused()==L"","there was none before it");
    trial.begin(L"C:\\b.mp4",L"c:\\B.mp4");
    check(trial.refused()==L"","it is not tried again in its own place");
    trial.begin(L"C:\\b.mp4",L"C:\\a.mp4");
    trial.begin(L"C:\\a.mp4",L"C:\\b.mp4");
    check(trial.interrupted()==L"C:\\a.mp4"&&!trial.open(),"one that has played before stays chosen when the program ends first");
    check(!trial.interrupted()&&!trial.refused(),"nothing is left on trial");
}

void nextOne() {
    const std::vector<std::wstring> offered{L"C:\\a.mp4",L"C:\\b.mp4",L"C:\\c.jpg"};
    const auto after=[&](const wchar_t* shown,const std::vector<std::wstring>& unplayable) {
        const auto* next=dx::wallpaperAfter(offered,shown,unplayable);
        return next?*next:std::wstring();
    };
    check(after(L"c:\\A.mp4",{})==L"C:\\b.mp4"&&after(L"C:\\c.jpg",{})==L"C:\\a.mp4","the next one, going round");
    check(after(L"C:\\a.mp4",{L"c:\\B.mp4"})==L"C:\\c.jpg","past one that cannot be played");
    check(after(L"C:\\other.jpg",{})==L"C:\\a.mp4"&&after(L"",{L"C:\\a.mp4"})==L"C:\\b.mp4","the first one for another picture");
    check(after(L"C:\\a.mp4",{L"C:\\b.mp4",L"C:\\c.jpg"}).empty(),"none is left");
    check(!dx::wallpaperAfter({},L"C:\\a.mp4",{})&&!dx::wallpaperAfter({L"C:\\a.mp4"},L"C:\\a.mp4",{}),"there is no other");
}

void grid() {
    const dx::TileGrid tiles{394,3,8};
    check(tiles.tileWidth()==126&&tiles.content(0)==0&&tiles.content(3)==tiles.tileHeight(),"rows of three");
    check(tiles.content(4)==2*tiles.tileHeight()+8,"a fourth begins a row");
    const auto last=tiles.tile(5);
    check(last.right<=394&&last.top==tiles.tileHeight()+8,"places");
    check(dx::tileStep(0,7,VK_LEFT,3)==0&&dx::tileStep(6,7,VK_RIGHT,3)==6,"ends hold");
    check(dx::tileStep(4,7,VK_DOWN,3)==6&&dx::tileStep(6,7,VK_DOWN,3)==6,"down goes to the last one of a short row");
    check(dx::tileStep(5,7,VK_UP,3)==2&&dx::tileStep(1,7,VK_UP,3)==1,"up");
    check(dx::tileStep(3,7,VK_HOME,3)==0&&dx::tileStep(3,7,VK_END,3)==6,"home and end");
}

void bitmap(const std::filesystem::path& file,int w,int h,COLORREF color) {
    const DWORD row=(static_cast<DWORD>(w)*3+3)/4*4;
    BITMAPFILEHEADER head{0x4d42,sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER)+row*h,0,0,sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER)};
    BITMAPINFOHEADER info{sizeof(info),w,h,1,24};
    std::ofstream out(file,std::ios::binary);
    out.write(reinterpret_cast<const char*>(&head),sizeof(head)).write(reinterpret_cast<const char*>(&info),sizeof(info));
    std::string line(row,'\0');
    for(int x=0;x<w;++x){line[x*3]=static_cast<char>(GetBValue(color));line[x*3+1]=static_cast<char>(GetGValue(color));line[x*3+2]=static_cast<char>(GetRValue(color));}
    for(int y=0;y<h;++y)out.write(line.data(),row);
}
dx::Thumbnails::Look wait(dx::Thumbnails& thumbs,const std::wstring& path,bool wide=false) {
    thumbs.request(path,wide);
    for(int i=0;i<4000&&thumbs.look(path,wide)==dx::Thumbnails::Look::waiting;++i)Sleep(5);
    return thumbs.look(path,wide);
}

void pictures(const std::filesystem::path& folder) {
    using Look=dx::Thumbnails::Look;
    std::filesystem::create_directories(folder);
    const auto picture=folder/L"picture.bmp",broken=folder/L"broken.jpg",missing=folder/L"missing.jpg";
    bitmap(picture,800,600,RGB(200,40,20));
    std::ofstream(broken)<<"no picture";
    std::filesystem::remove(missing);
    const auto size=std::filesystem::file_size(picture);
    // The worker ends at once without a window to tell.
    const auto window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    {
        dx::Thumbnails live(window);
        check(live.look(picture)==Look::waiting,"nothing is known before it is asked for");
        check(wait(live,picture)==Look::ready,"a picture");
        check(wait(live,picture,true)==Look::ready,"and a wide one");
        check(wait(live,broken)==Look::none,"a file without a picture is there all the same");
        check(wait(live,missing)==Look::missing,"a missing file is told apart");
        bitmap(missing,320,200,RGB(0,90,200));
        check(live.look(missing)==Look::missing,"the answer is kept");
        live.retry();
        check(wait(live,missing)==Look::ready,"until it is asked again");
        check(live.look(picture)==Look::ready,"which keeps the pictures");

        const auto screen=GetDC(nullptr);
        const auto dc=CreateCompatibleDC(screen);
        const auto canvas=CreateCompatibleBitmap(screen,120,80);
        const auto old=SelectObject(dc,canvas);
        const RECT all{0,0,120,80};
        FillRect(dc,&all,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        check(live.drawRound(dc,all,picture,20),"it is drawn");
        const auto middle=GetPixel(dc,60,40);
        check(GetRValue(middle)>190&&GetGValue(middle)<60,"in its colors");
        check(GetPixel(dc,0,0)==RGB(255,255,255)&&GetPixel(dc,119,79)==RGB(255,255,255),"with the corners left alone");
        live.drawRound(dc,all,picture,20,128);
        check(GetRValue(GetPixel(dc,60,40))<GetRValue(middle)*6/10,"and darker when asked");
        check(!live.drawRound(dc,all,broken,20),"nothing is drawn for a file without a picture");
        SelectObject(dc,old);DeleteObject(canvas);DeleteDC(dc);ReleaseDC(nullptr,screen);

        std::vector<std::filesystem::path> many;
        live.setTile({256,144});
        check(live.look(picture)==Look::waiting,"another size begins afresh");
        const auto handles=[]{return GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);};
        const auto first=handles();
        for(int i=0;i<60;++i){
            many.push_back(folder/(L"many"+std::to_wstring(i)+L".bmp"));
            bitmap(many.back(),64,36,RGB(i*4,120,60));
            if(i==40)Sleep(1100);
            check(wait(live,many.back())==Look::ready,"one of many");
        }
        int kept=0;
        for(const auto& path:many)kept+=live.look(path)==Look::ready;
        // 28 pictures of this size are 4 MB; what came within the last second may be above that.
        check(kept>=20&&kept<60&&live.look(many.back())==Look::ready&&live.look(many.front())==Look::waiting,"the pictures held have a limit");
        live.release();
        check(handles()<=first+1,"and nothing is left behind");
        check(live.look(many.back())==Look::waiting,"all are let go of");
        for(int i=0;i<30;++i)live.request(many[i]);
        live.release();
        Sleep(200);
        kept=0;
        for(const auto& path:many)kept+=live.look(path)!=Look::waiting;
        check(!kept,"nothing arrives after that");
        check(wait(live,picture)==Look::ready,"and it goes on when asked");
    }
    DestroyWindow(window);
    check(std::filesystem::file_size(picture)==size,"the files are only read");
}
}

// A video that loses the GPU device each time it plays must not be opened again for ever.
void losses() {
    dx::VideoLosses often;
    int opened=0;
    for(ULONGLONG now=0;now<=3600000;now+=5000)opened+=often.reopen(now);
    check(opened==dx::VideoLosses::limit,"a device lost every 5 seconds is not opened again without end");
    dx::VideoLosses rare;
    bool all=true;
    for(int i=0;i<20;++i)all=all&&rare.reopen(1000+i*dx::VideoLosses::calm);
    check(all,"a video that played for long after each loss is opened again");
}

int wmain(int argc,wchar_t** argv) {
    if(argc<2){std::printf("Usage: WallpaperScenario <folder>\n");return 2;}
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    lists();
    inUse();
    trials();
    nextOne();
    grid();
    losses();
    pictures(argv[1]);
    std::printf("%d failures\n",failures);
    return failures?1:0;
}
