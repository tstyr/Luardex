// The control centre overview. Groups, circles and slider tracks are plates in the material layer, so
// that they stay translucent; the child windows draw accent fills, icons and text over them.
// See docs/design/topbar-redesign.md.
#include "app/app.h"
#include "graphics/control_input.h"
#include "services/audio_endpoint.h"
#include <oleacc.h>
#include <windowsx.h>

namespace dx {
namespace {
constexpr int centerWidth=380,circle=44,dot=40,capsule=40;
struct Box {
    int x{},y{},w{},h{};
};
struct Layout {
    Box title{20,12,290,31},settings{328,12,36,36},network{16,62,168,60},bluetooth{196,62,168,60},
        quick{16,134,348,84},volume{16,230,300,capsule},mute{324,230,capsule,capsule},
        brightness{16,280,348,capsule},battery{22,0,336,20};
    std::array<Box,5> actions{};  // Click areas: a circle and its caption.
    std::array<Box,5> circles{};
    int height{};
};
Layout layout(bool brightness,bool battery) {
    Layout result;
    for(int i=0;i<static_cast<int>(result.actions.size());++i){
        const int left=16+348*i/5,right=16+348*(i+1)/5;
        result.actions[i]={left,144,right-left,68};
        result.circles[i]={left+(right-left-circle)/2,144,circle,circle};
    }
    const int last=brightness?result.brightness.y+result.brightness.h:result.volume.y+result.volume.h;
    result.battery.y=last+10;
    result.height=(battery?result.battery.y+result.battery.h:last)+16;
    return result;
}
struct Action { int id; Glyph glyph; const wchar_t* name; const wchar_t* caption; };
constexpr std::array<Action,5> actions{{
    {controlFocus,Glyph::moon,L"集中モードの設定",L"集中"},
    {controlDisplay,Glyph::monitor,L"ディスプレイの設定",L"画面"},
    {controlWallpaper,Glyph::wallpaper,L"壁紙",L"壁紙"},
    {9,Glyph::sound,L"オーディオ出力",L"出力"},
    {17,Glyph::controls,L"アプリ別音量",L"アプリ音量"}}};
bool connected(const std::wstring& state) { return state==L"接続済み"||state==L"オン"; }
}

SIZE App::controlCenterSize() const {
    return {centerWidth,layout(GetDlgItem(dropdown,detail+33)!=nullptr,!radio.battery.empty()).height};
}

// Child creation order is the keyboard order, so it follows the panel from the top.
void App::controlCenterWidgets() {
    const auto rows=layout(radio.brightness>=0,!radio.battery.empty());
    const auto add=[&](const wchar_t* name,int id,const Box& box){
        const auto handle=button(dropdown,name,detail+id,box.x,box.y,box.w,box.h);
        panelChildren.push_back(handle);
        return handle;
    };
    float volume{};
    bool mute{};
    const bool audioAvailable=SUCCEEDED(defaultVolume(volume,mute));
    volumeMuted=audioAvailable&&mute;
    static bool reportedAccessibilityFailure{};
    if(!dropdownAccessibility&&FAILED(CoCreateInstance(CLSID_AccPropServices,nullptr,CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&dropdownAccessibility)))&&!std::exchange(reportedAccessibilityFailure,true))
        log(L"Control slider accessibility unavailable");
    const auto level=[&](const wchar_t* name,int id,const Box& box,int value){
        const auto handle=child(dropdown,TRACKBAR_CLASSW,name,detail+id,box.x,box.y,box.w,box.h,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(handle,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
        SetPropW(handle,ui::surfaceWheelControl,reinterpret_cast<HANDLE>(1));
        if(handle&&dropdownAccessibility&&FAILED(dropdownAccessibility->SetHwndPropStr(handle,
            static_cast<DWORD>(OBJID_CLIENT),CHILDID_SELF,PROPID_ACC_NAME,name))&&
            !std::exchange(reportedAccessibilityFailure,true))log(L"Control slider accessibility name unavailable");
        SendMessageW(handle,TBM_SETRANGE,FALSE,MAKELPARAM(0,100));
        SendMessageW(handle,TBM_SETPOS,TRUE,value);
        panelChildren.push_back(handle);
        return handle;
    };
    add(L"設定",13,rows.settings);
    add(radio.networkName(),10,rows.network);
    add(L"Bluetooth",11,rows.bluetooth);
    for(size_t i=0;i<actions.size();++i)add(actions[i].name,actions[i].id,rows.actions[i]);
    slider=level(L"システム音量",31,rows.volume,static_cast<int>(std::lround(volume*100)));
    EnableWindow(slider,audioAvailable);
    EnableWindow(add(mute?L"消音解除":L"ミュート",8,rows.mute),audioAvailable);
    if(radio.brightness>=0)level(L"ディスプレイの明るさ",33,rows.brightness,radio.brightness);
}

std::vector<ui::Plate> App::controlCenterPlates() const {
    const auto c=palette();
    const bool light=lightTheme();
    const auto rows=layout(GetDlgItem(dropdown,detail+33)!=nullptr,!radio.battery.empty());
    std::vector<ui::Plate> plates;
    plates.reserve(16);
    // Veils of white on dark and of the text colour on light; system colours under high contrast.
    const auto add=[&](const Box& box,int radius,int darkAlpha,int lightAlpha,COLORREF solid){
        const RECT area{p(box.x),p(box.y),p(box.x)+p(box.w),p(box.y)+p(box.h)};
        if(contrast)plates.push_back({area,p(radius),solid,255});
        else plates.push_back({area,p(radius),light?c.text:RGB(255,255,255),static_cast<BYTE>(light?lightAlpha:darkAlpha)});
    };
    const auto hovered=[&](int id){return dropdownHover&&GetDlgCtrlID(dropdownHover)==detail+id;};
    const auto surface=[&](const Box& box,int radius,int id,int darkAlpha,int lightAlpha,COLORREF solid){
        add(box,radius,darkAlpha,lightAlpha,solid);
        if(hovered(id))add(box,radius,18,13,c.hover);
    };
    surface(rows.settings,rows.settings.h/2,13,18,14,c.card);
    for(const auto& [box,id]:{std::pair{rows.network,10},std::pair{rows.bluetooth,11}}){
        surface(box,box.h/2,id,18,14,c.card);
        const int inset=(box.h-dot)/2;
        add({box.x+inset,box.y+inset,dot,dot},dot/2,31,26,c.card);
    }
    add(rows.quick,24,18,14,c.card);
    for(size_t i=0;i<actions.size();++i)
        surface(rows.circles[i],circle/2,actions[i].id,31,26,c.card);
    add(rows.volume,capsule/2,26,20,c.track);
    surface(rows.mute,capsule/2,8,31,26,c.card);
    if(GetDlgItem(dropdown,detail+33))add(rows.brightness,capsule/2,26,20,c.track);
    return plates;
}

// Draws over the colours behind surfaceArea (dropdown coordinates) and writes to targetArea of target.
void App::paintOnDropdown(HDC target,const RECT& targetArea,const RECT& surfaceArea,
    const std::function<void(HDC,RECT)>& paint) {
    const int w=width(surfaceArea),h=height(surfaceArea);
    if(w<=0||h<=0)return;
    std::vector<DWORD> under(static_cast<size_t>(w)*h);
    const bool keyed=dropdownGlass&&dropdownSurface.underlay(surfaceArea,under);
    if(!keyed){
        const auto plates=controlCenterPlates();
        const auto base=palette().base;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const auto color=ui::underPlates(base,plates,surfaceArea.left+x,surfaceArea.top+y);
            under[static_cast<size_t>(y)*w+x]=
                (static_cast<DWORD>(GetRValue(color))<<16)|(GetGValue(color)<<8)|GetBValue(color);
        }
    }
    ui::paintOverUnderlay(target,targetArea,under,paintKey,keyed,paint);
}

void App::drawControlCenter(HDC dc,RECT area) {
    const auto c=palette();
    const auto rows=layout(GetDlgItem(dropdown,detail+33)!=nullptr,!radio.battery.empty());
    // Without the material layer the plates are painted here, under the children.
    if(!dropdownGlass)paintOnDropdown(dc,area,area,[](HDC,RECT){});
    const auto write=[&](const Box& box,const std::function<void(HDC,RECT)>& paint){
        const RECT at{p(box.x),p(box.y),p(box.x)+p(box.w),p(box.y)+p(box.h)};
        paintOnDropdown(dc,at,at,paint);
    };
    write(rows.title,[&](HDC out,RECT r){surfaceText(out,L"コントロール",r,heading,c.text);});
    if(!radio.battery.empty())write(rows.battery,[&](HDC out,RECT r){
        ui::icon(out,Glyph::battery,symbolAt(0,(height(r)-p(16))/2,p(16)),c.quiet);
        surfaceText(out,radio.battery,{p(24),0,r.right,r.bottom},smallFont,c.quiet);
    });
}

bool App::drawControlCenterButton(const DRAWITEMSTRUCT& item) {
    if(!controlOverview()||GetParent(item.hwndItem)!=dropdown)return false;
    const int choice=static_cast<int>(item.CtlID)-detail;
    const auto action=std::find_if(actions.begin(),actions.end(),[&](const Action& a){return a.id==choice;});
    const bool card=choice==10||choice==11,round=choice==8||choice==13;
    if(action==actions.end()&&!card&&!round)return false;
    const auto c=palette();
    const auto onAccent=lightTheme()?c.card:c.base;
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    const bool focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
        !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    const auto caption=windowText(item.hwndItem);
    RECT client{};
    GetClientRect(item.hwndItem,&client);
    RECT surface=client;
    MapWindowPoints(item.hwndItem,dropdown,reinterpret_cast<POINT*>(&surface),2);
    paintOnDropdown(item.hDC,client,surface,[&](HDC dc,RECT r){
        const auto outline=[&](const RECT& shape,int radius){
            if(contrast)ui::card(dc,shape,radius,CLR_INVALID,c.line);
            if(focused)ui::card(dc,shape,radius,CLR_INVALID,c.focus);
        };
        if(card){
            const bool network=choice==10;
            const std::wstring state=network?radio.networkStatus():radio.bluetooth;
            const bool active=connected(state);
            const int d=p(dot),inset=(height(r)-d)/2;
            if(active)ui::card(dc,{inset,inset,inset+d+1,inset+d+1},d/2,c.accent);
            ui::icon(dc,network?networkGlyph(radio):Glyph::bluetooth,symbolAt(inset+p(10),inset+p(10),p(20)),
                active?onAccent:c.quiet);
            surfaceText(dc,caption,{inset+d+p(8),p(8),r.right-p(10),p(31)},bold,disabled?c.quiet:c.text);
            surfaceText(dc,state,{inset+d+p(8),p(30),r.right-p(10),p(52)},smallFont,c.quiet);
            outline(r,height(r)/2);
        }else if(round){
            const bool muted=choice==8&&volumeMuted;
            if(muted)ui::card(dc,r,height(r)/2,c.accent);
            const int size=p(18);
            ui::icon(dc,choice==8?Glyph::sound:Glyph::settings,symbolAt((width(r)-size)/2,(height(r)-size)/2,size),
                muted?onAccent:disabled?c.quiet:c.text);
            if(muted)ui::icon(dc,Glyph::close,symbolAt(width(r)-p(17),height(r)-p(17),p(10)),onAccent);
            outline(r,height(r)/2);
        }else{
            const int d=p(circle),left=(width(r)-d)/2,size=p(19);
            ui::icon(dc,action->glyph,symbolAt(left+(d-size)/2,(d-size)/2,size),disabled?c.quiet:c.text);
            ui::label(dc,action->caption,{0,p(48),r.right,p(68)},smallFont,c.quiet,
                DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
            outline({left,0,left+d,d},d/2);
        }
    });
    return true;
}

void App::paintControlSlider(HWND control,HDC target) {
    const auto c=palette();
    const auto onAccent=lightTheme()?c.card:c.base;
    RECT client{};
    GetClientRect(control,&client);
    RECT surface=client;
    MapWindowPoints(control,dropdown,reinterpret_cast<POINT*>(&surface),2);
    const bool enabled=IsWindowEnabled(control)!=FALSE;
    const bool volume=GetDlgCtrlID(control)==detail+31;
    const int value=std::clamp(static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0)),0,100);
    const bool focused=GetFocus()==control&&!(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    paintOnDropdown(target,client,surface,[&](HDC dc,RECT r){
        const int h=height(r);
        // The fill never gets shorter than the circle that holds the icon.
        const int filled=h+MulDiv(std::max(0,width(r)-h),value,100);
        if(enabled)ui::card(dc,{0,0,filled+1,h+1},h/2,volume&&volumeMuted?c.quiet:c.accent);
        const int size=p(18);
        ui::icon(dc,volume?Glyph::sound:Glyph::brightness,symbolAt((h-size)/2,(h-size)/2,size),enabled?onAccent:c.quiet);
        const RECT amount{width(r)-p(58),0,width(r)-p(14),h};
        const std::wstring text=enabled?std::to_wstring(value)+L"%":L"—";
        ui::label(dc,text,amount,bold,enabled&&filled>amount.left+width(amount)/2?onAccent:c.text,
            DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
        if(contrast)ui::card(dc,r,h/2,CLR_INVALID,c.line);
        if(focused)ui::card(dc,r,h/2,CLR_INVALID,c.focus);
    });
}

// A press moves the value to the pointer and dragging follows it. Volume changes while it moves;
// brightness, a slow DDC/CI request, on release. Keys stay with the trackbar.
bool App::controlSliderInput(HWND control,UINT msg,WPARAM w,LPARAM l) {
    const bool volume=GetDlgCtrlID(control)==detail+31;
    auto& remainder=controlWheelRemainder[volume?0:1];
    const auto position=[&]{return static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));};
    const auto move=[&](int value){
        value=std::clamp(value,0,100);
        if(value==position())return false;
        SendMessageW(control,TBM_SETPOS,TRUE,value);
        if(volume)audioChanged(control);
        InvalidateRect(control,nullptr,FALSE);
        return true;
    };
    const auto follow=[&]{
        RECT area{};
        GetClientRect(control,&area);
        const int h=height(area);
        move(MulDiv(GET_X_LPARAM(l)-h/2,100,std::max(1,static_cast<int>(width(area))-h)));
    };
    switch(msg){
    case WM_NCDESTROY:
        if(brightnessDrag==control)brightnessDrag=nullptr;
        remainder=0;
        if(dropdownAccessibility)dropdownAccessibility->ClearHwndProps(control,
            static_cast<DWORD>(OBJID_CLIENT),CHILDID_SELF,&PROPID_ACC_NAME,1);
        RemovePropW(control,ui::surfaceWheelControl);
        return false;
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        // As for the other controls, the focus outline is for the keyboard.
        SendMessageW(GetAncestor(control,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        if(IsWindowEnabled(control)){
            SetFocus(control);
            SetCapture(control);
            if(GetCapture()==control){
                if(!volume&&brightnessDrag!=control){
                    brightnessDrag=control;
                    brightnessDragStart=position();
                }
                follow();
            }
        }
        return true;
    case WM_MOUSEMOVE:
        if(GetCapture()!=control)return false;
        follow();
        return true;
    case WM_LBUTTONUP:
        if(GetCapture()!=control)return false;
        follow();
        if(brightnessDrag==control){
            brightnessDrag=nullptr;
            if(position()!=brightnessDragStart)audioChanged(control);
        }
        ReleaseCapture();
        return true;
    case WM_CANCELMODE:
        if(GetCapture()==control)ReleaseCapture();
        return false;
    case WM_CAPTURECHANGED:
        if(brightnessDrag==control){
            brightnessDrag=nullptr;
            move(brightnessDragStart);
        }
        return false;
    case WM_MOUSEWHEEL:{
        if(!IsWindowEnabled(control)||GetCapture()==control)return true;
        const int step=controlSliderWheelStep(GET_WHEEL_DELTA_WPARAM(w),remainder);
        if(step&&move(position()+step)&&!volume)audioChanged(control);
        return true;
    }
    default:return false;
    }
}

// The pointer reaches a button's drawn pixels or, through the keyed ones, the input window behind, so
// the hovered button follows the cursor position rather than either window's messages.
void App::updateControlHover() {
    if(!controlOverview())return;
    POINT cursor{};
    GetCursorPos(&cursor);
    const auto top=WindowFromPoint(cursor);
    HWND next{};
    if(top==dropdown||GetParent(top)==dropdown||dropdownSurface.isInputWindow(top))next=childAt(dropdown,cursor);
    if(next==dropdownHover)return;
    const auto previous=std::exchange(dropdownHover,next);
    syncSurface(dropdown);
    if(previous&&IsWindow(previous))InvalidateRect(previous,nullptr,FALSE);
    if(next)InvalidateRect(next,nullptr,FALSE);
}
} // namespace dx
