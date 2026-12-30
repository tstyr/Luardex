#include "desktop/widget_picture.h"
#include "graphics/design.h"
#include <new>

namespace dx {
namespace {
constexpr std::array dayNames{L"日",L"月",L"火",L"水",L"木",L"金",L"土"};
constexpr int textLeft=18,textWidth=219; // DIP, from the edge of the widget.
enum class Ink {text,quiet};
struct Piece {
    std::wstring_view text;
    RECT area; // DIP.
    int size;
    Ink ink;
    UINT align{DT_LEFT};
    bool filled{}; // The area itself instead of a text: a bar.
};

// The sizes other than the standard one. The texts are those of the content.
constexpr int inset=16;
std::vector<Piece> sizedPieces(BuiltInWidget kind,WidgetSize size,const WidgetContent& content) {
    std::vector<Piece> result;
    const int wide=builtInWidgetSizes[static_cast<size_t>(size)].cx;
    const bool compact=size==WidgetSize::compact,large=size==WidgetSize::large;
    const auto line=[&](size_t at){return at<content.lines.size()?std::wstring_view(content.lines[at]):std::wstring_view{};};
    const auto add=[&](std::wstring_view text,int left,int top,int right,int high,int px,Ink ink,UINT align=DT_LEFT){
        result.push_back({text,{left,top,right,top+high},px,ink,align});
    };
    const auto fill=[&](int left,int top,int right,int bottom,Ink ink){
        if(right>left&&bottom>top)result.push_back({{},{left,top,right,bottom},0,ink,DT_LEFT,true});
    };
    switch(kind){
    case BuiltInWidget::clock:{
        if(compact){
            add(line(2),inset,16,wide-inset,20,14,Ink::quiet);
            add(line(0),inset,44,wide,54,42,Ink::text);
            add(line(1),inset,110,wide-inset,22,15,Ink::text);
            break;
        }
        add(line(0),inset,12,180,60,48,Ink::text);
        add(line(2),176,20,wide-inset,22,14,Ink::quiet,DT_RIGHT);
        add(line(1),176,42,wide-inset,22,15,Ink::text,DT_RIGHT);
        constexpr int each=40;
        const auto column=[&](int at){return inset+at*each;};
        const int names=large?88:86;
        for(int i=0;i<7;++i)add(dayNames[static_cast<size_t>(i)],column(i),names,column(i)+each,20,13,Ink::quiet,DT_CENTER);
        if(!large){
            for(int i=0;i<7;++i)add(line(static_cast<size_t>(i)+3),column(i),108,column(i)+each,24,14,Ink::text,DT_CENTER);
            break;
        }
        static constexpr std::array<const wchar_t*,32> numbers{L"",L"1",L"2",L"3",L"4",L"5",L"6",L"7",L"8",L"9",L"10",L"11",
            L"12",L"13",L"14",L"15",L"16",L"17",L"18",L"19",L"20",L"21",L"22",L"23",L"24",L"25",L"26",L"27",L"28",L"29",
            L"30",L"31"};
        for(int day=1;day<=std::min(content.length,31);++day){
            constexpr int row=31;
            const int cell=content.first+day-1,left=column(cell%7),top=112+cell/7*row;
            add(numbers[static_cast<size_t>(day)],left,top,left+each,24,14,Ink::text,DT_CENTER);
            if(day==content.today)fill(left+11,top+24,left+each-11,top+27,Ink::text);
        }
        break;
    }
    case BuiltInWidget::weather:{
        constexpr std::wstring_view credit=L"open-meteo.com";
        if(compact){
            add(line(0),inset,12,wide-inset,20,13,Ink::quiet);
            add(line(1),inset,32,wide-inset,44,34,Ink::text);
            add(line(2),inset,76,wide-inset,20,14,Ink::text);
            add(line(3),inset,96,wide-8,18,12,Ink::quiet);
            add(credit,inset,116,wide-inset,18,11,Ink::quiet);
            break;
        }
        add(line(1),inset,10,112,48,36,Ink::text);
        add(line(2),112,12,wide-inset,22,15,Ink::text,DT_RIGHT);
        add(line(0),112,33,wide-inset,20,12,Ink::quiet,DT_RIGHT);
        if(!line(3).empty())add(line(3),inset,56,170,18,12,Ink::quiet);
        add(credit,170,56,wide-inset,18,11,Ink::quiet,DT_RIGHT);
        const int each=(wide-2*inset)/static_cast<int>(widgetHours);
        for(size_t i=0;i<content.hours.size();++i){
            const int left=inset+static_cast<int>(i)*each;
            add(content.hours[i][0],left,78,left+each,18,12,Ink::quiet,DT_CENTER);
            add(content.hours[i][1],left,96,left+each,20,14,Ink::text,DT_CENTER);
            add(content.hours[i][2],left,117,left+each,20,13,Ink::text,DT_CENTER);
        }
        for(size_t i=0;i<content.days.size();++i){
            const int top=150+static_cast<int>(i)*30;
            add(content.days[i][0],inset+4,top,120,24,14,Ink::quiet);
            add(content.days[i][1],120,top,170,24,14,Ink::text,DT_CENTER);
            add(content.days[i][2],170,top,wide-inset-4,24,14,Ink::text,DT_RIGHT);
        }
        break;
    }
    case BuiltInWidget::stats:{
        const auto level=[&](size_t at,const wchar_t* name,int left,int top,int right){
            const int value=at<content.levels.size()?content.levels[at]:-1;
            add(name,left,top,left+50,24,13,Ink::quiet);
            add(line(at),left+40,top,right,24,17,Ink::text,DT_RIGHT);
            // A thin line for the whole, a thick one for what is used.
            fill(left,top+32,right,top+34,Ink::quiet);
            fill(left,top+30,left+(right-left)*std::clamp(value,0,100)/100,top+36,Ink::text);
        };
        const int right=large?wide-inset:132;
        level(0,L"CPU",inset,large?16:22,right);
        level(1,L"RAM",inset,large?66:80,right);
        if(compact)break;
        const RECT graph=large?RECT{inset,146,wide-inset,wide-inset}:RECT{152,46,wide-inset,132};
        add(L"CPU の推移",graph.left,graph.top-26,graph.right,20,12,Ink::quiet);
        fill(graph.left,graph.bottom-1,graph.right,graph.bottom,Ink::quiet);
        // The latest at the right edge.
        constexpr int step=3;
        int at=graph.right;
        for(auto value=content.history.rbegin();value!=content.history.rend()&&at-step>=graph.left;++value,at-=step){
            const int high=static_cast<int>(graph.bottom-graph.top)*std::clamp(*value,0,100)/100;
            fill(at-step,graph.bottom-std::max(1,high),at,graph.bottom,Ink::text);
        }
        break;
    }
    }
    return result;
}

std::vector<Piece> pieces(BuiltInWidget kind,WidgetSize size,const WidgetContent& content) {
    if(size!=WidgetSize::standard)return sizedPieces(kind,size,content);
    const auto& lines=content.lines;
    std::vector<Piece> result;
    const auto line=[&](size_t at){return at<lines.size()?std::wstring_view(lines[at]):std::wstring_view{};};
    const auto add=[&](std::wstring_view text,int top,int high,int size,Ink ink){
        result.push_back({text,{textLeft,top,textLeft+textWidth,top+high},size,ink});
    };
    switch(kind){
    case BuiltInWidget::clock:
        add(line(0),7,51,37,Ink::text);
        add(line(1),58,24,15,Ink::quiet);
        for(int i=0;i<static_cast<int>(dayNames.size());++i){
            // The columns reach as far to the left of the text as their signs are narrower than they are.
            constexpr int each=32,left=textLeft-9;
            const int x=left+i*each;
            result.push_back({dayNames[static_cast<size_t>(i)],{x,86,x+each,107},13,Ink::quiet,DT_CENTER});
            result.push_back({line(static_cast<size_t>(i)+2),{x,109,x+each,132},13,Ink::text,DT_CENTER});
        }
        break;
    case BuiltInWidget::weather:
        add(L"天気",9,21,13,Ink::quiet);
        add(line(0),29,28,19,Ink::text);
        add(L"open-meteo.com",56,20,12,Ink::quiet);
        break;
    case BuiltInWidget::stats:
        add(line(0),9,31,14,Ink::text);
        break;
    }
    return result;
}

class Fonts {
public:
    Fonts(const std::wstring& face,UINT dpi):face_(face.empty()?L"Segoe UI":face),dpi_(dpi){}
    Fonts(const Fonts&)=delete;
    Fonts& operator=(const Fonts&)=delete;
    ~Fonts(){for(const auto& [size,font]:made_)DeleteObject(font);}
    HFONT of(int size) {
        for(const auto& [known,font]:made_)if(known==size)return font;
        const auto font=CreateFontW(-dip(size,dpi_),0,0,0,size>16?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,face_.c_str());
        if(font)made_.emplace_back(size,font);
        return font;
    }
private:
    std::wstring face_;
    UINT dpi_;
    std::vector<std::pair<int,HFONT>> made_;
};

ui::Theme colours(const WidgetStyle& style) {
    if(style.look==WidgetLook::light)return ui::day;
    auto theme=ui::night;
    if(style.look!=WidgetLook::accent)return theme;
    // White has to be read on it, whichever colour was chosen.
    theme.text=RGB(255,255,255);
    theme.base=ui::readable(style.accent,RGB(0,0,0),theme.text,5.5);
    theme.quiet=ui::readable(ui::mix(theme.base,theme.text,.72),theme.text,theme.base);
    theme.line=ui::mix(theme.base,theme.text,.18);
    return theme;
}

constexpr unsigned shadowMost=215;
// Two averages over 2*reach+1 pixels each way, which together fall off smoothly.
void soften(std::vector<BYTE>& values,SIZE size,int reach) {
    std::vector<BYTE> line(static_cast<size_t>(std::max(size.cx,size.cy)));
    const auto pass=[&](BYTE* first,int length,int step){
        const auto at=[&](int i)->BYTE&{return first[static_cast<ptrdiff_t>(i)*step];};
        unsigned sum=0;
        for(int i=0;i<std::min(reach,length);++i)sum+=at(i);
        for(int i=0;i<length;++i){
            if(i+reach<length)sum+=at(i+reach);
            line[static_cast<size_t>(i)]=static_cast<BYTE>(sum/static_cast<unsigned>(2*reach+1));
            if(i-reach>=0)sum-=at(i-reach);
        }
        for(int i=0;i<length;++i)at(i)=line[static_cast<size_t>(i)];
    };
    for(int turn=0;turn<2;++turn){
        for(int y=0;y<size.cy;++y)pass(values.data()+static_cast<ptrdiff_t>(y)*size.cx,size.cx,1);
        for(int x=0;x<size.cx;++x)pass(values.data()+x,size.cy,size.cx);
    }
}
DWORD premultiplied(unsigned red,unsigned green,unsigned blue,unsigned alpha) {
    const auto part=[&](unsigned value){return (value*alpha+127)/255;};
    return alpha<<24|part(red)<<16|part(green)<<8|part(blue);
}
}

std::unique_ptr<ui::DibCanvas> drawWidget(const WidgetStyle& style,SIZE size,const WidgetContent& content) {
    const auto canvas=[&]{return std::unique_ptr<ui::DibCanvas>(new(std::nothrow) ui::DibCanvas(size.cx,size.cy));};
    auto picture=canvas();
    if(!picture||!*picture)return nullptr;
    const auto theme=colours(style);
    const RECT all{0,0,size.cx,size.cy};
    const size_t count=static_cast<size_t>(size.cx)*static_cast<size_t>(size.cy);
    const int radius=dip(ui::widgetRadius,style.dpi);
    const auto parts=pieces(style.kind,style.size,content);
    Fonts fonts(style.face,style.dpi);
    // One pass for every text: each on its own would cost several times as much.
    const auto write=[&](COLORREF text,COLORREF quiet){
        for(const auto& part:parts){
            const RECT area{dip(part.area.left,style.dpi),dip(part.area.top,style.dpi),dip(part.area.right,style.dpi),
                dip(part.area.bottom,style.dpi)};
            if(part.filled)continue;
            if(const auto font=fonts.of(part.size))ui::label(picture->dc,part.text,area,font,part.ink==Ink::text?text:quiet,
                DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|part.align);
        }
    };
    // Before the texts: these go to the picture itself, which must not be done within the pass.
    const auto bars=[&](COLORREF text,COLORREF quiet){
        for(const auto& part:parts)if(part.filled)ui::fill(picture->dc,{dip(part.area.left,style.dpi),
            dip(part.area.top,style.dpi),dip(part.area.right,style.dpi),dip(part.area.bottom,style.dpi)},
            part.ink==Ink::text?text:quiet);
    };
    if(style.look!=WidgetLook::clear){
        // What is drawn has no transparency. The same shape in white on black tells how much of each pixel it covers.
        auto shape=canvas();
        if(!shape||!*shape)return nullptr;
        ui::fill(shape->dc,all,RGB(0,0,0));
        ui::card(shape->dc,all,radius,RGB(255,255,255),RGB(255,255,255));
        ui::fill(picture->dc,all,theme.line); // Under the edge, so that it keeps its colour as it fades out.
        ui::card(picture->dc,all,radius,theme.base,theme.line);
        bars(theme.text,theme.quiet);
        ui::onePass(picture->dc,all,[&]{write(theme.text,theme.quiet);});
        if(!GdiFlush())return nullptr;
        for(size_t i=0;i<count;++i){
            const DWORD pixel=picture->pixels[i];
            picture->pixels[i]=premultiplied(pixel>>16&255,pixel>>8&255,pixel&255,shape->pixels[i]&255);
        }
        return picture;
    }
    // Only text, over a soft shadow. Each ink is drawn in a channel of its own on black, which then holds how much of
    // the pixel it covers.
    ui::fill(picture->dc,all,RGB(0,0,0));
    bars(RGB(255,0,0),RGB(0,255,0));
    ui::onePass(picture->dc,all,[&]{write(RGB(255,0,0),RGB(0,255,0));});
    if(!GdiFlush())return nullptr;
    std::vector<BYTE> shade(count);
    for(size_t i=0;i<count;++i){
        const DWORD pixel=picture->pixels[i];
        shade[i]=static_cast<BYTE>(std::min<unsigned>(255,(pixel>>16&255)+(pixel>>8&255)));
    }
    soften(shade,size,std::max(1,dip(2,style.dpi)));
    // The pale ink needs more light than on a card to be told from a bright wallpaper.
    const COLORREF quiet=ui::mix(theme.quiet,theme.text,.45);
    const size_t drop=static_cast<size_t>(std::max(1,dip(1,style.dpi)))*static_cast<size_t>(size.cx);
    for(size_t i=0;i<count;++i){
        const DWORD pixel=picture->pixels[i];
        const unsigned bright=pixel>>16&255,pale=std::min<unsigned>(255-bright,pixel>>8&255);
        // Thin strokes leave little once softened, so it is made stronger again.
        const unsigned under=i<drop?0:std::min<unsigned>(shadowMost,shade[i-drop]*5u);
        const unsigned dark=under*(255-bright-pale)/255,alpha=bright+pale+dark;
        const auto channel=[&](BYTE a,BYTE b,BYTE c){return std::min(alpha,(bright*a+pale*b+dark*c+127)/255);};
        picture->pixels[i]=alpha<<24|channel(GetRValue(theme.text),GetRValue(quiet),GetRValue(theme.sidebar))<<16|
            channel(GetGValue(theme.text),GetGValue(quiet),GetGValue(theme.sidebar))<<8|
            channel(GetBValue(theme.text),GetBValue(quiet),GetBValue(theme.sidebar));
    }
    return picture;
}
}
