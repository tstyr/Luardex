#include "desktop/widget_picture.h"
#include "graphics/design.h"
#include <new>

namespace dx {
namespace {
using Ink=WidgetInk;
constexpr std::array dayNames{L"日",L"月",L"火",L"水",L"木",L"金",L"土"};
struct Piece {
    std::wstring text;
    RECT area; // DIP.
    int size;
    Ink ink;
    UINT align{DT_LEFT};
    bool strong{}; // Larger ones are so anyway.
};
struct Shape {
    enum class Kind { pill,rule,ring,sign,range,graph } kind{};
    RECT area{}; // DIP.
    Ink ink{};
    double from{},to{};            // Of a range and, up to `to`, of a ring: parts of the whole.
    WidgetContent::Sign sign{};
    std::vector<double> values{};  // Of a graph.
};
// What a widget consists of. The shapes lie under the texts.
struct Parts { std::vector<Piece> texts;std::vector<Shape> shapes; };
constexpr int inset=16;      // DIP, from the edge of the widget to what it says.
constexpr int ringThick=6,ringThickLarge=9,ringThickSmall=4,lineThick=2;

Ink dayInk(int column,Ink otherwise) { return column==0?Ink::sunday:column==6?Ink::saturday:otherwise; }

class Layout {
public:
    Layout(const WidgetStyle& style,const WidgetContent& content):content_(content),size_(style.size),
        wide_(style.size==WidgetSize::standard?builtInWidgetWidth:builtInWidgetSizes[static_cast<size_t>(style.size)].cx) {
        switch(style.kind){
        case BuiltInWidget::clock:clock();break;
        case BuiltInWidget::weather:weather();break;
        case BuiltInWidget::stats:stats();break;
        }
    }
    Parts parts;
private:
    const WidgetContent& content_;
    WidgetSize size_;
    int wide_;

    std::wstring line(size_t at) const { return at<content_.lines.size()?content_.lines[at]:std::wstring{}; }
    void say(std::wstring text,int left,int top,int right,int high,int size,Ink ink,UINT align=DT_LEFT,bool strong=false) {
        if(!text.empty())parts.texts.push_back({std::move(text),{left,top,right,top+high},size,ink,align,strong});
    }
    void shape(Shape::Kind kind,RECT area,Ink ink,double from=0,double to=0) { parts.shapes.push_back({kind,area,ink,from,to}); }
    void rule(int top) { shape(Shape::Kind::rule,{inset,top,wide_-inset,top+1},Ink::track); }
    void sign(const WidgetContent::Sign& what,int left,int top,int side) {
        if(what.condition)parts.shapes.push_back({Shape::Kind::sign,{left,top,left+side,top+side},Ink::cloud,0,0,what});
    }
    // A number of the calendar, in a disc for today.
    void day(std::wstring text,int column,int left,int top,int each,int high,int size,bool today) {
        constexpr int disc=24;
        const int middle=left+each/2,above=top+(high-disc)/2;
        if(today)shape(Shape::Kind::pill,{middle-disc/2,above,middle-disc/2+disc,above+disc},Ink::pill);
        say(std::move(text),left,top,left+each,high,size,today?Ink::onPill:dayInk(column,Ink::text),DT_CENTER,today);
    }
    void clock() {
        const bool standard=size_==WidgetSize::standard,large=size_==WidgetSize::large;
        if(size_==WidgetSize::compact){
            say(line(2),inset,15,wide_-inset,20,14,Ink::accent,DT_LEFT,true);
            say(line(0),inset-1,40,wide_,56,44,Ink::text);
            say(line(1),inset,109,wide_-inset,22,15,Ink::quiet);
            return;
        }
        if(standard){
            say(line(1),18,10,237,20,13,Ink::accent,DT_LEFT,true);
            say(line(0),17,29,237,50,40,Ink::text);
        }else{
            say(line(0),inset-1,11,184,62,50,Ink::text);
            say(line(2),176,20,wide_-inset,22,14,Ink::accent,DT_RIGHT,true);
            say(line(1),176,42,wide_-inset,22,15,Ink::quiet,DT_RIGHT);
        }
        // The columns of the standard one reach as far to the left of the text as their signs are narrower than they are.
        const int each=standard?32:40,first=standard?9:inset,names=standard?84:large?86:85;
        const auto column=[&](int at){return first+at*each;};
        for(int i=0;i<7;++i)say(dayNames[static_cast<size_t>(i)],column(i),names,column(i)+each,20,12,dayInk(i,Ink::quiet),DT_CENTER,true);
        if(large){
            constexpr int row=30;
            for(int number=1;number<=std::min(content_.length,31);++number){
                const int cell=content_.first+number-1;
                day(std::to_wstring(number),cell%7,column(cell%7),112+cell/7*row,each,24,14,number==content_.today);
            }
            return;
        }
        const size_t days=standard?2:3; // After the time, the date and, where it has one, the name of the day.
        for(int i=0;i<7;++i)day(line(static_cast<size_t>(i)+days),i,column(i),standard?107:109,each,24,standard?13:14,i==content_.dayOfWeek);
    }
    void weather() {
        constexpr wchar_t credit[]=L"open-meteo.com";
        const bool known=content_.sky.condition.has_value();
        if(size_==WidgetSize::standard){
            if(!content_.brief[0].empty()){
                say(content_.brief[0],inset-1,18,98,50,40,Ink::text);
                say(content_.brief[2].empty()?L"天気":content_.brief[2],100,12,192,20,13,Ink::text,DT_LEFT,true);
                say(content_.brief[1],100,32,192,20,13,Ink::text);
                say(credit,100,54,192,18,11,Ink::quiet);
                sign(content_.sky,195,21,44);
                return;
            }
            const int right=known?184:237;
            say(L"天気",18,9,right,21,13,Ink::quiet);
            say(line(0),18,29,right,28,18,Ink::text);
            say(credit,18,57,right,20,12,Ink::quiet);
            sign(content_.sky,191,21,44);
            return;
        }
        if(size_==WidgetSize::compact){
            say(line(0),inset,12,wide_-inset,20,13,Ink::text,DT_LEFT,true);
            say(line(1),inset-1,30,known?96:wide_-inset,46,38,Ink::text);
            sign(content_.sky,98,36,34);
            say(line(2),inset,77,wide_-inset,20,14,Ink::text);
            say(line(3),inset,97,wide_-8,18,12,Ink::quiet);
            say(credit,inset,116,wide_-inset,18,11,Ink::quiet);
            return;
        }
        say(line(1),inset-1,8,98,48,40,Ink::text);
        sign(content_.sky,100,14,36);
        say(line(0),142,12,wide_-inset,21,14,Ink::text,DT_RIGHT,true);
        say(line(2),142,33,wide_-inset,20,13,Ink::text,DT_RIGHT);
        say(line(3),inset,56,190,18,12,Ink::quiet);
        say(credit,190,56,wide_-inset,18,11,Ink::quiet,DT_RIGHT);
        const int each=(wide_-2*inset)/static_cast<int>(widgetHours);
        for(size_t i=0;i<content_.hours.size();++i){
            const int left=inset+static_cast<int>(i)*each;
            const auto& hour=content_.hours[i];
            say(hour[0],left,78,left+each,17,12,Ink::quiet,DT_CENTER);
            // The word stands in for a sign that is not known.
            if(i<content_.hourSigns.size()&&content_.hourSigns[i].condition)sign(content_.hourSigns[i],left+(each-20)/2,96,20);
            else say(hour[1],left,96,left+each,20,14,Ink::text,DT_CENTER);
            say(hour[2],left,117,left+each,20,14,Ink::text,DT_CENTER,true);
        }
        if(!content_.days.empty())rule(145);
        // Every bar lies between the lowest and the highest of all days.
        std::optional<int> lowest,highest;
        for(const auto& range:content_.ranges)for(const auto& value:{range.low,range.high})if(value){
            lowest=std::min(lowest.value_or(*value),*value);highest=std::max(highest.value_or(*value),*value);
        }
        for(size_t i=0;i<content_.days.size();++i){
            const int top=150+static_cast<int>(i)*30;
            const auto& entry=content_.days[i];
            say(entry[0],inset,top,102,26,14,Ink::text);
            if(i<content_.daySigns.size()&&content_.daySigns[i].condition)sign(content_.daySigns[i],104,top+3,20);
            else say(entry[1],96,top,132,26,14,Ink::text,DT_CENTER);
            const auto range=i<content_.ranges.size()?content_.ranges[i]:WidgetContent::Range{};
            if(!range.low||!range.high){say(entry[2],170,top,wide_-inset,26,14,Ink::text,DT_RIGHT);continue;}
            const double span=std::max(1,*highest-*lowest);
            say(weatherDegrees(range.low),134,top,170,26,14,Ink::quiet,DT_RIGHT);
            shape(Shape::Kind::range,{180,top+11,250,top+15},Ink::cool,(*range.low-*lowest)/span,(*range.high-*lowest)/span);
            say(weatherDegrees(range.high),256,top,wide_-inset,26,14,Ink::text,DT_RIGHT,true);
        }
    }
    int level(size_t at) const { return at<content_.levels.size()?content_.levels[at]:-1; }
    void gauge(size_t at,RECT area) { shape(Shape::Kind::ring,area,at?Ink::second:Ink::first,0,level(at)/100.); }
    void stats() {
        constexpr std::array names{L"CPU",L"RAM"};
        if(content_.levels.empty()){ // Only words.
            if(size_==WidgetSize::standard)say(line(0),18,9,237,31,14,Ink::text);
            return;
        }
        if(size_==WidgetSize::standard){
            for(size_t at=0;at<2;++at){
                const int left=inset+static_cast<int>(at)*114;
                gauge(at,{left,11,left+27,38});
                say(names[at],left+35,9,left+64,31,12,Ink::quiet);
                say(percentText(level(at)),left+67,9,left+114,31,16,Ink::text,DT_LEFT,true);
            }
            return;
        }
        const bool large=size_==WidgetSize::large;
        for(size_t at=0;at<2;++at){
            if(large){
                const int left=36+static_cast<int>(at)*144;
                gauge(at,{left,18,left+96,114});
                say(line(at),left+10,45,left+86,30,22,Ink::text,DT_CENTER);
                say(names[at],left+10,71,left+86,18,12,Ink::quiet,DT_CENTER);
                continue;
            }
            const int top=17+static_cast<int>(at)*60;
            gauge(at,{inset,top,inset+54,top+54});
            say(names[at],82,top+6,144,18,12,Ink::quiet);
            say(line(at),82,top+22,144,26,20,Ink::text);
        }
        if(size_==WidgetSize::compact)return;
        const RECT graph=large?RECT{inset,164,wide_-inset,wide_-inset}:RECT{156,44,wide_-inset,130};
        say(L"CPU の推移",graph.left,graph.top-26,graph.right,20,12,Ink::quiet);
        shape(Shape::Kind::rule,{graph.left,graph.bottom-1,graph.right,graph.bottom},Ink::track);
        // The latest at the right edge. Before there are enough the line begins further in.
        const auto& history=content_.history;
        const size_t most=std::max(history.size(),large?widgetLargeHistory:widgetWideHistory);
        if(history.size()<2)return;
        Shape line{Shape::Kind::graph,graph,Ink::first};
        line.area.left=graph.right-static_cast<LONG>((graph.right-graph.left)*static_cast<LONG>(history.size()-1)/static_cast<LONG>(most-1));
        for(const int value:history)line.values.push_back(std::clamp(value,0,100)/100.);
        parts.shapes.push_back(std::move(line));
    }
};

class Fonts {
public:
    Fonts(const std::wstring& face,UINT dpi):face_(face.empty()?L"Segoe UI":face),dpi_(dpi){}
    Fonts(const Fonts&)=delete;
    Fonts& operator=(const Fonts&)=delete;
    ~Fonts(){for(const auto& each:made_)DeleteObject(each.font);}
    HFONT of(int size,int weight) {
        for(const auto& each:made_)if(each.size==size&&each.weight==weight)return each.font;
        const auto font=CreateFontW(-dip(size,dpi_),0,0,0,weight,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,face_.c_str());
        if(font)made_.push_back({size,weight,font});
        return font;
    }
private:
    std::wstring face_;
    UINT dpi_;
    struct Made { int size,weight; HFONT font; };
    std::vector<Made> made_;
};

int weightOf(const Piece& piece) { return piece.strong||piece.size>16?FW_SEMIBOLD:FW_NORMAL; }

// How a shape is coloured.
struct Paints {
    std::array<COLORREF,static_cast<size_t>(Ink::count)> of{};
    bool plain{};      // Few colours: what is filled is told from the rest by its thickness, and nothing is shaded.
    COLORREF operator[](Ink which) const { return of[static_cast<size_t>(which)]; }
};
// Before the texts: these go to the picture itself, which must not be done within the pass.
void drawShapes(HDC dc,const std::vector<Shape>& shapes,const Paints& paint,UINT dpi) {
    const auto px=[&](LONG value){return dip(static_cast<int>(value),dpi);};
    for(const auto& each:shapes){
        const RECT area{px(each.area.left),px(each.area.top),px(each.area.right),px(each.area.bottom)};
        switch(each.kind){
        case Shape::Kind::pill:ui::tempRangeBar(dc,area,0,1,CLR_INVALID,paint[each.ink],paint[each.ink]);break;
        case Shape::Kind::rule:ui::fill(dc,{area.left,area.top,area.right,area.top+std::max(1,px(1))},paint[each.ink]);break;
        case Shape::Kind::ring:{
            const LONG side=each.area.right-each.area.left;
            const int thick=px(side<40?ringThickSmall:side<80?ringThick:ringThickLarge),thin=std::max(1,px(1));
            if(paint.plain){
                RECT line=area;InflateRect(&line,-(thick-thin)/2,-(thick-thin)/2);
                ui::ringGauge(dc,line,-1,paint[Ink::track],paint[Ink::track],static_cast<float>(thin));
            }
            ui::ringGauge(dc,area,each.to,paint.plain?CLR_INVALID:paint[Ink::track],paint[each.ink],static_cast<float>(thick));
            break;
        }
        case Shape::Kind::sign:{
            const auto condition=*each.sign.condition;
            const bool wet=condition==WeatherCondition::rain||condition==WeatherCondition::snow;
            const bool moon=each.sign.night&&(condition==WeatherCondition::clear||condition==WeatherCondition::partlyCloudy);
            // A moon is as pale as the clouds, and in front of it one has to be told from it.
            ui::weatherGlyph(dc,condition,each.sign.night,area,paint[each.ink],paint[wet?Ink::water:moon?Ink::moon:Ink::sun]);
            break;
        }
        case Shape::Kind::range:{
            const int middle=(area.top+area.bottom)/2;
            if(paint.plain)ui::fill(dc,{area.left,middle,area.right,middle+std::max(1,px(1))},paint[Ink::track]);
            ui::tempRangeBar(dc,area,each.from,each.to,paint.plain?CLR_INVALID:paint[Ink::track],paint[Ink::cool],paint[Ink::warm]);
            break;
        }
        case Shape::Kind::graph:ui::areaSparkline(dc,area,each.values,paint[each.ink],static_cast<float>(px(lineThick)),!paint.plain);break;
        }
    }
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

WidgetInks widgetInks(const WidgetStyle& style,const WidgetContent& content) {
    constexpr COLORREF white=RGB(255,255,255),black=RGB(0,0,0);
    WidgetInks result;
    const auto set=[&](Ink which,COLORREF value){result.ink[static_cast<size_t>(which)]=value;};
    if(style.contrast){
        const auto& scheme=*style.contrast;
        result.top=result.bottom=scheme.base;
        result.border=result.light=scheme.text;
        result.ink.fill(scheme.text);
        set(Ink::pill,scheme.fill);set(Ink::onPill,scheme.onFill);
        for(const auto which:{Ink::first,Ink::second,Ink::cool,Ink::warm})set(which,scheme.fill);
        return result;
    }
    const bool light=style.look==WidgetLook::light,coloured=style.look==WidgetLook::accent;
    const auto& theme=light?ui::day:ui::night;
    result.top=theme.base;
    COLORREF text=theme.text,quiet=theme.quiet;
    if(coloured){
        // White has to be read on it, whichever colour was chosen.
        text=white;
        result.top=ui::readable(style.accent,black,white,5.5);
        quiet=ui::mix(result.top,white,.72);
    }
    result.bottom=ui::widgetShade(result.top,light);
    if(style.kind==BuiltInWidget::weather&&content.sky.condition){
        const auto sky=ui::weatherSkyColors(*content.sky.condition,content.sky.night,light);
        // The chosen colour still tells in the sky.
        const auto over=[&](COLORREF value){return coloured?ui::readable(ui::mix(value,result.top,.4),black,white,5):value;};
        result.bottom=over(sky.bottom);result.top=over(sky.top);
        text=sky.text;quiet=sky.quiet;
    }
    // Towards the ink of the card until it can be read on all of it. A mark needs less than a word.
    const COLORREF towards=light?black:white;
    const auto word=[&](COLORREF value){return ui::readableOver(value,towards,result.top,result.bottom);};
    const auto mark=[&](COLORREF value){return ui::readableOver(value,towards,result.top,result.bottom,3);};
    result.border=light?theme.line:ui::mix(result.bottom,white,.16);
    result.light=white;
    set(Ink::text,word(text));set(Ink::quiet,word(quiet));
    set(Ink::accent,word(coloured?ui::mix(result.top,white,.88):light?RGB(200,40,34):RGB(255,105,97)));
    set(Ink::sunday,word(coloured?quiet:light?RGB(190,50,44):RGB(255,130,122)));
    set(Ink::saturday,word(coloured?quiet:light?RGB(28,98,186):RGB(130,184,255)));
    set(Ink::pill,coloured?white:ui::readable(RGB(255,69,58),black,white));
    set(Ink::onPill,coloured?result.top:white);
    set(Ink::cloud,mark(light?RGB(104,118,142):white));
    set(Ink::moon,mark(light?RGB(70,84,150):RGB(255,226,150)));
    set(Ink::sun,mark(light?RGB(222,134,0):RGB(255,208,38)));
    set(Ink::water,mark(light?RGB(20,120,200):RGB(140,212,255)));
    set(Ink::first,mark(coloured?white:light?RGB(20,146,92):RGB(76,217,148)));
    set(Ink::second,mark(coloured?ui::mix(result.top,white,.66):light?RGB(206,110,0):RGB(255,166,48)));
    set(Ink::cool,mark(light?RGB(30,136,208):RGB(110,200,255)));
    set(Ink::warm,mark(light?RGB(222,110,20):RGB(255,184,64)));
    set(Ink::track,ui::mix(result.bottom,towards,light?.12:.2));
    return result;
}

std::unique_ptr<ui::DibCanvas> drawWidget(const WidgetStyle& style,SIZE size,const WidgetContent& content) {
    const auto canvas=[&]{return std::unique_ptr<ui::DibCanvas>(new(std::nothrow) ui::DibCanvas(size.cx,size.cy));};
    auto picture=canvas();
    if(!picture||!*picture)return nullptr;
    const RECT all{0,0,size.cx,size.cy};
    const size_t count=static_cast<size_t>(size.cx)*static_cast<size_t>(size.cy);
    const int radius=dip(ui::widgetRadius,style.dpi);
    const auto inks=widgetInks(style,content);
    const Layout layout(style,content);
    Fonts fonts(style.face,style.dpi);
    // One pass for every text: each on its own would cost several times as much.
    const auto write=[&](const Paints& paint){
        ui::onePass(picture->dc,all,[&]{
            for(const auto& piece:layout.parts.texts){
                const RECT area{dip(piece.area.left,style.dpi),dip(piece.area.top,style.dpi),dip(piece.area.right,style.dpi),
                    dip(piece.area.bottom,style.dpi)};
                if(const auto font=fonts.of(piece.size,weightOf(piece)))ui::label(picture->dc,piece.text,area,font,paint[piece.ink],
                    DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|piece.align);
            }
        });
    };
    if(style.look!=WidgetLook::clear||style.contrast){
        // What is drawn has no transparency. The same shape in white on black tells how much of each pixel it covers.
        auto shape=canvas();
        if(!shape||!*shape)return nullptr;
        ui::fill(shape->dc,all,RGB(0,0,0));
        ui::card(shape->dc,all,radius,RGB(255,255,255),RGB(255,255,255));
        ui::fill(picture->dc,all,inks.border); // Under the edge, so that it keeps its colour as it fades out.
        ui::widgetSurface(picture->dc,all,radius,inks.top,inks.bottom,inks.border,inks.light,style.contrast.has_value());
        const Paints paint{inks.ink,style.contrast.has_value()};
        drawShapes(picture->dc,layout.parts.shapes,paint,style.dpi);
        write(paint);
        if(!GdiFlush())return nullptr;
        for(size_t i=0;i<count;++i){
            const DWORD pixel=picture->pixels[i];
            picture->pixels[i]=premultiplied(pixel>>16&255,pixel>>8&255,pixel&255,shape->pixels[i]&255);
        }
        return picture;
    }
    // Only text and marks, over a soft shadow. Three inks are drawn in a channel each on black, which then holds how much
    // of the pixel it covers: the bright one, the pale one and the colour of the widget. Black leaves a hole, through which
    // the shadow shows: the number in the disc of today.
    constexpr COLORREF bright=RGB(255,0,0),pale=RGB(0,255,0),tint=RGB(0,0,255),faint=RGB(0,80,0);
    Paints paint;
    paint.of.fill(bright);
    const auto set=[&](Ink which,COLORREF value){paint.of[static_cast<size_t>(which)]=value;};
    for(const auto which:{Ink::quiet,Ink::sunday,Ink::saturday})set(which,pale);
    for(const auto which:{Ink::accent,Ink::sun,Ink::moon,Ink::first})set(which,tint);
    set(Ink::onPill,RGB(0,0,0));set(Ink::track,faint);
    ui::fill(picture->dc,all,RGB(0,0,0));
    drawShapes(picture->dc,layout.parts.shapes,paint,style.dpi);
    write(paint);
    if(!GdiFlush())return nullptr;
    std::vector<BYTE> shade(count);
    for(size_t i=0;i<count;++i){
        const DWORD pixel=picture->pixels[i];
        shade[i]=static_cast<BYTE>(std::min<unsigned>(255,(pixel>>16&255)+(pixel>>8&255)+(pixel&255)));
    }
    soften(shade,size,std::max(2,dip(3,style.dpi)));
    // The pale ink needs more light than on a card to be told from a bright wallpaper, and so does a coloured one.
    const auto& night=ui::night;
    const std::array<COLORREF,4> colours{night.text,ui::mix(night.quiet,night.text,.7),
        style.kind==BuiltInWidget::clock?RGB(255,150,142):style.kind==BuiltInWidget::weather?RGB(255,214,64):RGB(120,232,178),night.sidebar};
    const size_t drop=static_cast<size_t>(std::max(1,dip(1,style.dpi)))*static_cast<size_t>(size.cx);
    for(size_t i=0;i<count;++i){
        const DWORD pixel=picture->pixels[i];
        std::array<unsigned,4> part{pixel>>16&255,pixel>>8&255,pixel&255,0};
        unsigned left=255;
        for(size_t at=0;at<3;++at){part[at]=std::min(part[at],left);left-=part[at];}
        // Thin strokes leave little once softened, so it is made stronger again.
        const unsigned under=i<drop?0:std::min<unsigned>(shadowMost,shade[i-drop]*6u);
        part[3]=under*left/255;
        const unsigned alpha=255-left+part[3];
        const auto channel=[&](int shift){
            unsigned sum=127;
            for(size_t at=0;at<4;++at)sum+=part[at]*(colours[at]>>shift&255);
            return std::min(alpha,sum/255);
        };
        picture->pixels[i]=alpha<<24|channel(0)<<16|channel(8)<<8|channel(16); // A COLORREF has red lowest.
    }
    return picture;
}
}
