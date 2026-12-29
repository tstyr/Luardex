#include "app/tool/launcher_layout.h"
#include "app/tool/launcher_initials.h"
#include "app/tool/launcher_motion.h"
#include <cmath>
#include <cstdio>

namespace {
int failures{};
void require(bool value,const char* rule) {
    if(!value){std::fprintf(stderr,"%s\n",rule);++failures;}
}
}

int main() {
    for(const int dpi:{96,120,144,192}){
        for(const int width:{1280,1920,2560,3840}){
            for(const auto count:{0u,1u,5u,100u,500u,1000u}){
                const auto layout=dx::launcher::measure(width/2,400,dx::dip(104,dpi),dx::dip(96,dpi),count,false);
                require(layout.columns>=1&&layout.columns<=12,"column count is bounded");
                require(layout.offset(-1)==0&&layout.offset(INT_MAX)==layout.maximum(),"scroll stays within the content");
                require(layout.last(layout.maximum())==count,"the end reaches the final row");
                const auto first=layout.first(layout.maximum());
                require(first<=count&&layout.last(layout.maximum())-first<=layout.poolSize(),"partial rows fit the native pool");
                require(layout.poolSize()<=count,"no new controls for empty slots");
                if(count){
                    const auto bounds=layout.bounds(count-1,layout.reveal(count-1,0));
                    require(bounds.top>=0&&bounds.bottom<=layout.height,"keyboard reveal keeps the last row visible");
                }
            }
        }
    }
    const auto grid=dx::launcher::measure(361,175,100,80,1000,false);
    const auto list=dx::launcher::measure(361,175,100,46,1000,true);
    require(grid.columns==3&&list.columns==1,"list and grid have distinct layouts");
    require(grid.first(81)==3&&grid.bounds(3,81).top==-1,"partial rows scroll in one-pixel increments");
    require(grid.last(81)==12&&grid.poolSize()==12,"visible range includes the partially clipped row");
    require(grid.bounds(2,0).right==361,"fractional column widths fill the viewport");
    require(dx::launcher::measure(0,0,0,0,1,false).poolSize()>=1,"a tiny work area keeps one slot");
    // 1000 rows of 80 in a 175 high view: the thumb is held at its smallest size.
    const auto bar=dx::launcher::measure(361,175,100,80,3000,false);
    require(bar.thumb(200,32,0).top==0&&bar.thumb(200,32,0).length==32,"a long list keeps a thumb that can be held");
    require(bar.thumb(200,32,bar.maximum()).top==168,"the thumb ends at the end of the track");
    require(bar.offsetAt(0,200,32)==0&&bar.offsetAt(168,200,32)==bar.maximum(),"dragging reaches both ends");
    require(bar.offsetAt(-50,200,32)==0&&bar.offsetAt(500,200,32)==bar.maximum(),"dragging past the track stays inside");
    const auto middle=bar.offsetAt(84,200,32);
    require(std::abs(bar.thumb(200,32,middle).top-84)<=1,"the thumb stays where it is dragged");
    const auto whole=dx::launcher::measure(361,175,100,80,3,false);
    require(whole.thumb(200,32,0).length==200&&whole.offsetAt(50,200,32)==0,"a list that fits does not scroll");
    require(bar.thumb(0,32,0).length==0,"an empty track has no thumb");
    // A notch of the wheel: rows of 80 in a 175 high view, so the end leaves a part of a row at the top.
    require(grid.rowStop(0,1)==80&&grid.rowStop(80,1)==160&&grid.rowStop(160,-1)==80,"a notch moves one row");
    require(grid.rowStop(0,-1)==0&&grid.rowStop(grid.maximum(),1)==grid.maximum(),"a notch stops at both ends");
    for(const int height:{161,175,200,239}){
        const auto view=dx::launcher::measure(361,height,100,80,1000,false);
        const int up=view.maximum()-view.rowStop(view.maximum(),-1);
        require(view.rowStop(view.maximum(),-1)%80==0&&up>=40&&up<=120,"the first notch up from the end reaches a row and is no small step");
    }
    require(grid.rowStop(130,1)==240&&grid.rowStop(130,-1)==80&&grid.rowStop(110,1)==160,"a step from a part of a row ends on a row");
    require(whole.rowStop(0,1)==0,"a list that fits stays in place");

    // The movement reaches its target, in time, at any frame rate and without passing it.
    for(const double frame:{1000./60,1000./120,1000./200}){
        dx::launcher::ScrollMotion motion;
        motion.start(0);
        int at=0,frames=0;
        while(motion.active&&frames<1000){
            const int next=motion.advance(120,frame);
            require(next>=at&&next<=120,"a row is a movement in one direction");
            at=next;++frames;
        }
        require(at==120&&frames*frame>120&&frames*frame<320,"a row settles on its place in time");
    }
    dx::launcher::ScrollMotion once,twice;
    once.start(0);twice.start(0);
    twice.advance(120,20);
    require(std::abs(once.advance(120,40)-twice.advance(120,20))<=1,"a late frame continues where the movement would be");
    const double speed=twice.velocity;
    twice.start(500);
    require(twice.velocity==speed&&twice.position<120,"another notch keeps the place and the speed");
    twice.advance(240,1);
    require(std::abs(twice.velocity-speed)<speed*.5,"the speed does not jump with a new target");

    // The search field and its actions, from the narrowest to the widest launcher at common scales.
    for(const int dpi:{96,120,144,192}){
        for(const int units:{460,850,1300}){
            for(const bool folder:{false,true}){
                const int width=MulDiv(units,dpi,96),height=MulDiv(365,dpi,96);
                const auto chrome=dx::launcher::measureChrome(width,height,dpi,folder,true);
                require(chrome.field.right<chrome.options.left&&chrome.options.right<chrome.mode.left&&
                    chrome.mode.right<=width,"the actions stand beside the field, inside the window");
                require(!folder||chrome.back.right<=chrome.field.left,"the back button stands before the field");
                require(chrome.icon.right<=chrome.editLeft&&chrome.editLeft<chrome.editRight&&chrome.editRight<=chrome.clear.left&&
                    chrome.clear.right<=chrome.field.right,"the text lies between the two symbols of the field");
                require(chrome.field.bottom<=chrome.captionTop&&chrome.captionBottom<chrome.listTop&&
                    chrome.listTop<chrome.listBottom&&chrome.listBottom<=height,
                    "the rows follow one another and leave room for the list");
                const auto bare=dx::launcher::measureChrome(width,height,dpi,folder,false);
                require(bare.listTop<chrome.listTop&&!bare.captionTop,"a row that is not shown takes no room");
                for(const bool close:{false,true}){
                    const auto search=dx::launcher::measureChrome(width,height,dpi,folder,folder,true,close);
                    require(search.field.right<=width&&(!close||search.field.right<=search.mode.left),
                        "the palette has room for its search field and close button");
                    require(search.icon.right<search.editLeft&&search.editLeft<search.editRight&&
                        search.editRight<search.clear.left&&search.clear.right<search.field.right,
                        "the palette keeps its text and clear action apart");
                }
            }
        }
    }

    // Headings start a row of their own: 3 pinned, a folded section, and 7 more, three to a row.
    auto parts=dx::launcher::measure(300,200,100,80,10,false);
    parts.sections={{0,3,30},{3,0,30},{3,7,30}};
    require(parts.totalHeight()==30+80+30+30+3*80,"headings and rows add up, a folded section keeps its heading");
    require(parts.bounds(3,0).top==30+80+30+30&&parts.bounds(3,0).left==0,"a section starts in the first column");
    require(parts.bounds(5,0).right==300&&parts.bounds(6,0).left==0,"rows are counted from the start of their section");
    require(parts.first(0)==0&&parts.last(0)==6,"the rows in view reach across headings");
    require(parts.first(110)==3&&parts.first(parts.maximum())<=6,"a row that has left is not in view");
    require(parts.last(parts.maximum())==10,"the end reaches the final row");
    for(int scroll=0;scroll<=parts.maximum();++scroll){
        const auto first=parts.first(scroll),last=parts.last(scroll);
        require(first<=last&&last-first<=parts.poolSize(),"the items in view fit the native pool");
        for(size_t item=0;item<parts.count;++item){
            const auto bounds=parts.bounds(item,scroll);
            const bool visible=bounds.bottom>0&&bounds.top<parts.height;
            require(!visible||(item>=first&&item<last),"every item in view has a tile");
        }
    }
    require(parts.step(1,true)==std::optional<size_t>{4}&&parts.step(4,false)==std::optional<size_t>{1},
        "up and down keep the column across headings");
    require(parts.step(7,true)==std::optional<size_t>{9}&&!parts.step(9,true)&&!parts.step(2,false),
        "a short row takes its last item, and the ends have no neighbour");
    require(parts.reveal(9,0)==parts.maximum()&&parts.reveal(0,parts.maximum())==0,
        "revealing shows the item, with its heading on the way up");
    require(parts.rowStop(0,1)==110&&parts.rowStop(110,-1)==0,"one notch stops at the next heading or row");
    require(parts.rowStop(parts.maximum(),1)==parts.maximum(),"the list does not pass its end");

    // A 3-column, two-row recent section mixes shorter rows with a 6-column grid.
    auto hybrid=dx::launcher::measure(630,246,100,96,25,false);
    hybrid.sections={{0,6,30},{6,6,34,3,55},{12,13,34}};
    const auto firstRecent=30+96+34;
    require(hybrid.bounds(7,0).top==firstRecent&&hybrid.bounds(7,0).left==210&&
        hybrid.bounds(10,0).top==firstRecent+55,"recent items use compact 3-column rows");
    require(hybrid.step(5,true)==std::optional<size_t>{8}&&hybrid.step(8,false)==std::optional<size_t>{2}&&
        hybrid.step(17,false)==std::optional<size_t>{11},"keyboard navigation crosses different column counts");
    require(hybrid.rowStop(126,1)==firstRecent+55,"wheel steps use the height of the recent row");
    for(int scroll=0;scroll<=hybrid.maximum();++scroll){
        const auto first=hybrid.first(scroll),last=hybrid.last(scroll);
        require(first<=last&&last-first<=hybrid.poolSize(),"mixed rows fit in the tile pool");
        for(size_t item=0;item<hybrid.count;++item){
            const auto bounds=hybrid.bounds(item,scroll);
            const bool visible=bounds.bottom>0&&bounds.top<hybrid.height;
            require(visible==(item>=first&&item<last),"mixed rows bind exactly the visible tiles");
        }
    }

    using dx::launcher::initialGroup;
    using dx::launcher::initialTitle;
    const auto heading=[](const wchar_t* name){return initialTitle(initialGroup(name));};
    require(heading(L"Acorn")==L"A"&&heading(L"zephyr")==L"Z"&&heading(L"Ｃｏｂａｌｔ")==L"C"&&heading(L"Éditeur")==L"E",
        "letters group by their plain capital");
    require(heading(L"7-Zip")==L"#"&&heading(L"#hashtag")==L"#"&&heading(L"")==L"#","digits and symbols share one group");
    require(heading(L"あさがお")==L"あ"&&heading(L"ゲーム")==L"か"&&heading(L"ｽﾌﾟﾚｯﾄﾞ")==L"さ"&&heading(L"パス")==L"は"&&
        heading(L"ゆき")==L"や"&&heading(L"ワープロ")==L"わ","kana group by their row, whatever the script or width");
    require(heading(L"電卓")==L"漢字"&&heading(L"계산기")==L"その他","kanji and other scripts have their own groups");

    using namespace dx::launcher;
    const auto same=[](double a,double b){return std::abs(a-b)<1e-6;};
    require(same(approach(0,1,hoverMs),1)&&same(approach(0,1,hoverMs/2),.5)&&same(approach(1,0,hoverMs),0),
        "hover takes its duration both ways");
    require(same(approach(1,2,pressMs),2)&&same(approach(0,2,hoverMs+pressMs),2)&&same(approach(2,0,pressMs+hoverMs/2),.5),
        "press takes its own duration and a long frame carries over");
    require(approach(0,1,0)==0&&approach(0,1,-5)==0&&approach(1,1,1000)==1&&approach(0,1,10000)==1,
        "no time changes nothing and the target is not passed");
    for(const double hertz:{60.,120.,144.,240.}){
        double level=0;
        for(double time=0;time+1000/hertz<=60;time+=1000/hertz)level=approach(level,1,1000/hertz);
        const double frames=std::floor(60/(1000/hertz));
        require(same(level,frames*(1000/hertz)/hoverMs),"the level follows the time, not the number of frames");
    }
    const double half=approach(0,1,hoverMs/2),back=approach(half,0,hoverMs/4);
    require(same(back,.25)&&same(approach(back,1,hoverMs/4),.5),"a change of mind turns back from where it is");
    require(same(fadeBar(0,1,scrollBarMs/2),.5)&&fadeBar(0,1,1000)==1&&fadeBar(1,0,1000)==0&&fadeBar(.5,1,0)==.5,
        "the scroll bar fades with the time passed");
    return failures?1:0;
}
