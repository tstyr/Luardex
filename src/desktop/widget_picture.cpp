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
    bool centred{};
};

std::vector<Piece> pieces(BuiltInWidget kind,const WidgetLines& lines) {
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
            result.push_back({dayNames[static_cast<size_t>(i)],{x,86,x+each,107},13,Ink::quiet,true});
            result.push_back({line(static_cast<size_t>(i)+2),{x,109,x+each,132},13,Ink::text,true});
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

std::unique_ptr<ui::DibCanvas> drawWidget(const WidgetStyle& style,SIZE size,const WidgetLines& lines) {
    const auto canvas=[&]{return std::unique_ptr<ui::DibCanvas>(new(std::nothrow) ui::DibCanvas(size.cx,size.cy));};
    auto picture=canvas();
    if(!picture||!*picture)return nullptr;
    const auto& theme=ui::night;
    const RECT all{0,0,size.cx,size.cy};
    const size_t count=static_cast<size_t>(size.cx)*static_cast<size_t>(size.cy);
    const int radius=dip(ui::widgetRadius,style.dpi);
    const auto parts=pieces(style.kind,lines);
    Fonts fonts(style.face,style.dpi);
    // One pass for every text: each on its own would cost several times as much.
    const auto write=[&](COLORREF text,COLORREF quiet){
        for(const auto& part:parts){
            const RECT area{dip(part.area.left,style.dpi),dip(part.area.top,style.dpi),dip(part.area.right,style.dpi),
                dip(part.area.bottom,style.dpi)};
            if(const auto font=fonts.of(part.size))ui::label(picture->dc,part.text,area,font,part.ink==Ink::text?text:quiet,
                DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|(part.centred?DT_CENTER:DT_LEFT));
        }
    };
    if(!style.transparent){
        // What is drawn has no transparency. The same shape in white on black tells how much of each pixel it covers.
        auto shape=canvas();
        if(!shape||!*shape)return nullptr;
        ui::fill(shape->dc,all,RGB(0,0,0));
        ui::card(shape->dc,all,radius,RGB(255,255,255),RGB(255,255,255));
        ui::fill(picture->dc,all,theme.line); // Under the edge, so that it keeps its colour as it fades out.
        ui::card(picture->dc,all,radius,theme.base,theme.line);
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
