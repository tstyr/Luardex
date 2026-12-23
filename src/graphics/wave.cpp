#include "graphics/wave.h"
#include <numbers>

namespace dx::ui {
namespace {
constexpr double riseMs=70,fallMs=260;
constexpr float middle=.55f; // Where the lines rest, from the top.
constexpr float still=.004f;
// The bends of each line: how many fit across the surface, where they start, and how much each counts.
struct Bend { float count,start,weight; };
constexpr std::array<std::array<Bend,2>,2> bends{{{{{2.3f,.06f,.62f},{5.9f,.31f,.38f}}},{{{3.1f,.52f,.56f},{7.3f,.12f,.44f}}}}};
constexpr std::array<Bend,2> atRest{{{1.1f,.08f,.045f},{1.4f,.55f,.035f}}};

float clamp01(float value) { return std::clamp(value,0.f,1.f); }
float smooth(float value) { value=clamp01(value); return value*value*(3-2*value); }
float swing(float x,const Bend& bend,float shift) {
    return std::sin(2*std::numbers::pi_v<float>*(bend.count*x+bend.start)+shift);
}
// The levels around x, averaged with a bell of the given width in bands.
float around(const WaveLevels& levels,float x,float width) {
    const float at=x*(waveBands-1);
    const int first=std::max(0,static_cast<int>(at-2.5f*width)),last=std::min<int>(waveBands-1,static_cast<int>(at+2.5f*width)+1);
    float total{},share{};
    for(int i=first;i<=last;++i){
        const float away=(i-at)/width,weight=std::exp(-.5f*away*away);
        total+=levels[i]*weight;
        share+=weight;
    }
    return share>0?total/share:0;
}
}

void Wave::advance(double milliseconds,const WaveLevels& levels) {
    const double elapsed=std::clamp(milliseconds,0.,250.);
    const auto rise=static_cast<float>(1-std::exp(-elapsed/riseMs)),fall=static_cast<float>(1-std::exp(-elapsed/fallMs));
    float sum{};
    for(size_t i=0;i<waveBands;++i){
        auto& shown=levels_[i];
        shown+=(levels[i]-shown)*(levels[i]>shown?rise:fall);
        if(levels[i]<=0&&shown<still)shown=0;
        sum+=shown;
    }
    drift_+=elapsed*std::min(1.f,2*sum/waveBands)/1000;
}

bool Wave::resting() const {
    return std::all_of(levels_.begin(),levels_.end(),[](float level){return level<=0;});
}

float Wave::height(float x,int line) const {
    const auto& [broad,fine]=bends[line];
    // The bends lean to and fro around their place instead of travelling along the surface.
    const float sway=.7f*static_cast<float>(std::sin(drift_*(line?.53:.41)+line*2));
    const float raised=around(levels_,x,5)*broad.weight*swing(x,broad,sway)+
        around(levels_,x,1.4f)*fine.weight*swing(x,fine,-1.3f*sway);
    return .42f*std::tanh(1.25f*raised)+atRest[line].weight*swing(x,atRest[line],0);
}

void Wave::paint(const OverlayPixels& target,const WaveStyle& style,std::span<const WaveCalm> calm) const {
    const int w=target.shape.width,h=target.shape.height;
    if(!target.pixels||w<=1||h<=1)return;
    const float reach=style.thickness/2+.5f;
    // first and last: the rows that the stroke touches in a column.
    struct Line { std::vector<float> y,steepness; std::vector<int> first,last; float ink{}; };
    std::array<Line,2> lines;
    int top=h;
    // The shape is far smoother than a pixel, so it is computed every few pixels and joined by a spline.
    constexpr int step=6;
    for(int n=0;n<2;++n){
        auto& line=lines[n];
        line.ink=n?style.second:style.line;
        std::vector<float> knots(static_cast<size_t>(w/step)+4);
        for(size_t i=0;i<knots.size();++i)
            knots[i]=h*(middle-height((static_cast<float>(i)-1)*step/(w-1),n));
        line.y.resize(w);line.steepness.resize(w);line.first.resize(w);line.last.resize(w);
        for(int x=0;x<w;++x){
            const int i=x/step+1;
            const float t=static_cast<float>(x%step)/step,a=knots[i-1],b=knots[i],c=knots[i+1],d=knots[i+2];
            const float y=.5f*(2*b+(c-a)*t+(2*a-5*b+4*c-d)*t*t+(3*b-a-3*c+d)*t*t*t);
            const float slope=.5f*((c-a)+2*(2*a-5*b+4*c-d)*t+3*(3*b-a-3*c+d)*t*t)/step;
            const float steepness=1/std::sqrt(1+slope*slope),away=reach/steepness;
            line.y[x]=y;line.steepness[x]=steepness;
            line.first[x]=static_cast<int>(std::floor(y-away));
            line.last[x]=static_cast<int>(std::ceil(y+away));
            top=std::min(top,line.first[x]);
        }
    }
    // What a line's fill lets through, by the distance below it. The fill thins out towards the bottom.
    std::vector<float> through(static_cast<size_t>(h)+1);
    for(int below=0;below<=h;++below)
        through[below]=1-style.fill*.62f*(1-.6f*clamp01(1.6f*below/h));
    std::vector<std::vector<float>> across;
    for(const auto& place:calm){
        auto& column=across.emplace_back(w);
        for(int x=0;x<w;++x)
            column[x]=(1-place.keep)*smooth(1+static_cast<float>(std::min<LONG>(x-place.area.left,place.area.right-1-x))/place.feather);
    }
    const int red=GetRValue(style.ink),green=GetGValue(style.ink),blue=GetBValue(style.ink);
    std::vector<float> quiet(w);
    for(int y=std::max(0,top);y<h;++y){
        int left=0;
        if(y<target.shape.radius||y>=h-target.shape.radius)
            while(left<w/2&&!target.shape.contains(left,y))++left;
        // Only the lines step back. The fill has no edges that could disturb, and gaps in it would show.
        std::fill(quiet.begin(),quiet.end(),1.f);
        for(size_t i=0;i<calm.size();++i){
            const float down=smooth(1+static_cast<float>(std::min<LONG>(y-calm[i].area.top,calm[i].area.bottom-1-y))/calm[i].feather);
            if(down>0)for(int x=left;x<w-left;++x)quiet[x]*=1-across[i][x]*down;
        }
        auto* row=target.pixels+static_cast<size_t>(y)*target.stride;
        const float at=y+.5f;
        for(int x=left;x<w-left;++x){
            float under=1; // Share of the pixel that stays.
            for(const auto& line:lines){
                if(y<line.first[x])continue;
                const float below=at-line.y[x];
                if(below>=.5f)under*=through[static_cast<int>(below)];
                else if(below>-.5f)under*=1-(1-through[0])*(below+.5f);
                if(y<=line.last[x])
                    under*=1-clamp01(reach-std::abs(below)*line.steepness[x])*line.ink*quiet[x];
            }
            const int keep=static_cast<int>(under*256+.5f),share=256-keep;
            if(!share)continue;
            const DWORD old=row[x];
            const auto channel=[&](int shift,int value){
                return static_cast<DWORD>((value*share+static_cast<int>(old>>shift&0xFF)*keep+128)>>8)<<shift;
            };
            row[x]=channel(24,255)|channel(16,red)|channel(8,green)|channel(0,blue);
        }
    }
}
}
