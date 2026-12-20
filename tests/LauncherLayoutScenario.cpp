#include "app/tool/launcher_layout.h"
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
            for(const auto count:{0u,100u,500u,1000u}){
                const auto layout=dx::launcher::measure(width/2,400,dx::dip(104,dpi),dx::dip(96,dpi),count,false);
                require(layout.columns>=1&&layout.columns<=12,"column count is bounded");
                require(layout.offset(-1)==0&&layout.offset(INT_MAX)==layout.maximum(),"scroll stays within the content");
                require(layout.last(layout.maximum())==count,"the end reaches the final row");
                const auto first=layout.first(layout.maximum());
                require(first<=count&&layout.last(layout.maximum())-first<=layout.poolSize(),"partial rows fit the native pool");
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
    return failures?1:0;
}
