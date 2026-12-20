#include "app/app.h"
// Define the oleacc GUIDs here, after the other Windows headers.
#include <initguid.h>
#include <oleacc.h>

namespace dx {
namespace {
constexpr int weatherHoursTop=151,weatherHoursBottom=249;

std::wstring weatherValue(std::optional<int> value,const wchar_t* unit) {
    return value?std::to_wstring(*value)+unit:L"—";
}

std::wstring_view weatherWeekday(const std::wstring& date) {
    using namespace std::chrono;
    unsigned y{},m{},d{};
    if(swscanf_s(date.c_str(),L"%u-%u-%u",&y,&m,&d)!=3)return L"—";
    const auto day=year{static_cast<int>(y)}/m/d;
    if(!day.ok())return L"—";
    constexpr std::array names{L"日",L"月",L"火",L"水",L"木",L"金",L"土"};
    return names[weekday{sys_days{day}}.c_encoding()];
}

std::wstring_view weatherDayName(const Forecast& forecast,int day) {
    if(forecast.updated.compare(0,10,forecast.days.front().date)==0){
        if(day==0)return L"今日";
        if(day==1)return L"明日";
    }
    return weatherWeekday(forecast.days[day].date);
}

std::wstring_view weatherMessage(const Forecast& forecast,const std::wstring& city) {
    if(city.empty())return L"天気の設定から市区町村を選んでください。";
    return forecast.busy?L"予報を取得しています…":L"予報を取得できませんでした。";
}
}

int App::weatherY(int position,int panelHeight) const {
    constexpr int top=130,bottom=411,span=bottom-top;
    if(position<=top)return p(weatherHeaderHeight)+p(position);
    const int available=std::clamp(panelHeight-p(weatherPanelHeight+weatherHeaderHeight-span),1,p(span));
    return p(weatherHeaderHeight)+p(top)+MulDiv(position-top,available,span);
}

RECT App::weatherHours(RECT area) const {
    return {p(weatherPanelInset),weatherY(weatherHoursTop,height(area)),
        area.right-p(weatherPanelInset),weatherY(weatherHoursBottom,height(area))};
}

int App::weatherHourCount(RECT area) const {
    if(forecast.current.empty())return 0;
    const int fitted=std::max(1,(width(weatherHours(area))-2*p(7))/p(69));
    return std::min(fitted,static_cast<int>(forecast.hours.size())+1);
}

void App::layoutWeatherHours(RECT area) {
    const int count=weatherHourCount(area);
    const int limit=count?static_cast<int>(forecast.hours.size())+1-count:0;
    weatherHourOffset=std::clamp(weatherHourOffset,0,limit);
    const auto earlier=GetDlgItem(dropdown,detail+weatherEarlier);
    const auto later=GetDlgItem(dropdown,detail+weatherLater);
    const int right=area.right-p(weatherPanelInset);
    const int top=weatherY(126,height(area))+dropdownVisual.contentOffset;
    for(const auto& [button,x]:{std::pair{earlier,right-p(56)},std::pair{later,right-p(28)}}){
        SetWindowPos(button,nullptr,x,top,0,0,SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
        ShowWindow(button,limit?SW_SHOWNA:SW_HIDE);
    }
    const bool earlierEnabled=weatherHourOffset>0,laterEnabled=weatherHourOffset<limit;
    if(GetFocus()==earlier&&!earlierEnabled&&laterEnabled){EnableWindow(later,TRUE);SetFocus(later);}
    if(GetFocus()==later&&!laterEnabled&&earlierEnabled){EnableWindow(earlier,TRUE);SetFocus(earlier);}
    EnableWindow(earlier,earlierEnabled);
    EnableWindow(later,laterEnabled);
}

void App::scrollWeatherHours(int step) {
    if(panel!=Panel::weather||requestedPanel!=Panel::weather||!IsWindowVisible(dropdown))return;
    RECT area{};GetClientRect(dropdown,&area);
    const int count=weatherHourCount(area);
    if(!count)return;
    const int next=std::clamp(weatherHourOffset+step,0,static_cast<int>(forecast.hours.size())+1-count);
    if(next==weatherHourOffset)return;
    const double from=weatherHourSlide?weatherHourSlide->position:weatherHourOffset;
    weatherHourOffset=next;
    if(from!=next&&animationsEnabled()){
        weatherHourSlide=WeatherHourSlide{from,from,std::chrono::steady_clock::now()};
        scheduleFrame();
        if(!frameArmed)weatherHourSlide.reset();
    }else weatherHourSlide.reset();
    layoutWeatherHours(area);
    describeWeather();
    const auto row=weatherHours(area);
    InvalidateRect(dropdown,&row,FALSE);
}

void App::animateWeatherHours() {
    if(!weatherHourSlide)return;
    constexpr double durationMs=180;
    const auto elapsed=std::chrono::steady_clock::now()-weatherHourSlide->started;
    const double progress=std::chrono::duration<double,std::milli>(elapsed).count()/durationMs;
    if(progress>=1||cfg.reduceMotion||requestedPanel!=Panel::weather)weatherHourSlide.reset();
    else weatherHourSlide->position=std::lerp(weatherHourSlide->from,static_cast<double>(weatherHourOffset),ui::ease(progress));
    RECT area{};
    if(panel==Panel::weather&&GetClientRect(dropdown,&area)){
        const auto row=weatherHours(area);
        InvalidateRect(dropdown,&row,FALSE);
    }
}

bool App::weatherWheel(UINT message,WPARAM value,LPARAM position) {
    if(panel!=Panel::weather||requestedPanel!=Panel::weather||!IsWindowVisible(dropdown))return false;
    RECT area{};GetClientRect(dropdown,&area);
    const auto row=weatherHours(area);
    POINT cursor{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
    if(!ScreenToClient(dropdown,&cursor)||!PtInRect(&row,cursor)||weatherHourCount(area)==0)return false;
    weatherWheelRemainder+=(message==WM_MOUSEWHEEL?-1:1)*GET_WHEEL_DELTA_WPARAM(value);
    const int step=weatherWheelRemainder/WHEEL_DELTA;
    weatherWheelRemainder%=WHEEL_DELTA;
    if(step)scrollWeatherHours(step);
    return true;
}

void App::describeWeather() {
    constexpr DWORD clientObject=static_cast<DWORD>(OBJID_CLIENT);
    if(panel!=Panel::weather){
        if(dropdownAccessibility){
            const MSAAPROPID properties[]{PROPID_ACC_NAME,PROPID_ACC_DESCRIPTION};
            dropdownAccessibility->ClearHwndProps(dropdown,clientObject,CHILDID_SELF,properties,2);
        }
        return;
    }
    if(!dropdownAccessibility&&FAILED(CoCreateInstance(CLSID_AccPropServices,nullptr,CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&dropdownAccessibility))))return;
    std::wstring description;
    if(forecast.current.empty())description=weatherMessage(forecast,cfg.city);
    else {
        description=forecast.place+L"、現在 "+forecast.current+L"。";
        RECT area{};GetClientRect(dropdown,&area);
        const int count=weatherHourCount(area);
        description+=L"時間別予報。";
        for(int hour=weatherHourOffset;hour<weatherHourOffset+count;++hour){
            const auto& reading=hour?forecast.hours[hour-1].reading:forecast.observation;
            description+=(hour?forecast.hours[hour-1].time:L"現在")+L" "+weatherValue(reading.temperature,L"度")+
                L"、降水確率 "+weatherValue(reading.rain,L"パーセント")+L"。";
        }
        description+=L"週間予報。";
        for(int day=0;day<static_cast<int>(forecast.days.size());++day){
            const auto& entry=forecast.days[day];
            description+=entry.date+L" "+std::wstring(weatherDayName(forecast,day))+L"、最高気温 "+
                weatherValue(entry.high,L"度")+L"、最低気温 "+weatherValue(entry.low,L"度")+L"、降水確率 "+
                weatherValue(entry.rain,L"パーセント")+L"。";
        }
        description+=(forecast.stale?L"前回 ":L"更新 ")+forecast.updated;
    }
    dropdownAccessibility->SetHwndPropStr(dropdown,clientObject,CHILDID_SELF,PROPID_ACC_NAME,L"天気");
    dropdownAccessibility->SetHwndPropStr(dropdown,clientObject,CHILDID_SELF,PROPID_ACC_DESCRIPTION,description.c_str());
    NotifyWinEvent(EVENT_OBJECT_DESCRIPTIONCHANGE,dropdown,OBJID_CLIENT,CHILDID_SELF);
}

void App::drawWeather(HDC dc,RECT area) {
    const auto c=palette();
    const bool light=lightTheme();
    const auto warm=contrast?c.text:light?RGB(162,66,27):RGB(255,178,117);
    const auto cool=contrast?c.text:light?RGB(24,91,145):RGB(140,204,251);
    const auto precipitation=contrast?c.text:light?RGB(0,109,105):RGB(121,218,205);
    const auto y=[&](int value){return weatherY(value,height(area));};
    const auto label=[&](std::wstring_view value,int x,int r,int top,int bottom,HFONT face,COLORREF color,UINT align=DT_LEFT){
        ui::label(dc,value,{x,y(top),r,y(bottom)},face,color,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|align);
    };
    const int left=p(weatherPanelInset),right=area.right-p(weatherPanelInset);
    const int dayCount=static_cast<int>(std::min<size_t>(7,forecast.days.size()));
    if(forecast.current.empty()){
        drawPanelTitle(dc,L"天気",area.right-p(20));
        label(weatherMessage(forecast,cfg.city),left,right,21,57,font,c.quiet);
        return;
    }
    const auto row=weatherHours(area);
    RECT dirty{};
    const bool hoursOnly=GetClipBox(dc,&dirty)>NULLREGION&&dirty.top>=row.top&&dirty.bottom<=row.bottom;
    const bool hasToday=dayCount&&forecast.updated.compare(0,10,forecast.days.front().date)==0;
    if(!weatherArt)weatherArt=std::make_unique<WeatherArt>();
    if(!hoursOnly){
        drawPanelTitle(dc,L"天気",area.right-p(20));
        const auto current=weatherIcon(forecast.observation.code,forecast.observation.daylight);
        const bool sunny=current==WeatherIcon::clear||current==WeatherIcon::partlyCloudy;
        const auto wash=ui::mix(ui::mix(c.base,c.card,.60),ui::mix(sunny?warm:cool,c.accent,.22),light?.10:.13);
        if(!contrast)ui::card(dc,{left,y(13),right,y(121)},p(23),wash);
        const int artSize=std::min(p(96),std::max(p(28),(right-left)/3));
        const int artLeft=right-artSize-p(18);
        const int textLeft=left+p(15),textRight=artLeft-p(9);
        label(forecast.place,textLeft,textRight,21,43,font,c.text);
        label(weatherValue(forecast.observation.temperature,L"°"),textLeft,textRight,43,89,weatherTemperatureFont,c.text);
        auto details=forecast.condition;
        if(hasToday){
            const auto& today=forecast.days.front();
            std::wstring range;
            if(today.high)range=L"最高 "+weatherValue(today.high,L"°");
            if(today.low){
                if(!range.empty())range+=L"　";
                range+=L"最低 "+weatherValue(today.low,L"°");
            }
            if(!range.empty()){
                const auto combined=details.empty()?range:details+L"　"+range;
                if(details.empty()||ui::textWidth(combined,smallFont)+p(2)<=textRight-textLeft)details=combined;
            }
        }
        label(details,textLeft,textRight,89,110,smallFont,c.quiet);
        weatherArt->draw(dc,symbolAt(artLeft,y(19)+(p(96)-artSize)/2,artSize),current,c,light,contrast);
    }

    const auto rainLabel=[&](std::optional<int> rain,int x,int r,int top,int bottom){
        const auto value=weatherValue(rain,L"%");
        const int textWidth=ui::textWidth(value,smallFont)+p(2);
        const int glyphSize=std::min(p(11),y(bottom)-y(top));
        const int groupWidth=glyphSize+p(2)+textWidth;
        if(!rain||glyphSize<=1||groupWidth>r-x){
            label(value,x,r,top,bottom,smallFont,rain?precipitation:c.quiet,DT_CENTER);
            return;
        }
        const int start=x+(r-x-groupWidth)/2;
        ui::icon(dc,Glyph::droplet,symbolAt(start,(y(top)+y(bottom)-glyphSize)/2,glyphSize),precipitation);
        label(value,start+glyphSize+p(2),start+groupWidth,top,bottom,smallFont,precipitation);
    };
    const auto condition=[&](std::optional<int> code,std::optional<bool> day,int x,int top,int size){
        const int scaled=y(top+size)-y(top);
        weatherArt->draw(dc,symbolAt(x-scaled/2,y(top),scaled),weatherIcon(code,day),c,light,contrast);
    };

    const auto strip=ui::mix(c.base,c.card,.62);
    const int stripRadius=p(19);
    if(!contrast)ui::card(dc,row,stripRadius,strip);
    const int count=weatherHourCount(area);
    const int inset=p(7),tileGap=p(1),hourWidth=width(row)-2*inset;
    const int tileInset=MulDiv(inset+tileGap,height(row),p(weatherHoursBottom)-p(weatherHoursTop));
    label(L"時間別",row.left+inset+tileGap,right-p(58),128,weatherHoursTop,bold,c.text);
    int first=weatherHourOffset,shift=0,clip=0;
    if(weatherHourSlide&&count>0&&hourWidth>0&&(clip=SaveDC(dc))!=0){
        const int clipInset=std::min(inset,tileInset);
        if(IntersectClipRect(dc,row.left+clipInset,row.top,row.right-clipInset,row.bottom)!=ERROR){
            first=static_cast<int>(weatherHourSlide->position);
            shift=static_cast<int>(std::lround((weatherHourSlide->position-first)*hourWidth/count));
        }
    }
    const int visible=std::min(count+(shift>0),static_cast<int>(forecast.hours.size())+1-first);
    for(int column=0;column<visible;++column){
        const int hour=first+column;
        const int x=row.left+inset+hourWidth*column/count-shift,r=row.left+inset+hourWidth*(column+1)/count-shift;
        const auto& reading=hour?forecast.hours[hour-1].reading:forecast.observation;
        if(!hour){
            const int tileRight=r-(count==1?tileInset-inset:tileGap);
            const RECT tile{x+tileInset-inset,row.top+tileInset,tileRight,row.bottom-tileInset};
            ui::card(dc,tile,stripRadius-tileInset,
                contrast?c.base:ui::mix(c.raised,c.accent,.13),contrast?c.text:CLR_INVALID);
        }
        label(hour?std::wstring_view(forecast.hours[hour-1].time):L"現在",x,r,165,183,smallFont,hour?c.quiet:c.text,DT_CENTER);
        condition(reading.code,reading.daylight,(x+r)/2,181,25);
        label(weatherValue(reading.temperature,L"°"),x,r,202,221,bold,c.text,DT_CENTER);
        rainLabel(reading.rain,x,r,219,237);
    }
    if(clip)RestoreDC(dc,clip);
    if(hoursOnly)return;

    const int headingLeft=row.left+inset+tileGap;
    label(L"週間",headingLeft,right,260,283,bold,c.text);
    if(!dayCount)label(L"週間予報を取得できませんでした。",headingLeft,right,291,317,smallFont,c.quiet);
    std::array<WeatherChartSample,7> samples{};
    const bool showDates=right-left>=p(380);
    for(int i=0;i<dayCount;++i){
        const auto& day=forecast.days[i];
        const int x=left+width(row)*i/dayCount,r=left+width(row)*(i+1)/dayCount,center=(x+r)/2;
        label(weatherDayName(forecast,i),x,r,285,304,smallFont,i==0&&hasToday?c.accent:c.text,DT_CENTER);
        if(showDates){
            auto date=day.date.substr(5);
            date[2]=L'/';
            label(date,x,r,303,317,smallFont,c.quiet,DT_CENTER);
        }
        condition(day.code,true,center,318,24);
        label(weatherValue(day.high,L"°"),x,r,342,362,bold,warm,DT_CENTER);
        label(weatherValue(day.low,L"°"),x,r,386,405,bold,cool,DT_CENTER);
        rainLabel(day.rain,x,r,405,422);
        samples[i]={center,day.high,day.low};
    }
    if(dayCount){
        if(!weatherChart)weatherChart=std::make_unique<WeatherChart>();
        weatherChart->draw(dc,samples,y(363),y(386),p(10)/4.f,warm,cool,c.base,contrast);
    }

    const auto updated=(forecast.stale?L"前回 ":L"更新 ")+forecast.updated;
    const int footer=height(area)-p(weatherFooterOffset);
    if(right-left>=p(375)){
        ui::label(dc,updated,{left+p(99),footer,right-p(110),footer+p(26)},smallFont,c.quiet,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
    }else label(updated,left+p(56),right-p(4),260,283,smallFont,c.quiet,DT_RIGHT);
}

void App::drawWeatherButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    const auto& cardBox=paint.cardBox;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const auto disabled=paint.disabled;
    if(isHover||pressed||focused)
        ui::card(dc,cardBox,p(9),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
    const bool arrow=id==detail+weatherEarlier||id==detail+weatherLater;
    const auto text=arrow?(id==detail+weatherEarlier?L"‹":L"›"):caption.c_str();
    ui::label(dc,text,r,arrow?heading:smallFont,disabled?ui::mix(c.quiet,c.base,.55):c.text,
        DT_CENTER|DT_VCENTER|DT_SINGLELINE);
}
} // namespace dx
