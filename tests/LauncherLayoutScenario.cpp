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
    return failures?1:0;
}
