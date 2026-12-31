#include "app/tool/launcher_pages.h"
#include "app/tool/launcher_backdrop.h"
#include "app/tool/launcher_tiles.h"
#include "graphics/design.h"
#include <cstdio>
#include <random>
#include <unordered_set>

namespace {
int failures{};
void require(bool value,const char* rule) {
    if(!value){std::fprintf(stderr,"%s\n",rule);++failures;}
}
using namespace dx::launcher;

// What the bar and the Dock leave of a screen at that scale, as the app measures it.
RECT contentOf(int width,int height,int dpi) {
    return {0,MulDiv(40,dpi,96),width,height-MulDiv(84,dpi,96)};
}

void checkPages() {
    struct Display { int width,height,dpi; };
    for(const auto display:{Display{2560,1600,96},Display{2560,1600,144},Display{2560,1600,192},Display{1920,1080,96},
        Display{1920,1080,144},Display{1366,768,96},Display{1366,768,144},Display{1080,1920,96},Display{1080,1920,192},
        Display{3840,2160,192},Display{800,600,192},Display{320,240,96}}){
        for(const int chosen:{28,40,54}){
            const auto content=contentOf(display.width,display.height,display.dpi);
            for(const size_t count:{size_t{0},size_t{1},size_t{36},size_t{400}}){
                const auto probe=measureScreen(content,display.dpi,false,1);
                const auto pages=measurePages(probe.area,display.dpi,screenIcon(chosen),count);
                const auto screen=measureScreen(content,display.dpi,false,pages.pages());
                require(pages.columns>=1&&pages.columns<=screenColumns&&pages.rows>=1&&pages.rows<=screenRows,
                    "a page has at most seven columns and five rows");
                require(pages.grid.left>=screen.area.left&&pages.grid.right<=screen.area.right&&
                    pages.grid.top>=screen.area.top&&pages.grid.bottom<=screen.area.bottom,"the grid stays in its room");
                require(std::abs((pages.grid.left-content.left)-(content.right-pages.grid.right))<=1,"the grid is in the middle");
                require(pages.tileWidth<=pages.cellWidth&&pages.tileHeight<=pages.cellHeight,"a tile fits its cell");
                require(pages.icon<=pages.tileWidth&&pages.icon<pages.tileHeight,"an icon fits its tile");
                require(screen.chrome.field.top>=content.top&&screen.chrome.field.bottom<screen.area.top&&
                    screen.area.bottom<=screen.dots.row.top&&screen.dots.row.bottom<=content.bottom,
                    "field, grid and dots follow one another between bar and Dock");
                require(screen.chrome.options.right<=content.right&&screen.chrome.field.left>=content.left,"the header stays on the screen");
                require(std::abs((screen.chrome.field.left+screen.chrome.field.right)-(content.left+content.right))<=1,"the field is in the middle");
                const auto& chrome=screen.chrome;
                require(chrome.options.left>=chrome.editRight&&chrome.options.right<chrome.field.right&&
                    chrome.options.top>chrome.field.top&&chrome.options.bottom<chrome.field.bottom&&EqualRect(&chrome.options,&chrome.clear),
                    "the order and the button that clears the text share the end of the field");
                require(chrome.editLeft>=chrome.icon.right&&chrome.editRight>chrome.editLeft,"the text has its own room in the field");
                require(screen.results.left>=content.left&&screen.results.right<=content.right&&
                    screen.results.top>screen.chrome.field.bottom&&screen.results.bottom<=content.bottom,"the results stay below the field");
                for(size_t item=0;item<count;item+=std::max<size_t>(1,count/37)){
                    const auto bounds=pages.bounds(item);
                    require(bounds.left>=0&&bounds.top>=0&&bounds.right<=dx::width(pages.grid)&&bounds.bottom<=dx::height(pages.grid),
                        "every tile lies on its page");
                    require(item>=pages.first(pages.pageOf(item))&&item<pages.last(pages.pageOf(item)),"an item is on the page that is named for it");
                }
                require(pages.first(pages.pages()-1)<=count&&pages.last(pages.pages()-1)==count,"the last page ends with the last item");
                const auto folder=measureFolder(content,display.dpi,screenIcon(chosen),std::max<size_t>(count,1));
                require(folder.card.left>=content.left&&folder.card.right<=content.right&&folder.card.top>=content.top,
                    "a folder opens within the screen");
                require(folder.pages.grid.left>=folder.card.left&&folder.pages.grid.right<=folder.card.right&&
                    folder.pages.grid.top>=folder.title.bottom&&folder.pages.grid.bottom<=folder.dots.row.top+1,"the tiles of a folder are inside its card");
                require(std::abs((folder.card.left-content.left)-(content.right-folder.card.right))<=1,"a folder is in the middle");
            }
        }
    }
    // The sizes of the design: 2560 × 1600 at 100 %.
    const auto content=contentOf(2560,1600,96);
    const auto screen=measureScreen(content,96,false,3);
    require(dx::width(screen.chrome.field)==360&&dx::height(screen.chrome.field)==36&&screen.chrome.field.top==content.top+28,
        "the search field is 360 by 36, 28 below the bar");
    require(screen.area.left-content.left>=64&&content.right-screen.area.right>=64,"at least 64 stay free beside the grid");
    const auto pages=measurePages(screen.area,96,screenIcon(40),100);
    require(pages.columns==7&&pages.rows==5&&pages.icon==72&&pages.pages()==3,"a large screen shows seven by five icons of 72");
    require(pages.grid.left-content.left>=64,"the grid keeps its margin");
    // 1366 × 768 at 150 %: fewer of both, and still whole tiles.
    const auto smallContent=contentOf(1366,768,144);
    const auto smallScreen=measureScreen(smallContent,144,false,1);
    const auto tiny=measurePages(smallScreen.area,144,screenIcon(40),100);
    require(tiny.columns>=4&&tiny.columns<7&&tiny.rows>=2&&tiny.rows<5,"a tiny, scaled screen gets fewer columns and rows");
    require(tiny.tileHeight>=tiny.icon+MulDiv(tileLabel,144,96),"the name still fits under the icon there");
    const auto tall=measurePages(measureScreen(contentOf(1080,1920,96),96,false,1).area,96,screenIcon(40),100);
    require(tall.columns>=4&&tall.columns<=7&&tall.rows==5,"a screen on its side keeps five rows");

    // One app stands in the middle.
    const auto one=measurePages(screen.area,96,72,1);
    const auto only=one.bounds(0);
    require(std::abs((only.left+only.right)-dx::width(one.grid))<=1&&one.pages()==1,"a single app is in the middle");
    require(measurePages(screen.area,96,72,0).pages()==1,"no app is still one page");

    // Keys. 7 columns, 5 rows, 80 items: pages of 35, 35 and 10.
    const auto keys=measurePages(screen.area,96,72,80);
    require(keys.perPage()==35&&keys.pages()==3,"the pages for the keys are as expected");
    require(keys.move(0,VK_RIGHT)==size_t{1}&&keys.move(1,VK_LEFT)==size_t{0}&&!keys.move(0,VK_LEFT),"left and right move within a row");
    require(keys.move(6,VK_RIGHT)==size_t{35}&&keys.move(13,VK_RIGHT)==size_t{42},"right at the edge goes on to the same row of the next page");
    require(keys.move(35,VK_LEFT)==size_t{6}&&keys.move(42,VK_LEFT)==size_t{13},"left at the edge goes back to the same row");
    require(keys.move(34,VK_RIGHT)==size_t{63}&&keys.move(69,VK_RIGHT)==size_t{77},"a row that the next page lacks leads to its last row");
    require(!keys.move(79,VK_RIGHT)&&keys.move(79,VK_LEFT)==size_t{78},"the last item ends the way to the right");
    require(keys.move(7,VK_UP)==size_t{0}&&!keys.move(3,VK_UP)&&keys.move(0,VK_DOWN)==size_t{7}&&!keys.move(30,VK_DOWN),"up and down stay on the page");
    require(keys.move(72,VK_DOWN)==size_t{79}&&keys.move(70,VK_DOWN)==size_t{77}&&!keys.move(79,VK_DOWN),"down reaches a shorter last row");
    require(keys.move(3,VK_NEXT)==size_t{38}&&keys.move(38,VK_PRIOR)==size_t{3}&&keys.move(50,VK_NEXT)==size_t{79}&&
        !keys.move(3,VK_PRIOR)&&!keys.move(75,VK_NEXT),"page keys keep the place on the page");
    require(keys.move(40,VK_HOME)==size_t{0}&&keys.move(40,VK_END)==size_t{79},"Home and End reach both ends");
    require(!keys.move(80,VK_RIGHT)&&!measurePages(screen.area,96,72,0).move(0,VK_END),"nothing moves without an item");

    // The dots.
    const auto dots=measureDots(1280,1500,96,4);
    require(dots.shown()&&!dots.text&&dots.boxes()==4&&dots.pitch==20&&dx::height(dots.row)==28,"four pages have four dots, 20 apart and 28 high");
    require(dots.box(0).right==dots.box(1).left&&dx::width(dots.box(2))==20,"the boxes of the dots touch and do not overlap");
    require(std::abs((dots.row.left+dots.row.right)-2*1280)<=1,"the dots are in the middle");
    require(!measureDots(1280,1500,96,1).shown()&&measureDots(1280,1500,96,1).boxes()==0,"one page has no dots");
    require(measureDots(1280,1500,96,10).boxes()==10&&measureDots(1280,1500,96,11).text&&measureDots(1280,1500,96,11).boxes()==1,
        "more than ten pages are a number");
    require(pageName(2,4)==L"3 ページ目、全 4 ページ"&&pageText(2,14)==L"3 / 14","pages are named by their number");
}

void checkWheel() {
    WheelPager wheel;
    unsigned time=1000;
    const bool forwardOnce=wheel.feed(120,time)==1;
    time+=40;
    const bool forwardTwice=forwardOnce&&wheel.feed(120,time)==1;
    time+=40;
    require(forwardTwice&&wheel.feed(-120,time)==-1,"each notch of a wheel is a page");
    time+=40;
    require(wheel.feed(-360,time)==-3&&wheel.feed(0,time)==0,"several notches at once are as many pages");
    // A stroke on a touchpad: it rises, and then goes on by itself for a long time.
    const auto stroke=[&](WheelPager& pager,int sign,int strength){
        int turned{};
        for(const int part:{4,12,26,40,48,44})turned+=pager.feed(sign*part*strength/48,time+=8);
        for(int part=40;part>0;part-=part>12?3:1)turned+=pager.feed(sign*part*strength/48,time+=8);
        return turned;
    };
    WheelPager pad;
    time+=1000;
    require(stroke(pad,1,48)==1,"one stroke on a touchpad is one page, however long it runs on");
    time+=400;
    require(stroke(pad,1,48)==1,"the next stroke after a pause is the next page");
    time+=400;
    require(stroke(pad,-1,90)==-1,"a strong stroke is one page as well");
    // A second push while the first still runs out.
    time+=400;
    int turned{};
    for(const int part:{4,12,26,40,48,44,40,34,28,22,16,12,9,7,5,4})turned+=pad.feed(part,time+=10);
    require(turned==1,"the first push turned one page");
    for(const int part:{14,30,46,40,30,20,12,8,5,3,2,1})turned+=pad.feed(part,time+=10);
    require(turned==2,"a new push during the run-out turns the next page at once");
    // Turning back needs no pause.
    time+=8;
    const bool heldBack=pad.feed(-30,time)==0;
    time+=8;
    require(heldBack&&pad.feed(-40,time)==-1,"the other direction counts from its first part");
    // A hand that only gets faster is one stroke.
    WheelPager rising;
    time+=1000;
    turned=0;
    for(int part=6;part<=110;part+=4)turned+=rising.feed(part,time+=8);
    require(turned==1,"a stroke that grows stronger does not turn twice");
    // A whole notch as the first part of a stroke on a pad does not count twice.
    WheelPager mixed;
    time+=1000;
    turned=mixed.feed(120,time+=8);
    for(const int part:{90,70,50,30,20,10,5,2})turned+=mixed.feed(part,time+=8);
    require(turned==1,"parts that follow a whole notch belong to the same stroke");
}

void checkDrag() {
    require(dragPosition(1,0,1000,4)==1&&std::abs(dragPosition(1,-500,1000,4)-1.5)<1e-9&&std::abs(dragPosition(1,250,1000,4)-.75)<1e-9,
        "the pages follow the hand between the ends");
    const double before=dragPosition(0,400,1000,4),after=dragPosition(3,-400,1000,4);
    require(before<0&&before>-.4&&after>3&&after<3.4,"beyond an end the pages follow less");
    require(dragPosition(0,100000,1000,4)>-.5&&dragPosition(3,-100000,1000,4)<3.5,"and never further than half a page");
    require(dragPosition(0,-200,0,4)==0,"without a width nothing moves");
    require(releasePage(1.3,0,4)==1&&releasePage(1.6,0,4)==2&&releasePage(1.1,1,4)==2&&releasePage(1.9,-1,4)==1,
        "a slow release goes to the nearest page, a flick to the next in its direction");
    require(releasePage(-.2,-2,4)==0&&releasePage(3.3,2,4)==3&&releasePage(.4,2,1)==0,"a release never leaves the pages");
    require(releaseSpeed(1.5,2,.5,.022)<=.022*.5+1e-12&&releaseSpeed(1.5,1,-.5,.022)>=-.022*.5-1e-12&&releaseSpeed(1,1,3,.022)==0,
        "the speed of a release is limited to what stops at the page");

    // A press while the picture of a page is still on its way.
    for(const int dpi:{96,144,192}){
        const auto content=contentOf(1920,1080,dpi);
        const auto pages=measurePages(measureScreen(content,dpi,false,1).area,dpi,screenIcon(40),100);
        const auto second=pages.bounds(pages.first(1)+1);
        const POINT middle{(second.left+second.right)/2,(second.top+second.bottom)/2};
        const POINT edge{second.left+1,middle.y},beside{second.left-1,middle.y};
        const int reach=MulDiv(pressNear,dpi,96);
        require(pages.itemAt(1,middle)==pages.first(1)+1&&!pages.itemAt(1,beside)&&!pages.itemAt(1,{-5,-5}),"a point is on its tile or on none");
        require(pressMeetsPicture(pages,1,middle,0,dpi)&&pressMeetsPicture(pages,1,middle,reach,dpi)&&pressMeetsPicture(pages,1,middle,-reach,dpi),
            "a press on the middle of a tile counts when the picture has all but arrived");
        require(!pressMeetsPicture(pages,1,middle,reach+1,dpi)&&!pressMeetsPicture(pages,1,middle,-pages.cellWidth,dpi)&&
            !pressMeetsPicture(pages,1,middle,1920,dpi),"and not while the picture is still far from its place");
        // At the edge of a tile the picture shows the room beside it, or the tile shows where the room is.
        // The picture stands 3 pixels to the right of its place: the left edge of the tile shows room.
        require(!pressMeetsPicture(pages,1,edge,3,dpi)&&!pressMeetsPicture(pages,1,beside,-3,dpi),"a press where picture and tiles differ is dropped");
        require(pressMeetsPicture(pages,1,edge,-3,dpi)&&pressMeetsPicture(pages,1,beside,3,dpi),"and taken where they agree");
        require(!pressMeetsPicture(pages,1,middle,std::nan(""),dpi),"a place that is not a number meets nothing");
    }
}

void checkStrip() {
    PageStrip strip;
    require(strip.empty()&&!strip.moving(),"a new strip is empty");
    strip.rest(0);
    require(strip.shown()==0&&strip.aimed()==0&&!strip.moving(),"a strip at rest shows its page");
    strip.aim(1);
    require(strip.pages==std::vector<int>({0,1})&&strip.aimed()==1&&strip.moving(),"the next page joins on the right");
    for(int frame=0;frame<8;++frame)strip.at.advance(strip.target,8,dx::ui::motion::pageRate,.0005);
    const double place=strip.at.position,speed=strip.at.velocity;
    require(place>0&&place<1&&speed>0,"the strip is on its way");
    strip.aim(2);
    require(strip.pages==std::vector<int>({0,1,2})&&strip.aimed()==2&&strip.at.position==place&&strip.at.velocity==speed,
        "a new target on the way keeps place and speed");
    strip.aim(0);
    require(strip.aimed()==0&&strip.at.position==place,"turning back keeps the pictures in view");
    strip.aim(7);
    require(strip.pages==std::vector<int>({0,1,7})&&strip.aimed()==7&&strip.at.position==place,"a far page takes the place behind those in view");
    for(int frame=0;frame<400&&strip.moving();++frame)strip.at.advance(strip.target,8,dx::ui::motion::pageRate,.0005);
    require(!strip.moving()&&strip.shown()==7,"the strip comes to rest on its target");
    strip.rest(4);
    strip.aim(1);
    require(strip.pages==std::vector<int>({1,4})&&strip.at.position==1&&strip.target==0,"an earlier page joins on the left without a jump");
    strip.rest(2);
    strip.surround(5);
    require(strip.pages==std::vector<int>({1,2,3})&&strip.at.position==1&&strip.shown()==2,"a hand finds the pages on both sides");
    strip.rest(0);
    strip.surround(1);
    require(strip.pages==std::vector<int>({0}),"a single page has nothing beside it");
    strip.clear();
    require(strip.empty(),"a cleared strip is empty");
}

void checkBackdrop() {
    const BackdropTone night{RGB(32,34,40),RGB(241,243,246)},day{RGB(245,246,248),RGB(32,36,42)};
    require(backdropSmallSize({2560,1600}).cx==160&&backdropSmallSize({2560,1600}).cy==100&&
        backdropSmallSize({1080,1920}).cx==90&&backdropSmallSize({1080,1920}).cy==160&&backdropSmallSize({0,0}).cx>=16,
        "the tiny picture has the shape of the screen");
    for(const auto& tone:{night,day}){
        require(backdropContrastOn(tone,tone.base)>=backdropContrast,"text can be read on the base colour");
        for(const auto color:{RGB(255,255,255),RGB(0,0,0),RGB(255,0,0),RGB(0,255,0),RGB(0,0,255),RGB(255,255,0),RGB(128,128,128)})
            require(backdropContrastOn(tone,backdropReadable(tone,color))>=backdropContrast,"any colour can be made readable");
    }
    require(backdropReadable(night,RGB(20,30,60))==RGB(20,30,60)&&backdropReadable(day,RGB(230,225,240))==RGB(230,225,240),
        "a colour that is readable stays as it is");

    // The dots of the pages: on every ground that the picture can have, and on the card of a folder.
    for(const auto& tone:{night,day}){
        double least=100;
        for(int r=0;r<256;r+=15)for(int g=0;g<256;g+=15)for(int b=0;b<256;b+=15){
            const auto ground=backdropReadable(tone,RGB(r,g,b));
            for(const double amount:{.4,.62,.7}){
                const auto dot=backdropDot(ground,tone.text,amount);
                least=std::min(least,dx::ui::contrast(dot,ground));
                // Never past the text: the dot of the page on screen has that colour.
                require(dx::ui::contrast(dot,ground)<=dx::ui::contrast(tone.text,ground)+.001,"a dot is no stronger than the text");
            }
        }
        std::printf("dots: least contrast with the ground %.2f\n",least);
        require(least>=dotContrast,"a dot can be told from any ground");
        require(dx::ui::contrast(backdropDot(tone.base,tone.text,.4),tone.base)>=dotContrast,"a dot can be told from the card of a folder");
    }
    // Where the plain mix is enough, it stays.
    require(backdropDot(RGB(0,0,0),RGB(255,255,255),.4)==dx::ui::mix(RGB(0,0,0),RGB(255,255,255),.4),"a dot that stands out keeps its colour");
    require(dx::ui::contrast(dx::ui::mix(RGB(92,92,92),night.text,.4),RGB(92,92,92))<dotContrast&&
        dx::ui::contrast(backdropDot(RGB(92,92,92),night.text,.4),RGB(92,92,92))>=dotContrast,"a dot on a bright ground is made stronger");

    // Where the picture comes from.
    const std::wstring video=L"v.mp4",system=L"w.jpg",chosen=L"c.png";
    require(backdropSources(video,system,chosen)==std::vector<std::wstring>{video},"a video that the app shows is the wallpaper");
    require(backdropSources({},system,chosen)==(std::vector<std::wstring>{system,chosen}),"the wallpaper of Windows comes before the one set in the app");
    require(backdropSources({},std::nullopt,chosen)==std::vector<std::wstring>{chosen},"the picture of the app where Windows does not answer");
    require(backdropSources({},L"",chosen).empty(),"no picture where the desktop is a plain colour");
    require(backdropSources({},system,system)==std::vector<std::wstring>{system}&&backdropSources({},std::nullopt,{}).empty(),"no source is tried twice");

    const int width=64,height=40,wide=320,tall=200;
    std::mt19937 random(7);
    const auto wallpaper=[&](int kind){
        BackdropPixels pixels(static_cast<size_t>(width)*height);
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            DWORD value{};
            switch(kind){
            case 0:value=0xFFFFFF;break;
            case 1:value=0;break;
            case 2:value=0xFF0000;break;
            case 3:value=0x00FF00;break;
            case 4:value=0x0000FF;break;
            case 5:value=0xFFFF00;break;
            case 6:value=(x/4+y/4)%2?0xFFFFFF:0;break;                     // A board of black and white.
            case 7:value=random()&0xFFFFFF;break;
            case 8:value=x<width/2?0xFF0000:0x00FF00;break;                 // Colours whose mixture is darker than both.
            default:value=static_cast<DWORD>(x*255/(width-1))*0x010101;break; // From black to white.
            }
            pixels[static_cast<size_t>(y)*width+x]=value;
        }
        return pixels;
    };
    for(const auto& tone:{night,day}){
        const bool dark=tone.base==night.base;
        for(int kind=0;kind<10;++kind){
            auto tiny=wallpaper(kind);
            if(kind!=6&&kind!=8)blurBackdrop(tiny,width,height); // Those two also unblurred: the hardest edges there are.
            toneBackdrop(tiny,tone);
            std::vector<DWORD> large(static_cast<size_t>(wide)*tall);
            spreadBackdrop(tiny,width,height,large.data(),wide,tall,tone);
            double least=100;
            for(const auto pixel:large)least=std::min(least,backdropContrastOn(tone,RGB(pixel>>16&255,pixel>>8&255,pixel&255)));
            require(least>=backdropContrast,dark?"light text can be read on every wallpaper":"dark text can be read on every wallpaper");
            if(kind==9){
                // The picture is still a picture: its light side stays lighter than its dark side.
                const auto luma=[&](int x){const auto pixel=large[static_cast<size_t>(tall/2)*wide+x];return static_cast<int>((pixel>>16&255)+(pixel>>8&255)+(pixel&255))/3;};
                require(luma(wide-8)-luma(8)>=24,"toning keeps light and shade apart");
            }
        }
    }
    // A vertical gradient exercises row reuse, duplicated edge taps and skipped source rows.
    // Cubic B-splines reproduce a linear ramp away from the two clamped endpoints.
    BackdropPixels ramp;
    for(int y=0;y<32;++y)ramp.push_back(static_cast<DWORD>(y*2)*0x010101);
    for(const int rows:{5,32,201}){
        BackdropPixels scaled(rows);
        spreadBackdrop(ramp,1,32,scaled.data(),1,rows,night);
        for(int y=0;y<rows;++y){
            const double source=(y+.5)*32/rows-.5;
            const int value=static_cast<int>(scaled[y]&255);
            require(std::abs(value-2*std::clamp(source,0.,31.))<=1.5,"vertical colour follows its source rows");
        }
    }
    // Two neighbouring steps of a colour across a wide screen: grain, not one edge.
    BackdropPixels steps{0x282828,0x292929};
    std::vector<DWORD> row(512);
    spreadBackdrop(steps,2,1,row.data(),512,1,night);
    int changes{};
    bool between=true;
    for(size_t at=0;at<row.size();++at){
        between=between&&(row[at]==0x282828||row[at]==0x292929);
        if(at&&row[at]!=row[at-1])++changes;
    }
    require(between&&changes>20,"a slow gradient is dithered between its two steps");
    std::vector<DWORD> plain(16,0xFFFFFF);
    spreadBackdrop({},0,0,plain.data(),4,4,day);
    require(plain[0]==0xF5F6F8&&plain[15]==0xF5F6F8,"without a picture the base colour is used");
}

// The thread that makes the picture, with a file made up here.
void checkWorker() {
    wchar_t folder[MAX_PATH]{},file[MAX_PATH]{};
    if(!GetTempPathW(MAX_PATH,folder)||!GetTempFileNameW(folder,L"lxb",0,file)){require(false,"no temporary file for the wallpaper");return;}
    const std::wstring path=std::wstring(file)+L".bmp";
    {
        const int width=64,height=40;
        BITMAPFILEHEADER head{};
        BITMAPINFOHEADER info{};
        head.bfType=0x4D42;head.bfOffBits=sizeof(head)+sizeof(info);head.bfSize=head.bfOffBits+width*height*3;
        info.biSize=sizeof(info);info.biWidth=width;info.biHeight=height;info.biPlanes=1;info.biBitCount=24;
        // White on the left, blue on the right. A row of 64 pixels needs no padding.
        std::vector<BYTE> pixels(static_cast<size_t>(width)*height*3);
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            auto* pixel=pixels.data()+(static_cast<size_t>(y)*width+x)*3;
            pixel[0]=x<width/2?255:0xC0;pixel[1]=x<width/2?255:0x60;pixel[2]=x<width/2?255:0x20;
        }
        FILE* out{};
        if(_wfopen_s(&out,path.c_str(),L"wb")||!out){require(false,"could not write the wallpaper");DeleteFileW(file);return;}
        std::fwrite(&head,sizeof(head),1,out);std::fwrite(&info,sizeof(info),1,out);
        std::fwrite(pixels.data(),1,pixels.size(),out);std::fclose(out);
    }
    const auto owner=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    const UINT message=WM_APP+77;
    const BackdropTone night{RGB(32,34,40),RGB(241,243,246)};
    // Waits for the answer to a request; false when none came in time. `told` is why it has no picture.
    auto told=BackdropTrouble::none;
    const auto answered=[&](unsigned number){
        const auto until=GetTickCount64()+15000;
        while(GetTickCount64()<until){
            MSG msg{};
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
                if(msg.hwnd==owner&&msg.message==message&&msg.wParam==number){told=static_cast<BackdropTrouble>(msg.lParam);return true;}
                DispatchMessageW(&msg);
            }
            Sleep(5);
        }
        return false;
    };
    {
        Backdrop backdrop;
        require(backdrop.request({path,{},{320,200},night})==0,"nothing is asked for without an owner");
        backdrop.attach(owner,message);
        require(backdrop.request({path,{},{0,0},night})==0,"an empty screen asks for nothing");
        const auto first=backdrop.request({path,{},{320,200},night});
        require(first!=0&&answered(first)&&told==BackdropTrouble::none,"the picture is announced");
        auto picture=backdrop.take(first);
        require(picture.bitmap&&picture.pixels&&picture.size.cx==320&&picture.size.cy==200,"the picture has the size of the screen");
        require(picture.read,"the first picture is read from the wallpaper");
        if(picture.pixels){
            double least=100;
            for(int at=0;at<320*200;++at)
                least=std::min(least,backdropContrastOn(night,RGB(picture.pixels[at]>>16&255,picture.pixels[at]>>8&255,picture.pixels[at]&255)));
            require(least>=backdropContrast,"text can be read on the picture that the thread made");
            const auto left=picture.pixels[100*320+20],right=picture.pixels[100*320+300];
            require((left>>16&255)>(right>>16&255)+8,"the picture shows the wallpaper and not one colour");
        }
        if(picture.bitmap)DeleteObject(picture.bitmap);
        require(!backdrop.take(first).bitmap,"a picture is handed out once");
        // Asked twice: only the later one is answered with a picture.
        const auto second=backdrop.request({path,{},{200,120},night});
        const auto third=backdrop.request({path,{},{240,160},night});
        require(third!=second&&answered(third),"a later request is answered");
        require(!backdrop.take(second).bitmap,"a request that was replaced gives no picture");
        picture=backdrop.take(third);
        require(picture.bitmap&&picture.size.cx==240,"the later request gives its own picture");
        if(picture.bitmap)DeleteObject(picture.bitmap);
        // Asked again for the picture that is being made: it is made once. Once it is there, it is made again.
        const auto once=backdrop.request({path,{},{1600,1000},night});
        require(once&&backdrop.request({path,{},{1600,1000},night})==once,"the same picture is not begun again");
        require(answered(once)&&told==BackdropTrouble::none,"it is announced");
        const auto anew=backdrop.request({path,{},{1600,1000},night});
        require(anew!=once&&backdrop.request({path,{},{1600,1000},{RGB(250,250,250),RGB(20,20,20)}})!=anew,"after the answer, and in other colours, it is");
        const auto dropped=backdrop.request({path,{},{1600,1000},night});
        backdrop.cancel();
        require(backdrop.request({path,{},{1600,1000},night})!=dropped,"what was cancelled is begun again");
        // Waited for: the answer is there without a message having been read, and the picture can be taken at once.
        const auto waited=backdrop.request({path,{},{320,200},night});
        const auto answer=backdrop.wait(waited,std::chrono::seconds(15));
        require(answer&&*answer==BackdropTrouble::none,"a picture can be waited for");
        require(backdrop.request({path,{},{320,200},night},waited)==waited,
            "building the controls keeps the finished picture before its message arrives");
        picture=backdrop.take(waited);
        require(picture.bitmap&&picture.size.cx==320,"and is there after the wait");
        require(!picture.read,"it was made from the tiny picture that is kept");
        if(picture.bitmap)DeleteObject(picture.bitmap);
        require(backdrop.wait(waited,std::chrono::milliseconds(0)).has_value(),"an answer that has come is not waited for");
        require(!backdrop.wait(waited+1,std::chrono::milliseconds(20)),"a wait for what nobody asked for ends");
        require(!backdrop.wait(0,std::chrono::milliseconds(20)),"no request, no answer");
        require(answered(waited)&&!backdrop.take(waited).bitmap,"the message still comes, and finds nothing more to take");
        const auto taken=backdrop.request({path,{},{320,200},night},waited);
        require(taken&&taken!=waited,"a consumed picture is not handed out again");
        require(backdrop.wait(taken,std::chrono::seconds(15))==BackdropTrouble::none,"another picture was made");
        require(backdrop.request({path,{},{321,200},night},taken)!=taken,
            "a different size replaces the unclaimed picture");
        const auto lost=backdrop.request({path+L".lost",{},{320,200},night});
        const auto reason=backdrop.wait(lost,std::chrono::seconds(15));
        require(reason&&*reason==BackdropTrouble::unreadable,"a wait ends as well when there is no picture");
        require(backdrop.request({path+L".lost",{},{320,200},night},lost)==lost,
            "an unclaimed failure keeps its request number during the same opening");
        require(!backdrop.take(lost).bitmap,"a failed request still yields no bitmap");
        const auto retried=backdrop.request({path+L".lost",{},{320,200},night},lost);
        require(retried&&retried!=lost,"after taking the failure, a new opening can request again");
        require(backdrop.wait(retried,std::chrono::seconds(15))==BackdropTrouble::unreadable,"the retried failure answers too");
        // Cancelled: whatever arrives is not handed out.
        const auto fourth=backdrop.request({path,{},{320,200},night});
        backdrop.cancel();
        Sleep(300);
        require(!backdrop.take(fourth).bitmap,"a cancelled request gives no picture");
        const auto missing=backdrop.request({path+L".none",{},{320,200},night});
        require(missing!=0&&answered(missing)&&!backdrop.take(missing).bitmap,"a file that is not there is answered without a picture");
        require(told==BackdropTrouble::unreadable,"the answer says that the file could not be read");
    }
    DestroyWindow(owner);
    DeleteFileW(path.c_str());
    DeleteFileW(file);
}
// Waiting for the picture behind the launcher pays only where it comes in time.
void checkPatience() {
    using std::chrono::milliseconds;
    constexpr auto most=BackdropPatience::most,none=milliseconds::zero();
    BackdropPatience patience;
    require(patience.wait(none)==most,"the first opening waits");
    patience.missed();
    require(patience.wait(milliseconds(80))==none,"after a wait in vain, the next opening does not wait");
    patience.came(milliseconds(400),true); // The wallpaper was read, which takes its time once.
    require(patience.wait(milliseconds(80))==most,"a picture that was slow only for reading the file is waited for");
    patience.came(milliseconds(190),false);
    require(patience.wait(milliseconds(80))==most,"one that a wait would have caught is waited for");
    patience.came(milliseconds(210),false);
    require(patience.wait(milliseconds(80))==none,"one that takes longer than the wait is not");
    patience.came(milliseconds(60),false);
    require(patience.wait(milliseconds(80))==most,"and once one is fast again, it is");
    // A wallpaper that has to be read for every picture is slow every time.
    patience.missed();
    patience.came(milliseconds(400),true);
    require(patience.wait(milliseconds(80))==most,"read once: the next one is waited for");
    patience.missed();
    patience.came(milliseconds(400),true);
    require(patience.wait(milliseconds(80))==none,"read twice in a row: no opening waits in vain again");
    patience.came(milliseconds(90),true);
    require(patience.wait(milliseconds(80))==most,"read fast enough, it is waited for");
}

std::wstring readCaption(HWND control) {
    const int length=GetWindowTextLengthW(control);
    std::wstring text(static_cast<size_t>(std::max(0,length)),L'\0');
    if(length>0)GetWindowTextW(control,text.data(),length+1);
    return text;
}

RECT childRect(HWND parent,HWND control) {
    RECT placed{};
    if(GetWindowRect(control,&placed))MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&placed),2);
    return placed;
}

void checkSinglePassBinding() {
    const auto instance=GetModuleHandleW(nullptr);
    const auto host=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1920,1080,nullptr,nullptr,instance,nullptr);
    require(host!=nullptr,"hidden host window is created for single-pass binding check");
    if(!host)return;
    const auto content=contentOf(1920,1080,96);
    const auto screen=measureScreen(content,96,false,1);
    const auto pages=measurePages(screen.area,96,screenIcon(40),80);
    const auto dots=measureDots((content.left+content.right)/2,content.bottom-8,96,pages.pages());
    const auto viewport=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN,
        0,0,1,1,host,nullptr,instance,nullptr);
    require(viewport!=nullptr,"hidden viewport window is created for single-pass binding check");
    if(!viewport){DestroyWindow(host);return;}

    const auto createPool=[&](int sheet,HWND parent){
        std::vector<HWND> buttons;
        const auto first=pages.first(sheet),last=pages.last(sheet);
        const auto target=pages.last(0);
        buttons.reserve(target);
        for(size_t slot=0;slot<target;++slot){
            const auto item=first+slot;
            const bool used=item<last;
            const auto name=used?L"App "+std::to_wstring(item):std::wstring{};
            const auto box=used?pages.bounds(item):RECT{0,0,1,1};
            const DWORD style=WS_CHILD|BS_OWNERDRAW|WS_TABSTOP|(used?WS_VISIBLE:0);
            const auto tile=CreateWindowExW(0,L"BUTTON",name.c_str(),style,box.left,box.top,
                dx::width(box),dx::height(box),parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(100+slot)),instance,nullptr);
            if(!tile)break;
            buttons.push_back(tile);
        }
        return buttons;
    };

    // Page 0: every tile starts with its caption, bounds and WS_VISIBLE while viewport is still hidden.
    auto fullPool=createPool(0,viewport);
    require(fullPool.size()==pages.perPage(),"full page pool matches page capacity");
    SetWindowPos(viewport,nullptr,pages.grid.left,pages.grid.top,dx::width(pages.grid),dx::height(pages.grid),
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOREDRAW);
    for(size_t slot=0;slot<fullPool.size();++slot){
        const auto expectedBox=pages.bounds(slot);
        const auto placed=childRect(viewport,fullPool[slot]);
        const auto style=GetWindowLongPtrW(fullPool[slot],GWL_STYLE);
        require((style&WS_VISIBLE)!=0&&(style&WS_TABSTOP)!=0,"single-pass tile keeps visible and tabstop styles");
        require(EqualRect(&placed,&expectedBox)!=FALSE,"single-pass tile starts at exact page bounds");
        require(readCaption(fullPool[slot])==L"App "+std::to_wstring(slot),"single-pass tile starts with exact caption");
    }

    // Subsequent page turn onto the shorter final page hides surplus slots cleanly via positionTiles.
    const int lastSheet=pages.pages()-1;
    const auto lastVisible=pages.last(lastSheet)-pages.first(lastSheet);
    require(lastVisible>0&&lastVisible<fullPool.size(),"final page is shorter than a full page");
    require(positionTiles(fullPool,lastVisible,nullptr,
        [&](size_t slot){return pages.bounds(pages.first(lastSheet)+slot);}),"positionTiles handles shorter final page");
    for(size_t slot=0;slot<fullPool.size();++slot){
        const bool shown=(GetWindowLongPtrW(fullPool[slot],GWL_STYLE)&WS_VISIBLE)!=0;
        require(shown==(slot<lastVisible),"positionTiles shows only active slots on shorter page");
        if(slot<lastVisible){
            const auto expectedBox=pages.bounds(pages.first(lastSheet)+slot);
            const auto placed=childRect(viewport,fullPool[slot]);
            require(EqualRect(&placed,&expectedBox)!=FALSE,"positionTiles moves active slots to target bounds");
        }
    }

    // Fresh binding directly onto the shorter final page keeps unused buttons hidden with empty captions.
    const auto shortViewport=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN,
        0,0,1,1,host,nullptr,instance,nullptr);
    require(shortViewport!=nullptr,"second viewport is created for short-page fresh binding check");
    if(shortViewport){
        const auto shortPool=createPool(lastSheet,shortViewport);
        require(shortPool.size()==pages.perPage(),"short-page pool keeps full capacity");
        for(size_t slot=0;slot<shortPool.size();++slot){
            const bool used=slot<lastVisible;
            const auto style=GetWindowLongPtrW(shortPool[slot],GWL_STYLE);
            require(((style&WS_VISIBLE)!=0)==used,"fresh short-page tile visibility matches active slots");
            if(used){
                const auto expectedBox=pages.bounds(pages.first(lastSheet)+slot);
                const auto placed=childRect(shortViewport,shortPool[slot]);
                require(EqualRect(&placed,&expectedBox)!=FALSE,"fresh short-page tile starts at exact bounds");
                require(readCaption(shortPool[slot])==L"App "+std::to_wstring(pages.first(lastSheet)+slot),
                    "fresh short-page tile starts with exact caption");
            }else{
                require(readCaption(shortPool[slot]).empty(),"fresh unused slot starts with empty caption");
            }
        }
        DestroyWindow(shortViewport);
    }

    // Single-pass dot creation sets caption, bounds, WS_VISIBLE and active-page WS_TABSTOP immediately.
    const int activeSheet=1;
    std::vector<HWND> dotButtons;
    for(int at=0;at<dots.boxes();++at){
        const auto box=dots.box(at);
        const auto name=pageName(at,pages.pages());
        const DWORD style=WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|BS_NOTIFY|(at==activeSheet?WS_TABSTOP:0);
        const auto dot=CreateWindowExW(0,L"BUTTON",name.c_str(),style,box.left,box.top,dx::width(box),dx::height(box),
            host,reinterpret_cast<HMENU>(static_cast<INT_PTR>(200+at)),instance,nullptr);
        if(dot)dotButtons.push_back(dot);
    }
    require(static_cast<int>(dotButtons.size())==dots.boxes(),"all page dots are created");
    for(int at=0;at<static_cast<int>(dotButtons.size());++at){
        const auto style=GetWindowLongPtrW(dotButtons[at],GWL_STYLE);
        const auto expectedBox=dots.box(at);
        const auto placed=childRect(host,dotButtons[at]);
        require((style&WS_VISIBLE)!=0,"single-pass dot starts visible");
        require(((style&WS_TABSTOP)!=0)==(at==activeSheet),"single-pass dot gives tabstop only to active page");
        require(EqualRect(&placed,&expectedBox)!=FALSE,"single-pass dot starts at exact bounds");
        require(readCaption(dotButtons[at])==pageName(at,pages.pages()),"single-pass dot starts with exact accessible name");
    }
    DestroyWindow(host);
}

// Mirrors the deferred tile-tooltip registration state machine in launcher_screen_shared.h.
void checkDeferredTooltipState() {
    struct Tracker {
        UINT_PTR tooltip{},viewport{};
        std::unordered_set<UINT_PTR> registered;
        size_t nextSlot{};
        bool settled{};
        int adds{},removes{};

        void sync(UINT_PTR nextTooltip,UINT_PTR nextViewport) {
            if(tooltip==nextTooltip&&viewport==nextViewport)return;
            reset(nextTooltip,nextViewport);
        }
        void reset(UINT_PTR nextTooltip=0,UINT_PTR nextViewport=0) {
            registered.clear();
            tooltip=nextTooltip;
            viewport=nextViewport;
            nextSlot=0;
            settled=false;
        }
        void noteGrown() { settled=false; }
        bool pending(size_t count) const { return tooltip&&viewport&&!settled&&nextSlot<count; }
        bool add(UINT_PTR nextTooltip,UINT_PTR nextViewport,UINT_PTR tile) {
            if(!nextTooltip||!nextViewport||!tile)return false;
            sync(nextTooltip,nextViewport);
            if(registered.contains(tile))return true;
            registered.insert(tile);
            ++adds;
            return true;
        }
        void clear(UINT_PTR targetTooltip,UINT_PTR targetViewport) {
            if(targetTooltip&&targetViewport&&targetTooltip==tooltip&&targetViewport==viewport)
                removes+=static_cast<int>(registered.size());
            reset();
        }
    };

    const UINT_PTR tipA=10,viewA=20,tipB=30,viewB=40;
    const std::vector<UINT_PTR> pool{101,102,103,104,105};
    Tracker tracker;
    tracker.reset(tipA,viewA);
    require(tracker.pending(pool.size()),"new pool starts with deferred tooltips pending");

    // Hovering a mid-page tile registers it immediately without duplicating on repeated hover.
    require(tracker.add(tipA,viewA,pool[2])&&tracker.adds==1,"first hover registers hovered tile once");
    require(tracker.add(tipA,viewA,pool[2])&&tracker.adds==1,"repeated hover does not duplicate registration");

    // Idle batching skips the already-hovered tile and completes cleanly.
    auto step=[&](size_t budget){
        size_t done{};
        while(tracker.nextSlot<pool.size()&&done<budget){
            const auto tile=pool[tracker.nextSlot++];
            if(!tracker.registered.contains(tile)){tracker.add(tipA,viewA,tile);++done;}
        }
        if(tracker.nextSlot>=pool.size())tracker.settled=true;
    };
    step(2);
    require(tracker.adds==3&&tracker.nextSlot==2&&tracker.pending(pool.size()),"idle batch registers within budget");
    step(4);
    require(tracker.adds==5&&!tracker.pending(pool.size()),"idle batch skips hovered tile and settles");

    // Growing the pool resumes from the previous end index and adds only newly created slots.
    std::vector<UINT_PTR> grown=pool;
    grown.push_back(106);
    grown.push_back(107);
    tracker.noteGrown();
    require(tracker.pending(grown.size()),"pool growth marks deferred tooltips pending again");
    while(tracker.nextSlot<grown.size()){
        const auto tile=grown[tracker.nextSlot++];
        if(!tracker.registered.contains(tile))tracker.add(tipA,viewA,tile);
    }
    tracker.settled=true;
    require(tracker.adds==7&&!tracker.pending(grown.size()),"pool growth registers only appended slots");

    // Destroy unregisters each tile once and resets so recycled HWNDs register cleanly next open.
    tracker.clear(tipA,viewA);
    require(tracker.removes==7&&tracker.registered.empty()&&!tracker.pending(grown.size()),
        "clear unregisters every registered tile once and resets state");
    tracker.reset(tipA,viewA);
    require(tracker.add(tipA,viewA,pool[0])&&tracker.adds==8,"recycled tile handle registers again after reset");

    // Replacing tooltip or viewport handle discards stale entries and resumes from slot 0.
    tracker.nextSlot=4;
    tracker.settled=true;
    tracker.sync(tipB,viewB);
    require(tracker.registered.empty()&&tracker.nextSlot==0&&tracker.pending(grown.size()),
        "handle change clears stale entries and restarts scanning");
}
}

int main() {
    checkPages();
    checkWheel();
    checkDrag();
    checkStrip();
    checkBackdrop();
    checkPatience();
    checkWorker();
    checkSinglePassBinding();
    checkDeferredTooltipState();
    if(failures)std::fprintf(stderr,"%d launcher page checks failed\n",failures);
    return failures?1:0;
}
