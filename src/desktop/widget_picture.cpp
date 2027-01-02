#include "desktop/widget_picture.h"
#include "graphics/design.h"
#include <objidl.h>
#include <gdiplus.h>
#include <new>

namespace dx {
std::vector<MediaWidgetButton> mediaWidgetButtons(WidgetSize size,bool active,bool cover) {
    if(!active)return {};
    if(cover){
        switch(size){
        case WidgetSize::standard:
            return {{2,{151,72,177,98},false},{1,{181,72,207,98},true},{3,{211,72,237,98},false}};
        case WidgetSize::compact:
            return {{2,{18,108,46,136},false},{1,{56,104,92,140},true},{3,{102,108,130,136},false}};
        case WidgetSize::wide:
            return {{2,{194,60,224,90},false},{1,{230,58,262,90},true},{3,{268,60,298,90},false}};
        case WidgetSize::large:
            return {{2,{78,260,114,296},false},{1,{134,254,178,298},true},{3,{198,260,234,296},false}};
        }
        return {};
    }
    switch(size){
    case WidgetSize::standard:
        return {{2,{151,72,177,98},false},{1,{181,72,207,98},true},{3,{211,72,237,98},false}};
    case WidgetSize::compact:
        return {{1,{96,25,132,61},true}};
    case WidgetSize::wide:
        return {{2,{145,70,175,100},false},{1,{190,70,220,100},true},{3,{235,70,265,100},false}};
    case WidgetSize::large:
        return {{2,{78,260,114,296},false},{1,{134,254,178,298},true},{3,{198,260,234,296},false}};
    }
    return {};
}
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
struct Mark {
    ui::Glyph glyph{};
    RECT area{}; // DIP.
    Ink ink{};
};
struct Shape {
    enum class Kind { pill,rule,ring,sign,range,graph,progress,artwork,transport } kind{};
    RECT area{}; // DIP.
    Ink ink{};
    double from{},to{};            // Of a range/progress and, up to `to`, of a ring: parts of the whole.
    WidgetContent::Sign sign{};
    std::vector<double> values{};  // Of a graph.
    int radius{};                  // Of artwork, in DIP.
    int command{};                 // Of transport: 1 play/pause, 2 previous, 3 next.
    bool playing{};                // Of transport play/pause glyph.
    std::shared_ptr<const WidgetImage> image;
};
// What a widget consists of. The shapes lie under the texts and icons.
struct Parts { std::vector<Piece> texts;std::vector<Mark> marks;std::vector<Shape> shapes; };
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
        case BuiltInWidget::media:
            if(content_.media&&content_.media->cover&&!style.contrast)mediaCover();
            else media(style.look==WidgetLook::clear||style.contrast.has_value());
            break;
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
    void mark(ui::Glyph glyph,RECT area,Ink ink) { parts.marks.push_back({glyph,area,ink}); }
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
    void artworkBox(RECT area,int radius,const std::shared_ptr<const WidgetImage>& image,bool noPhoto) {
        Shape box{Shape::Kind::artwork,area,Ink::track};
        box.radius=radius;
        if(!noPhoto)box.image=image;
        parts.shapes.push_back(std::move(box));
        if(noPhoto||!image){
            const int side=std::max(14,static_cast<int>(std::min(width(area),height(area)))*45/100);
            const int x=area.left+(static_cast<int>(width(area))-side)/2,y=area.top+(static_cast<int>(height(area))-side)/2;
            mark(ui::Glyph::music,{x,y,x+side,y+side},Ink::accent);
        }
    }
    void transportButtons(const WidgetContent::Media& info,bool cover=false) {
        for(const auto& button:mediaWidgetButtons(size_,info.active,cover)){
            if(button.primary)shape(Shape::Kind::pill,button.area,Ink::pill);
            const bool usable=button.command==2?info.canPrevious:button.command==3?info.canNext:info.canToggle;
            const Ink ink=button.primary?Ink::onPill:usable?Ink::text:Ink::quiet;
            Shape glyph{Shape::Kind::transport,button.area,ink};
            glyph.command=button.command;
            glyph.playing=info.playing;
            parts.shapes.push_back(std::move(glyph));
        }
    }
    static std::wstring mediaSubtitle(const std::wstring& artist,const WidgetContent::Media& info) {
        std::wstring text=artist;
        if(!info.album.empty())text+=(text.empty()?L"":L" · ")+info.album;
        return text;
    }
    void mediaCover() {
        WidgetContent::Media fallback;
        fallback.active=!line(0).empty();
        fallback.canToggle=fallback.active;
        const auto& info=content_.media?*content_.media:fallback;
        const std::wstring title=line(0),subtitle=mediaSubtitle(line(1),info);
        if(size_==WidgetSize::standard){
            if(!info.active){
                mark(ui::Glyph::music,{18,22,48,52},Ink::quiet);
                say(L"メディア",60,24,wide_-inset,18,12,Ink::accent,DT_LEFT,true);
                say(title.empty()?L"再生中のメディアなし":title,60,44,wide_-inset,22,14,Ink::text,DT_LEFT,true);
                return;
            }
            say(title,inset,26,wide_-inset,22,15,Ink::text,DT_LEFT,true);
            say(subtitle,inset,48,wide_-inset,17,12,Ink::quiet);
            if(info.hasTimeline){
                say(info.elapsed+L" / "+info.duration,inset,65,140,16,11,Ink::quiet);
                shape(Shape::Kind::progress,{inset,84,138,88},Ink::pill,0,info.progress);
            }
            transportButtons(info,true);
            return;
        }
        if(size_==WidgetSize::compact){
            if(!info.active){
                mark(ui::Glyph::music,{50,22,98,70},Ink::quiet);
                say(L"メディア",14,90,wide_-14,18,11,Ink::accent,DT_LEFT,true);
                say(L"再生なし",14,109,wide_-14,23,14,Ink::text,DT_LEFT,true);
                return;
            }
            if(!info.art)mark(ui::Glyph::music,{52,14,96,54},Ink::quiet);
            say(title,14,60,wide_-14,22,15,Ink::text,DT_LEFT,true);
            say(subtitle,14,81,wide_-14,15,11,Ink::quiet);
            if(info.hasTimeline)shape(Shape::Kind::progress,{14,98,wide_-14,101},Ink::pill,0,info.progress);
            transportButtons(info,true);
            return;
        }
        if(size_==WidgetSize::wide){
            if(!info.active){
                mark(ui::Glyph::music,{20,24,62,66},Ink::quiet);
                say(L"メディア",76,26,wide_-18,18,12,Ink::accent,DT_LEFT,true);
                say(title.empty()?L"再生中のメディアなし":title,76,48,wide_-18,24,15,Ink::text,DT_LEFT,true);
                say(line(1).empty()?L"音楽や動画を再生すると表示します":line(1),76,74,wide_-18,20,12,Ink::quiet);
                return;
            }
            if(!info.art)mark(ui::Glyph::music,{250,14,292,56},Ink::quiet);
            say(title,18,46,184,26,16,Ink::text,DT_LEFT,true);
            say(subtitle,18,72,184,20,12,Ink::quiet);
            transportButtons(info,true);
            if(info.hasTimeline){
                say(info.elapsed,18,116,56,17,11,Ink::quiet);
                shape(Shape::Kind::progress,{60,123,252,127},Ink::pill,0,info.progress);
                say(info.duration,256,116,wide_-18,17,11,Ink::quiet,DT_RIGHT);
            }
            return;
        }
        // Large (312 x 312): upper half is unobstructed full-bleed cover art, lower half holds blurred controls.
        const UINT align=info.leftAlign?DT_LEFT:DT_CENTER;
        if(!info.active){
            mark(ui::Glyph::music,{116,46,196,126},Ink::quiet);
            say(L"メディア",20,184,wide_-20,20,12,Ink::accent,align,true);
            say(title.empty()?L"再生中のメディアなし":title,20,208,wide_-20,26,16,Ink::text,align,true);
            say(line(1).empty()?L"音楽や動画を再生すると表示します":line(1),20,238,wide_-20,20,12,Ink::quiet,align);
            return;
        }
        if(!info.art)mark(ui::Glyph::music,{116,42,196,122},Ink::quiet);
        say(title,20,176,wide_-20,30,20,Ink::text,align,true);
        say(subtitle,20,206,wide_-20,20,13,Ink::quiet,align);
        if(info.hasTimeline){
            say(info.elapsed,20,234,58,14,11,Ink::quiet);
            shape(Shape::Kind::progress,{62,239,250,243},Ink::pill,0,info.progress);
            say(info.duration,254,234,wide_-20,14,11,Ink::quiet,DT_RIGHT);
        }
        transportButtons(info,true);
    }
    void media(bool noPhoto) {
        WidgetContent::Media fallback;
        fallback.active=!line(0).empty();
        fallback.canToggle=fallback.active;
        const auto& info=content_.media?*content_.media:fallback;
        const std::wstring title=line(0),subtitle=mediaSubtitle(line(1),info);
        if(size_==WidgetSize::standard){
            artworkBox({inset,14,inset+52,66},10,info.art,noPhoto);
            if(!info.active){
                say(L"メディア",80,18,wide_-inset,18,12,Ink::quiet,DT_LEFT,true);
                say(title.empty()?L"再生中のメディアなし":title,80,38,wide_-inset,22,14,Ink::text,DT_LEFT,true);
                return;
            }
            say(title,80,14,wide_-inset,22,14,Ink::text,DT_LEFT,true);
            say(subtitle,80,36,wide_-inset,17,12,Ink::quiet);
            if(info.hasTimeline){
                say(info.elapsed+L" / "+info.duration,80,53,wide_-inset,16,11,Ink::quiet);
                shape(Shape::Kind::progress,{inset,83,138,87},Ink::pill,0,info.progress);
            }
            transportButtons(info);
            return;
        }
        if(size_==WidgetSize::compact){
            artworkBox({inset,16,inset+54,70},12,info.art,noPhoto);
            if(!info.active){
                say(L"メディア",inset,80,wide_-inset,18,12,Ink::accent,DT_LEFT,true);
                say(L"再生なし",inset,100,wide_-inset,22,14,Ink::text,DT_LEFT,true);
                return;
            }
            transportButtons(info);
            say(title,inset,78,wide_-inset,21,14,Ink::text,DT_LEFT,true);
            say(subtitle,inset,99,wide_-inset,18,12,Ink::quiet);
            if(info.hasTimeline)shape(Shape::Kind::progress,{inset,124,wide_-inset,128},Ink::pill,0,info.progress);
            return;
        }
        if(size_==WidgetSize::wide){
            artworkBox({inset,16,inset+84,100},14,info.art,noPhoto);
            if(!info.active){
                say(L"メディア",114,26,wide_-inset,18,12,Ink::accent,DT_LEFT,true);
                say(title.empty()?L"再生中のメディアなし":title,114,48,wide_-inset,24,15,Ink::text,DT_LEFT,true);
                say(line(1).empty()?L"音楽や動画を再生すると表示します":line(1),114,74,wide_-inset,20,12,Ink::quiet);
                return;
            }
            say(title,114,18,wide_-inset,26,16,Ink::text,DT_LEFT,true);
            say(subtitle,114,44,wide_-inset,20,13,Ink::quiet);
            transportButtons(info);
            if(info.hasTimeline){
                say(info.elapsed,inset,117,56,17,11,Ink::quiet);
                shape(Shape::Kind::progress,{60,124,252,128},Ink::pill,0,info.progress);
                say(info.duration,256,117,wide_-inset,17,11,Ink::quiet,DT_RIGHT);
            }
            return;
        }
        // Large (312 x 312).
        const UINT align=info.leftAlign?DT_LEFT:DT_CENTER;
        artworkBox(info.leftAlign?RECT{20,18,168,166}:RECT{82,18,230,166},16,info.art,noPhoto);
        if(!info.active){
            say(L"メディア",20,186,wide_-20,20,12,Ink::accent,align,true);
            say(title.empty()?L"再生中のメディアなし":title,20,210,wide_-20,26,16,Ink::text,align,true);
            say(line(1).empty()?L"音楽や動画を再生すると表示します":line(1),20,240,wide_-20,20,12,Ink::quiet,align);
            return;
        }
        say(title,20,176,wide_-20,28,18,Ink::text,align,true);
        say(subtitle,20,204,wide_-20,20,13,Ink::quiet,align);
        if(info.hasTimeline){
            say(info.elapsed,20,234,58,14,11,Ink::quiet);
            shape(Shape::Kind::progress,{62,239,250,243},Ink::pill,0,info.progress);
            say(info.duration,254,234,wide_-20,14,11,Ink::quiet,DT_RIGHT);
        }
        transportButtons(info);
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
    bool clear{};      // Without a card: no filled photo or box behind the icons.
    COLORREF border{CLR_INVALID};
    bool frosted{};    // Translucent white track and pure white fill over blurred artwork.
    COLORREF operator[](Ink which) const { return of[static_cast<size_t>(which)]; }
};
void drawWidgetPhoto(HDC dc,const RECT& area,int radius,const WidgetImage& image,COLORREF border) {
    if(width(area)<=1||height(area)<=1||image.width<=0||image.height<=0)return;
    Gdiplus::Bitmap bitmap(image.width,image.height,image.width*4,PixelFormat32bppARGB,
        const_cast<BYTE*>(reinterpret_cast<const BYTE*>(image.pixels.data())));
    if(bitmap.GetLastStatus()!=Gdiplus::Ok)return;
    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const float left=static_cast<float>(area.left),top=static_cast<float>(area.top);
    const float w=static_cast<float>(width(area)),h=static_cast<float>(height(area));
    const float d=std::clamp(static_cast<float>(radius)*2.f,2.f,std::min(w,h));
    Gdiplus::GraphicsPath mask;
    mask.AddArc(left,top,d,d,180,90);
    mask.AddArc(left+w-d,top,d,d,270,90);
    mask.AddArc(left+w-d,top+h-d,d,d,0,90);
    mask.AddArc(left,top+h-d,d,d,90,90);
    mask.CloseFigure();
    const float scale=std::max(w/static_cast<float>(image.width),h/static_cast<float>(image.height));
    const float x=left+(w-static_cast<float>(image.width)*scale)*.5f;
    const float y=top+(h-static_cast<float>(image.height)*scale)*.5f;
    Gdiplus::ImageAttributes attributes;
    attributes.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    Gdiplus::TextureBrush texture(&bitmap,Gdiplus::Rect(0,0,image.width,image.height),&attributes);
    Gdiplus::Matrix transform(scale,0,0,scale,x,y);
    texture.SetTransform(&transform);
    graphics.FillPath(&texture,&mask);
    if(border!=CLR_INVALID){
        Gdiplus::Pen pen(Gdiplus::Color(70,GetRValue(border),GetGValue(border),GetBValue(border)),1.f);
        graphics.DrawPath(&pen,&mask);
    }
}
void drawTransportGlyph(HDC dc,RECT area,int command,bool playing,COLORREF tint) {
    const float w=static_cast<float>(width(area)),h=static_cast<float>(height(area));
    const float side=std::min(w,h);
    if(side<=2.f)return;
    const float cx=static_cast<float>(area.left)+w*0.5f;
    const float cy=static_cast<float>(area.top)+h*0.5f;
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    const Gdiplus::Color colour(255,GetRValue(tint),GetGValue(tint),GetBValue(tint));
    const Gdiplus::SolidBrush brush(colour);
    const auto roundedRect=[&](float x,float y,float rw,float rh,float rad){
        const float d=std::clamp(rad*2.f,0.f,std::min(rw,rh));
        if(d<=0.5f){graphics.FillRectangle(&brush,x,y,rw,rh);return;}
        Gdiplus::GraphicsPath path;
        path.AddArc(x,y,d,d,180,90);
        path.AddArc(x+rw-d,y,d,d,270,90);
        path.AddArc(x+rw-d,y+rh-d,d,d,0,90);
        path.AddArc(x,y+rh-d,d,d,90,90);
        path.CloseFigure();
        graphics.FillPath(&brush,&path);
    };
    const auto roundedTri=[&](Gdiplus::PointF p0,Gdiplus::PointF p1,Gdiplus::PointF p2,float strokeW){
        const Gdiplus::PointF pts[]{p0,p1,p2};
        graphics.FillPolygon(&brush,pts,3);
        Gdiplus::Pen pen(colour,strokeW);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        graphics.DrawPolygon(&pen,pts,3);
    };
    if(command==1){
        if(playing){
            const float barH=side*0.42f;
            const float barW=std::max(2.f,side*0.125f);
            const float gap=std::max(2.f,side*0.125f);
            const float top=cy-barH*0.5f;
            const float rad=barW*0.35f;
            roundedRect(cx-gap*0.5f-barW,top,barW,barH,rad);
            roundedRect(cx+gap*0.5f,top,barW,barH,rad);
        }else{
            const float th=side*0.44f;
            const float tw=th*0.866f;
            // Optical center of an equilateral right-pointing triangle lies at 1/3 width from its flat base.
            const float xLeft=cx-tw*0.37f;
            const float xRight=cx+tw*0.63f;
            roundedTri({xLeft,cy-th*0.5f},{xRight,cy},{xLeft,cy+th*0.5f},std::max(1.f,side*0.045f));
        }
        return;
    }
    const float gh=side*0.48f;
    const float barW=std::max(1.8f,gh*0.16f);
    const float triW=gh*0.72f;
    const float totalW=barW+triW;
    const float left=cx-totalW*0.5f;
    const float top=cy-gh*0.5f;
    const float rad=barW*0.35f;
    const float strokeW=std::max(0.8f,side*0.035f);
    if(command==2){
        roundedRect(left,top,barW,gh,rad);
        const float triRight=left+totalW;
        roundedTri({triRight,top},{left+barW,cy},{triRight,top+gh},strokeW);
    }else if(command==3){
        const float barLeft=left+triW;
        roundedRect(barLeft,top,barW,gh,rad);
        roundedTri({left,top},{barLeft,cy},{left,top+gh},strokeW);
    }
}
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
        case Shape::Kind::progress:{
            if(paint.frosted){
                if(width(area)<=0||height(area)<=0)break;
                Gdiplus::Graphics graphics(dc);
                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                const auto capsule=[&](Gdiplus::RectF box,Gdiplus::Color fill){
                    if(box.Width<=0.f||box.Height<=0.f)return;
                    const float round=std::min(box.Width,box.Height);
                    Gdiplus::GraphicsPath shape;
                    shape.AddArc(box.X,box.Y,round,round,180,90);
                    shape.AddArc(box.GetRight()-round,box.Y,round,round,270,90);
                    shape.AddArc(box.GetRight()-round,box.GetBottom()-round,round,round,0,90);
                    shape.AddArc(box.X,box.GetBottom()-round,round,round,90,90);
                    shape.CloseFigure();
                    Gdiplus::SolidBrush brush(fill);
                    graphics.FillPath(&brush,&shape);
                };
                const Gdiplus::RectF whole(static_cast<float>(area.left),static_cast<float>(area.top),
                    static_cast<float>(width(area)),static_cast<float>(height(area)));
                capsule(whole,Gdiplus::Color(92,255,255,255));
                if(each.to>0.0){
                    const float frac=static_cast<float>(std::clamp(each.to,0.0,1.0));
                    const float fillW=std::min(whole.Width,std::max(whole.Height,whole.Width*frac));
                    capsule(Gdiplus::RectF(whole.X,whole.Y,fillW,whole.Height),Gdiplus::Color(255,255,255,255));
                }
                break;
            }
            const int middle=(area.top+area.bottom)/2;
            if(paint.plain)ui::fill(dc,{area.left,middle,area.right,middle+std::max(1,px(1))},paint[Ink::track]);
            ui::tempRangeBar(dc,area,0,each.to>0?each.to:-1,paint.plain?CLR_INVALID:paint[Ink::track],paint[each.ink],paint[each.ink]);
            break;
        }
        case Shape::Kind::artwork:{
            if(paint.clear)break;
            const int rad=px(each.radius);
            if(each.image&&!paint.plain)drawWidgetPhoto(dc,area,rad,*each.image,paint.border);
            else ui::card(dc,area,rad,paint.plain?CLR_INVALID:paint[Ink::track],paint.plain?paint[Ink::text]:paint.border);
            break;
        }
        case Shape::Kind::transport:
            drawTransportGlyph(dc,area,each.command,each.playing,paint[each.ink]);
            break;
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
// Three-pass separable box blur with clamped borders (fast Gaussian approximation) over 32-bit RGB pixels.
std::vector<DWORD> blurRgb(const std::vector<DWORD>& src,SIZE size,int radius) {
    const int w=size.cx,h=size.cy;
    if(w<=0||h<=0||radius<=0)return src;
    const size_t count=static_cast<size_t>(w)*static_cast<size_t>(h);
    std::vector<DWORD> cur=src,tmp(count);
    const unsigned span=static_cast<unsigned>(2*radius+1);
    for(int pass=0;pass<3;++pass){
        for(int y=0;y<h;++y){
            const DWORD* row=cur.data()+static_cast<size_t>(y)*static_cast<size_t>(w);
            DWORD* out=tmp.data()+static_cast<size_t>(y)*static_cast<size_t>(w);
            unsigned r=0,g=0,b=0;
            for(int k=-radius;k<=radius;++k){
                const DWORD p=row[std::clamp(k,0,w-1)];
                r+=p>>16&255;g+=p>>8&255;b+=p&255;
            }
            for(int x=0;x<w;++x){
                out[x]=(r/span)<<16|(g/span)<<8|(b/span);
                const DWORD add=row[std::min(w-1,x+radius+1)];
                const DWORD sub=row[std::max(0,x-radius)];
                r+=(add>>16&255)-(sub>>16&255);
                g+=(add>>8&255)-(sub>>8&255);
                b+=(add&255)-(sub&255);
            }
        }
        for(int x=0;x<w;++x){
            unsigned r=0,g=0,b=0;
            for(int k=-radius;k<=radius;++k){
                const DWORD p=tmp[static_cast<size_t>(std::clamp(k,0,h-1))*static_cast<size_t>(w)+static_cast<size_t>(x)];
                r+=p>>16&255;g+=p>>8&255;b+=p&255;
            }
            for(int y=0;y<h;++y){
                cur[static_cast<size_t>(y)*static_cast<size_t>(w)+static_cast<size_t>(x)]=(r/span)<<16|(g/span)<<8|(b/span);
                const DWORD add=tmp[static_cast<size_t>(std::min(h-1,y+radius+1))*static_cast<size_t>(w)+static_cast<size_t>(x)];
                const DWORD sub=tmp[static_cast<size_t>(std::max(0,y-radius))*static_cast<size_t>(w)+static_cast<size_t>(x)];
                r+=(add>>16&255)-(sub>>16&255);
                g+=(add>>8&255)-(sub>>8&255);
                b+=(add&255)-(sub&255);
            }
        }
    }
    return cur;
}
double smoothstep(double t) {
    t=std::clamp(t,0.0,1.0);
    return t*t*(3.0-2.0*t);
}
// Progressive bottom blur preserving artwork colour and vibrancy, with only a gentle multiplicative shade near the bottom.
void drawCoverBackdrop(HDC dc,DWORD* pixels,SIZE size,UINT dpi,WidgetSize widgetSize,const std::shared_ptr<const WidgetImage>& image,
    const WidgetInks& inks) {
    const RECT all{0,0,size.cx,size.cy};
    if(image&&image->width>0&&image->height>0){
        Gdiplus::Bitmap bitmap(image->width,image->height,image->width*4,PixelFormat32bppARGB,
            const_cast<BYTE*>(reinterpret_cast<const BYTE*>(image->pixels.data())));
        if(bitmap.GetLastStatus()==Gdiplus::Ok){
            Gdiplus::Graphics graphics(dc);
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            const float w=static_cast<float>(size.cx),h=static_cast<float>(size.cy);
            const float scale=std::max(w/static_cast<float>(image->width),h/static_cast<float>(image->height));
            const float x=(w-static_cast<float>(image->width)*scale)*.5f;
            const float y=(h-static_cast<float>(image->height)*scale)*.5f;
            Gdiplus::ImageAttributes attributes;
            attributes.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
            Gdiplus::TextureBrush texture(&bitmap,Gdiplus::Rect(0,0,image->width,image->height),&attributes);
            Gdiplus::Matrix transform(scale,0,0,scale,x,y);
            texture.SetTransform(&transform);
            graphics.FillRectangle(&texture,0.f,0.f,w,h);
        }else ui::shadedCard(dc,all,1,inks.top,inks.bottom);
    }else ui::shadedCard(dc,all,1,inks.top,inks.bottom);
    if(!GdiFlush())return;
    const size_t count=static_cast<size_t>(size.cx)*static_cast<size_t>(size.cy);
    std::vector<DWORD> sharp(pixels,pixels+count);
    double blurStart=0.30,blurFull=0.64,shadeStart=0.34,shadeFull=0.80;
    if(widgetSize==WidgetSize::compact){blurStart=0.22;blurFull=0.56;shadeStart=0.28;shadeFull=0.68;}
    else if(widgetSize==WidgetSize::wide){blurStart=0.12;blurFull=0.48;shadeStart=0.18;shadeFull=0.64;}
    else if(widgetSize==WidgetSize::standard){blurStart=0.08;blurFull=0.44;shadeStart=0.12;shadeFull=0.58;}
    const auto nearBlur=blurRgb(sharp,size,std::max(2,dip(6,dpi)));
    const auto midBlur=blurRgb(sharp,size,std::max(5,dip(16,dpi)));
    const auto farBlur=blurRgb(sharp,size,std::max(10,dip(34,dpi)));
    // Adaptive multiplicative shade: keep normal/pastel artwork luminous, and deepen bright/white covers into soft frosted gray so white text stays crisp.
    double lumaSum=0.0;
    size_t samples=0;
    const int shadeFrom=std::clamp(static_cast<int>(size.cy*shadeStart),0,std::max(0,static_cast<int>(size.cy)-1));
    for(int y=shadeFrom;y<size.cy;y+=2)for(int x=0;x<size.cx;x+=2){
        const DWORD p=farBlur[static_cast<size_t>(y)*static_cast<size_t>(size.cx)+static_cast<size_t>(x)];
        const double luma=(0.2126*(p>>16&255)+0.7152*(p>>8&255)+0.0722*(p&255))/255.0;
        lumaSum+=luma;++samples;
    }
    const double avgLuma=samples?lumaSum/static_cast<double>(samples):0.5;
    const double brightness=std::clamp((avgLuma-0.66)/0.30,0.0,1.0);
    const double maxShade=0.28+brightness*0.32;
    const double invH=1.0/static_cast<double>(std::max(1L,size.cy-1));
    for(int y=0;y<size.cy;++y){
        const double v=static_cast<double>(y)*invH;
        const double b=smoothstep((v-blurStart)/(blurFull-blurStart));
        const double s=v>shadeStart?maxShade*smoothstep((v-shadeStart)/(shadeFull-shadeStart)):0.0;
        const double keep=1.0-s;
        const double sat=1.0+0.18*b;
        const size_t rowOff=static_cast<size_t>(y)*static_cast<size_t>(size.cx);
        for(int x=0;x<size.cx;++x){
            const size_t i=rowOff+static_cast<size_t>(x);
            double r=static_cast<double>(sharp[i]>>16&255);
            double g=static_cast<double>(sharp[i]>>8&255);
            double bl=static_cast<double>(sharp[i]&255);
            if(b>0.0){
                const DWORD* from=&sharp[0];
                const DWORD* to=&nearBlur[0];
                double t=b*3.0;
                if(b>=2.0/3.0){from=&midBlur[0];to=&farBlur[0];t=(b-2.0/3.0)*3.0;}
                else if(b>=1.0/3.0){from=&nearBlur[0];to=&midBlur[0];t=(b-1.0/3.0)*3.0;}
                const auto lerp=[&](int shift){
                    const double a=static_cast<double>(from[i]>>shift&255),c=static_cast<double>(to[i]>>shift&255);
                    return a+(c-a)*t;
                };
                r=lerp(16);g=lerp(8);bl=lerp(0);
                // Mild vibrancy boost keeps blurred pastels luminous instead of muddy.
                const double luma=0.2126*r+0.7152*g+0.0722*bl;
                r=luma+(r-luma)*sat;
                g=luma+(g-luma)*sat;
                bl=luma+(bl-luma)*sat;
            }
            const unsigned outR=static_cast<unsigned>(std::clamp(std::lround(r*keep),0L,255L));
            const unsigned outG=static_cast<unsigned>(std::clamp(std::lround(g*keep),0L,255L));
            const unsigned outB=static_cast<unsigned>(std::clamp(std::lround(bl*keep),0L,255L));
            pixels[i]=outR<<16|outG<<8|outB;
        }
    }
    // Subtle glass rim and outer border.
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const float rad=static_cast<float>(dip(ui::widgetRadius,dpi));
    const auto roundedPath=[&](Gdiplus::GraphicsPath& path,RECT box,float radius){
        const float d=std::clamp(radius*2.f,2.f,static_cast<float>(std::min(width(box),height(box))));
        path.AddArc(static_cast<float>(box.left),static_cast<float>(box.top),d,d,180,90);
        path.AddArc(static_cast<float>(box.right)-d,static_cast<float>(box.top),d,d,270,90);
        path.AddArc(static_cast<float>(box.right)-d,static_cast<float>(box.bottom)-d,d,d,0,90);
        path.AddArc(static_cast<float>(box.left),static_cast<float>(box.bottom)-d,d,d,90,90);
        path.CloseFigure();
    };
    RECT outer{0,0,size.cx-1,size.cy-1},inner{1,1,size.cx-2,size.cy-2};
    Gdiplus::GraphicsPath rim,edge;
    roundedPath(rim,inner,std::max(1.f,rad-1.f));
    roundedPath(edge,outer,rad);
    const float from=0.f,to=static_cast<float>(size.cy)*.45f;
    Gdiplus::LinearGradientBrush glowBrush(Gdiplus::PointF(0,from),Gdiplus::PointF(0,to),
        Gdiplus::Color(80,255,255,255),Gdiplus::Color(0,255,255,255));
    Gdiplus::Pen glow(&glowBrush,1.f);
    graphics.DrawPath(&glow,&rim);
    Gdiplus::Pen stroke(Gdiplus::Color(55,255,255,255),1.f);
    graphics.DrawPath(&stroke,&edge);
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
    if(style.kind==BuiltInWidget::media&&content.media&&content.media->cover){
        result.top=RGB(34,38,52);
        result.bottom=RGB(14,16,24);
        result.border=RGB(90,96,110);
        result.light=white;
        set(Ink::text,white);
        set(Ink::quiet,RGB(242,245,250));
        set(Ink::accent,RGB(255,232,236));
        set(Ink::sunday,RGB(255,176,170));
        set(Ink::saturday,RGB(172,208,255));
        set(Ink::pill,white);
        set(Ink::onPill,RGB(20,22,28));
        set(Ink::cloud,white);set(Ink::moon,RGB(255,226,150));set(Ink::sun,RGB(255,208,38));set(Ink::water,RGB(140,212,255));
        set(Ink::first,white);set(Ink::second,RGB(238,242,248));set(Ink::cool,RGB(140,212,255));set(Ink::warm,RGB(255,198,120));
        set(Ink::track,RGB(110,114,126));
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
    // One pass for every text and vector icon: each on its own would cost several times as much.
    const auto write=[&](const Paints& paint){
        ui::onePass(picture->dc,all,[&]{
            for(const auto& item:layout.parts.marks){
                const RECT area{dip(item.area.left,style.dpi),dip(item.area.top,style.dpi),dip(item.area.right,style.dpi),
                    dip(item.area.bottom,style.dpi)};
                ui::icon(picture->dc,item.glyph,area,paint[item.ink]);
            }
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
        const bool coverMedia=style.kind==BuiltInWidget::media&&content.media&&content.media->cover&&!style.contrast;
        if(coverMedia){
            const auto image=content.media?content.media->art:std::shared_ptr<const WidgetImage>{};
            drawCoverBackdrop(picture->dc,picture->pixels,size,style.dpi,style.size,image,inks);
            // Soft drop shadow behind white glyphs, text and buttons so they float cleanly over luminous pastels.
            auto shadowMask=canvas();
            if(shadowMask&&*shadowMask){
                ui::fill(shadowMask->dc,all,RGB(0,0,0));
                std::vector<Shape> shadowShapes;
                for(const auto& each:layout.parts.shapes)
                    if(each.kind==Shape::Kind::pill||(each.kind==Shape::Kind::transport&&each.command!=1))
                        shadowShapes.push_back(each);
                Paints maskPaint;
                maskPaint.of.fill(RGB(255,255,255));
                drawShapes(shadowMask->dc,shadowShapes,maskPaint,style.dpi);
                ui::onePass(shadowMask->dc,all,[&]{
                    for(const auto& item:layout.parts.marks){
                        const RECT area{dip(item.area.left,style.dpi),dip(item.area.top,style.dpi),
                            dip(item.area.right,style.dpi),dip(item.area.bottom,style.dpi)};
                        ui::icon(shadowMask->dc,item.glyph,area,RGB(255,255,255));
                    }
                    for(const auto& piece:layout.parts.texts){
                        const RECT area{dip(piece.area.left,style.dpi),dip(piece.area.top,style.dpi),
                            dip(piece.area.right,style.dpi),dip(piece.area.bottom,style.dpi)};
                        if(const auto font=fonts.of(piece.size,weightOf(piece)))
                            ui::label(shadowMask->dc,piece.text,area,font,RGB(255,255,255),
                                DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|piece.align);
                    }
                });
                if(GdiFlush()){
                    std::vector<BYTE> shadow(count);
                    for(size_t i=0;i<count;++i)shadow[i]=static_cast<BYTE>(shadowMask->pixels[i]>>16&255);
                    soften(shadow,size,std::max(2,dip(6,style.dpi)));
                    const int dy=std::max(1,dip(1,style.dpi));
                    for(int y=dy;y<size.cy;++y){
                        const size_t dstRow=static_cast<size_t>(y)*static_cast<size_t>(size.cx);
                        const size_t srcRow=static_cast<size_t>(y-dy)*static_cast<size_t>(size.cx);
                        for(int x=0;x<size.cx;++x){
                            const unsigned darken=std::min<unsigned>(32u,shadow[srcRow+static_cast<size_t>(x)]*55u/255u);
                            if(!darken)continue;
                            const unsigned keep=255u-darken;
                            const DWORD p=picture->pixels[dstRow+static_cast<size_t>(x)];
                            const unsigned r=(p>>16&255)*keep/255u;
                            const unsigned g=(p>>8&255)*keep/255u;
                            const unsigned bl=(p&255)*keep/255u;
                            picture->pixels[dstRow+static_cast<size_t>(x)]=r<<16|g<<8|bl;
                        }
                    }
                }
            }
        }else{
            ui::fill(picture->dc,all,inks.border); // Under the edge, so that it keeps its colour as it fades out.
            ui::widgetSurface(picture->dc,all,radius,inks.top,inks.bottom,inks.border,inks.light,style.contrast.has_value());
        }
        const Paints paint{inks.ink,style.contrast.has_value(),false,inks.border,coverMedia};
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
    paint.clear=true;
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
        style.kind==BuiltInWidget::clock?RGB(255,150,142):style.kind==BuiltInWidget::weather?RGB(255,214,64):
        style.kind==BuiltInWidget::stats?RGB(120,232,178):RGB(255,140,148),night.sidebar};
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
