#include "app/app.h"
#include "app/tool/settings_choices.h"
#include "app/tool/settings_pane.h"
#include "app/tool/settings_paint.h"
// How the settings window draws its texts, its buttons and the preview of a plugin.

namespace dx {
namespace {
namespace frame=ui::settingsFrame;
// The colour (of settingsTints) and the sign of each category, in the order of pluginStoreCategories().
struct StoreTile { int tint; Glyph sign; };
constexpr std::array<StoreTile,8> storeTiles{{{2,Glyph::list},{10,Glyph::monitor},{6,Glyph::music},{4,Glyph::search},
    {5,Glyph::info},{1,Glyph::settings},{15,Glyph::brightness},{11,Glyph::gamepad}}};
// Text on a filled surface, whatever accent the user chose.
COLORREF inkOn(COLORREF face) {
    constexpr COLORREF white=RGB(255,255,255),black=RGB(0,0,0);
    return ui::contrast(white,face)>=4.5||ui::contrast(white,face)>=ui::contrast(black,face)?white:black;
}
// The surface of the large card, from its top to its bottom: the card in the colour of the category.
std::pair<COLORREF,COLORREF> heroSurface(const ui::Theme& c,int tile,bool light) {
    const auto tint=ui::settingsTints[static_cast<size_t>(storeTiles[static_cast<size_t>(std::clamp(tile,0,
        static_cast<int>(storeTiles.size())-1))].tint)];
    const auto colour=RGB(tint.red,tint.green,tint.blue);
    return {ui::mix(c.card,colour,light?.20:.46),ui::mix(c.card,colour,light?.08:.22)};
}
}
void App::drawSettingsHero(HDC dc,RECT area,int tile) const {
    const auto c=palette();
    const int radius=p(frame::cardRadius);
    if(highContrast()){ui::card(dc,area,radius,c.card,c.line);return;}
    const auto [top,bottom]=heroSurface(c,tile,lightTheme());
    ui::shadedCard(dc,area,radius,top,bottom);
}
COLORREF App::settingsUnder(HWND control) const {
    const auto c=palette();
    const auto* pane=pagePane(GetParent(control));
    if(!pane)return setupStep>=0&&GetParent(control)==tool?settingsGround():c.card;
    POINT origin{};MapWindowPoints(control,pane->window,&origin,1);
    // The top of the surface is the end that is nearer to the text in both themes.
    if(PtInRect(&pane->hero,origin))
        return highContrast()?c.card:heroSurface(c,pane->heroTile,lightTheme()).first;
    const auto& groups=pane->sections;
    return std::any_of(groups.begin(),groups.end(),[&](const RECT& group){return PtInRect(&group,origin)!=FALSE;})?
        c.card:settingsGround();
}
void App::paintSettingsUnder(HDC dc,HWND control,const RECT& client) const {
    ui::fill(dc,client,settingsUnder(control));
    const auto* pane=pagePane(GetParent(control));
    if(highContrast()||!pane)return;
    POINT origin{};MapWindowPoints(control,pane->window,&origin,1);
    if(!PtInRect(&pane->hero,origin))return;
    auto area=pane->hero;
    OffsetRect(&area,-origin.x,-origin.y);
    drawSettingsHero(dc,area,pane->heroTile);
}

LRESULT CALLBACK App::settingLabelSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_GETOBJECT)
        if(const auto answer=reinterpret_cast<App*>(context)->answerAutomation(hwnd,w,l))return *answer;
    if(msg==WM_PAINT){
        auto& app=*reinterpret_cast<App*>(context);
        const auto& c=app.palette();
        PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            app.paintSettingsUnder(output,hwnd,client);
            const auto style=textStyle(hwnd);
            const auto text=windowText(hwnd);
            const auto under=app.settingsUnder(hwnd);
            if(style==SettingsText::tile){
                const auto at=static_cast<size_t>(std::clamp(static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(hwnd,settingTile)))-1,
                    0,static_cast<int>(storeTiles.size())-1));
                const int size=width(client);
                app.drawSettingsTile(output,client,storeTiles[at].tint,size*2/9,size*9/16,storeTiles[at].sign);
                return;
            }
            if(style==SettingsText::badge){
                const int high=app.p(20);
                RECT mark=client;
                mark.top+=std::max(0,(height(mark)-high)/2);mark.bottom=std::min(client.bottom,mark.top+high);
                const auto face=app.highContrast()?c.base:app.settingsInset(under,1.25);
                ui::card(output,mark,height(mark)/2,face,app.highContrast()?c.line:CLR_INVALID);
                ui::label(output,text,{mark.left+app.p(8),mark.top,mark.right-app.p(6),mark.bottom},app.smallFont,
                    ui::readable(c.quiet,c.text,face),DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
                return;
            }
            const HFONT font=style==SettingsText::note?app.smallFont:style==SettingsText::heading?app.headline:
                style==SettingsText::title?app.bold:app.font;
            const auto color=style==SettingsText::note||style==SettingsText::value?
                under==c.card?c.quiet:ui::readable(c.quiet,c.text,under):c.text;
            const UINT align=(GetWindowLongPtrW(hwnd,GWL_STYLE)&SS_TYPEMASK)==SS_RIGHT?DT_RIGHT:DT_LEFT;
            auto area=client;
            area.top+=std::max(0,(height(area)-static_cast<int>(ui::textSize(text,font,std::max(1,width(area))).cy))/2);
            ui::label(output,text,area,font,color,align|DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX);
        });
        EndPaint(hwnd,&ps);
        return 0;
    }
    if(msg==WM_SETTEXT)return storeControlText(hwnd,reinterpret_cast<const wchar_t*>(l));
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,settingLabelSkin,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

// The preview stands as a widget would on the desktop, no wider than this and as tall as its parts. Unlike a widget
// it says how many rows of a list it leaves out.
namespace {
ViewMetrics sampleMetrics(ViewMetrics sizes) {
    sizes.listMore=sizes.caption;
    return sizes;
}
}
int App::pluginSampleHeight(int width) {
    if(!pluginPage.sample)return 0;
    const int pad=p(widgetPadding),wide=std::min(width,p(ui::settingsFrame::sampleWidest));
    return ui::settingsSampleHeight(layoutPluginView(*pluginPage.sample,std::max(0,wide-2*pad),
        sampleMetrics(viewMetrics())).height,pad,p(ui::settingsFrame::sampleTallest));
}
void App::paintPluginSample(HDC dc,const RECT& client) {
    const auto c=palette();
    ui::fill(dc,client,c.card);
    if(!pluginPage.sample)return;
    const int pad=p(widgetPadding);
    RECT face=client;
    face.right=std::min<LONG>(client.right,client.left+p(ui::settingsFrame::sampleWidest));
    ui::widgetSurface(dc,face,p(ui::widgetRadius),c.base,ui::widgetShade(c.base,lightTheme()),c.line,RGB(255,255,255),highContrast());
    const auto layout=layoutPluginView(*pluginPage.sample,std::max(0,static_cast<int>(width(face))-2*pad),
        sampleMetrics(viewMetrics()));
    RECT inner={face.left+pad,face.top+pad,face.right-pad,face.bottom-pad},note=inner;
    const bool cut=ui::settingsSampleCut(layout.height,pad,p(ui::settingsFrame::sampleTallest));
    if(cut){
        note.top=inner.bottom-static_cast<LONG>(ui::textSize(L"あ",smallFont).cy);
        inner.bottom=note.top-p(8);
    }
    const int saved=SaveDC(dc);
    IntersectClipRect(dc,inner.left,inner.top,inner.right,inner.bottom);
    drawViewLayout(dc,layout,{inner.left,inner.top});
    RestoreDC(dc,saved);
    // What is left out is said, as the picture is looked at before the plugin is allowed. Drawn after the parts, so
    // that it is read after them too.
    if(cut)ui::label(dc,uiText(L"続きは表示していません"),note,smallFont,c.quiet,DT_SINGLELINE|DT_CENTER|DT_NOPREFIX);
}
// A STATIC without SS_NOTIFY, so that the pointer goes through it: nothing in the picture can be pressed.
LRESULT CALLBACK App::pluginSampleSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_GETOBJECT)
        if(const auto answer=app.answerAutomation(hwnd,w,l))return *answer;
    if(msg==WM_PAINT){
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){app.paintPluginSample(output,client);});
        EndPaint(hwnd,&ps);
        return 0;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,pluginSampleSkin,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

// The native cue of an empty field is too faint on a dark one.
LRESULT CALLBACK App::settingsCueSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND&&GetWindowTextLengthW(hwnd)==0)return 1; // The cue covers the whole field.
    if((msg==WM_PAINT||msg==WM_PRINTCLIENT)&&GetWindowTextLengthW(hwnd)==0){
        const auto& app=*reinterpret_cast<App*>(context);
        const auto c=app.palette();
        std::array<wchar_t,64> cue{};
        SendMessageW(hwnd,EM_GETCUEBANNER,reinterpret_cast<WPARAM>(cue.data()),static_cast<LPARAM>(cue.size()));
        PAINTSTRUCT ps{};
        const auto dc=msg==WM_PAINT?BeginPaint(hwnd,&ps):reinterpret_cast<HDC>(w);
        RECT area{};
        GetClientRect(hwnd,&area);
        const auto paint=[&](HDC output){
            const auto face=app.settingsInset(hwnd==app.find?app.settingsPanel():c.card);
            ui::fill(output,area,face);
            // Only its own composition. The boxes share one input context, so a box without the keyboard would
            // take what is composed in another for its own, and be left without its cue.
            if((GetPropW(hwnd,launcherImeActive)||GetFocus()==hwnd)&&composingLauncherText(hwnd))return;
            area.left+=LOWORD(SendMessageW(hwnd,EM_GETMARGINS,0,0))+app.p(2); // The caret stands before it.
            surfaceText(output,cue.data(),area,app.font,ui::readable(c.quiet,c.text,face));
        };
        // WM_PRINTCLIENT has no paint rectangle, so it draws straight into the given DC.
        if(msg==WM_PAINT){bufferedPaint(dc,ps.rcPaint,paint);EndPaint(hwnd,&ps);}
        else paint(dc);
        return 0;
    }
    if(msg==WM_IME_STARTCOMPOSITION||msg==WM_IME_ENDCOMPOSITION)return composeOverCue(hwnd,msg,w,l);
    if(msg==WM_NCDESTROY){RemovePropW(hwnd,launcherImeActive);nameControl(hwnd,{});RemoveWindowSubclass(hwnd,settingsCueSkin,key);}
    return DefSubclassProc(hwnd,msg,w,l);
}

void App::drawMaterialChoice(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const bool chosen=GetPropW(paint.window,L"DesktopExtension.SettingSelected")!=nullptr;
    const bool frost=id==setting+7;
    const int inset=p(8),outerRadius=p(cardCorner());
    ui::card(dc,r,outerRadius,pressed?c.raised:isHover?c.hover:c.card,focused?c.focus:chosen?c.accent:c.line);
    const int top=r.top+inset,bottom=r.bottom-inset-p(22),middle=(r.left+r.right)/2;
    ui::card(dc,{r.left+inset,top,r.right-inset,bottom},outerRadius-inset,
        frost?c.raised:ui::mix(c.raised,c.accent,.18));
    const auto chipColor=frost?ui::mix(c.base,c.raised,.48):ui::mix(c.base,c.card,.48);
    ui::card(dc,{middle-p(31),top+p(6),middle+p(31),top+p(17)},p(6),chipColor,ui::mix(c.line,c.text,frost?.11:.32));
    ui::icon(dc,Glyph::search,symbolAt(middle-p(24),top+p(8),p(7)),c.quiet);
    ui::fill(dc,{middle-p(11),top+p(10),middle+p(19),top+p(10)+1},c.quiet);
    ui::card(dc,{middle-p(31),bottom-p(17),middle+p(31),bottom-p(4)},p(5),chipColor);
    for(int i=0;i<4;++i){
        const int x=middle+p(-23+13*i),y=bottom-p(14);
        ui::card(dc,symbolAt(x,y,p(7)),p(2),i==1?c.accent:ui::mix(c.raised,c.text,.30));
    }
    const RECT label{r.left+inset,bottom+p(4),r.right-inset,r.bottom-inset};
    const int check=p(13);
    if(chosen)ui::icon(dc,Glyph::check,
        symbolAt(label.right-check,label.top+(height(label)-check)/2,check),c.accent);
    surfaceText(dc,caption,{label.left,label.top,label.right-check-p(4),label.bottom},font,tint);
}

void App::drawSettingToggle(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const bool enabled=GetPropW(paint.window,L"DesktopExtension.SettingOn")!=nullptr;
    // The window is larger than the switch: the ring of the focus stands around it.
    const int wide=p(42),tall=p(24),y=(height(r)-tall)/2,x=r.right-p(4)-wide;
    if(focused)ui::card(dc,{x-p(2),y-p(2),x+wide+p(2),y+tall+p(2)},tall/2+p(2),CLR_INVALID,c.focus);
    // 0 is off and 1 is on; it is in between while the knob slides.
    const double at=toggleSlide.start&&paint.id==setting+toggleSlide.id?
        ui::segmentPosition(toggleSlide.from,toggleSlide.to,motionSince(toggleSlide.start)):enabled?1.0:0.0;
    const RECT track{x,y,x+wide,y+tall};
    // A press makes the knob wider, towards the side it will move to.
    const int round=tall-2*p(2),reach=pressed?p(4):0;
    const int knobOff=x+p(2),knobOn=x+wide-p(2)-round-reach;
    const int left=knobOff+static_cast<int>(std::lround(at*(knobOn-knobOff)));
    const RECT knob{left,y+p(2),left+round+reach,y+p(2)+round};
    if(highContrast()){
        ui::card(dc,track,tall/2,at>.5?c.accent:c.base,c.text);
        ui::card(dc,knob,round/2,at>.5?c.base:c.text);
        return;
    }
    const auto face=ui::mix(settingsInset(c.card,lightTheme()?2.6:2.4),lightTheme()?c.accent:ui::strong(c.accent,c.card),at);
    ui::card(dc,track,tall/2,face);
    ui::knob(dc,knob,face);
}

void App::drawSettingsSlider(HDC dc,const RECT& area,RECT track,double share,bool enabled) const {
    const auto c=palette();
    share=std::clamp(share,0.,1.);
    const int middle=(track.top+track.bottom)/2,line=p(5);
    track.top=middle-line/2;track.bottom=track.top+line;
    const int x=track.left+static_cast<int>(std::lround(width(track)*share));
    const auto rest=highContrast()?c.track:settingsInset(c.card,2),filled=highContrast()||lightTheme()?c.accent:ui::strong(c.accent,c.card);
    // It starts and ends with the way of the knob, and is as round there.
    ui::card(dc,track,line/2,rest);
    if(x>track.left)ui::card(dc,{track.left,track.top,x+1,track.bottom},line/2,enabled?filled:ui::mix(rest,filled,.4));
    if(!enabled)return;
    const int size=std::min(p(18),static_cast<int>(height(area)));
    const RECT knob{x-size/2,middle-size/2,x-size/2+size,middle-size/2+size};
    if(highContrast())ui::card(dc,knob,size/2,c.text);
    else{
        ui::knob(dc,knob,c.card);
        if(lightTheme())ui::card(dc,knob,size/2,CLR_INVALID,ui::mix(c.card,c.text,.16));
    }
}

// The sign of a page: white on a tile in the colour of the page, a little lighter where the light falls.
void App::drawSettingsTile(HDC dc,RECT area,int at,int radius,int glyph,std::optional<Glyph> other) const {
    const auto c=palette();
    const auto place=static_cast<size_t>(std::clamp(at,0,static_cast<int>(ui::settingsTints.size())-1));
    const auto tint=ui::settingsTints[place];
    const COLORREF face=RGB(tint.red,tint.green,tint.blue);
    const auto sign=symbolAt(area.left+(width(area)-glyph)/2,area.top+(height(area)-glyph)/2,glyph);
    if(highContrast())ui::card(dc,area,radius,c.text);
    else ui::shadedCard(dc,area,radius,ui::mix(face,RGB(255,255,255),ui::settingsTileTop),face);
    ui::icon(dc,other.value_or(pageGlyphs[place]),sign,highContrast()?c.base:RGB(255,255,255));
}

// The sign of the page beside its title: in the colour of the text, on a plain badge.
void App::drawSettingsHeaderIcon(HDC dc,RECT area,Glyph glyph) const {
    const auto c=palette();
    const auto ground=settingsGround();
    ui::card(dc,area,p(12),highContrast()?c.base:settingsInset(ground,1.0),
        highContrast()?c.line:ui::mix(ground,c.text,.08));
    const int size=std::max(1,MulDiv(width(area),frame::titleGlyph,frame::titleTile));
    ui::icon(dc,glyph,symbolAt(area.left+(width(area)-size)/2,area.top+(height(area)-size)/2,size),c.text);
}

void App::drawSettingsNavButton(const ButtonPaint& paint, bool selected) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const int at=paint.id-nav;
    const bool system=highContrast();
    const int radius=p(ui::rowRadius);
    // Where this row is in the list, to draw its part of the plate, also while the plate is on its way.
    int plate=height(r);
    for(const auto& place:ui::settingsNavPlaces(settingsPageCount(),p(2),p(frame::navRow),p(frame::navGroupGap)))
        if(place.page==at&&GetParent(paint.window)==settingsNav.window)
            plate=static_cast<int>(std::lround(settingsPlate.drawn))-place.top;
    if(GetParent(paint.window)!=settingsNav.window&&selected)plate=0; // The sample of the components window.
    if(!selected&&(paint.hover||paint.pressed))
        ui::card(dc,r,radius,system?c.hover:settingsInset(settingsPanel(),paint.pressed?1.3:.8));
    if(std::abs(plate)<height(r)){
        const RECT shown{r.left,plate,r.right,plate+height(r)};
        if(GetParent(paint.window)==settingsNav.window)drawSettingsPlate(dc,shown);
        else ui::card(dc,shown,radius,ui::mix(settingsPanel(),c.accent,lightTheme()?.14:.2));
    }
    const bool inverted=system&&std::abs(plate)<height(r)/2;
    if(paint.focused){
        // On the highlight of the system the ring has the colour of its text, inside the plate.
        RECT ring=r;
        if(inverted)InflateRect(&ring,-p(2),-p(2));
        ui::card(dc,ring,inverted?ui::innerRadius(radius,p(2)):radius,CLR_INVALID,inverted?GetSysColor(COLOR_HIGHLIGHTTEXT):c.focus);
    }
    // A bare sign in one colour, in the middle of its place before the name. It is quieter on a row at rest.
    const int slot=p(frame::navTile),glyph=p(frame::navGlyph),x=p(7),y=(height(r)-glyph)/2;
    const COLORREF ink=system?inverted?GetSysColor(COLOR_HIGHLIGHTTEXT):c.text:
        paint.disabled?c.quiet:selected||paint.hover||paint.pressed?c.text:
        ui::readable(c.quiet,c.text,settingsPanel(),3.0);
    ui::icon(dc,pageGlyphs[static_cast<size_t>(at)],symbolAt(x+(slot-glyph)/2,y,glyph),ink);
    surfaceText(dc,paint.caption,{x+slot+p(10),0,r.right-p(6),r.bottom},font,
        inverted?GetSysColor(COLOR_HIGHLIGHTTEXT):paint.tint);
}

void App::drawSettingsBodyButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    auto r=paint.rect;
    auto dc=paint.dc;
    const auto& caption=paint.caption;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const bool chosen=GetPropW(paint.window,L"DesktopExtension.SettingSelected")!=nullptr;
    const bool choice=GetPropW(paint.window,settingChoice)!=nullptr;
    if(const auto row=static_cast<HWND>(GetPropW(paint.window,segmentRow))){drawSettingSegment(paint,row);return;}
    const bool open=choice&&paint.window==settingsChoicePopup.anchor,system=highContrast();
    if(choice){
        // The value stands at the end of the row, as plain text does, with the sign for a list beside it. Only
        // the pointer, the focus and the open list show how far the field goes.
        const bool plate=isHover||pressed||open;
        if(plate||focused||system)ui::card(dc,r,p(ui::controlRadius),plate?system?c.hover:settingsInset(c.card,pressed?1.5:1):CLR_INVALID,
            focused?c.focus:system?c.line:CLR_INVALID);
        const int sign=p(18),mark=p(9);
        const RECT box=symbolAt(r.right-p(4)-sign,r.top+(height(r)-sign)/2,sign);
        const auto ground=system?c.base:settingsInset(c.card,plate?2.4:1.4);
        ui::card(dc,box,p(5),ground);
        const int middle=(box.top+box.bottom)/2,at=box.left+(sign-mark)/2;
        const auto ink=ui::readable(c.quiet,c.text,ground);
        ui::icon(dc,Glyph::chevronUp,symbolAt(at,middle-mark+p(1),mark),ink);
        ui::icon(dc,Glyph::chevronDown,symbolAt(at,middle-p(1),mark),ink);
        ui::label(dc,caption,{r.left+p(8),r.top,box.left-p(8),r.bottom},font,tint,
            DT_SINGLELINE|DT_VCENTER|DT_RIGHT|DT_END_ELLIPSIS|DT_NOPREFIX);
        return;
    }
    const auto under=settingsUnder(paint.window);
    if(under!=c.card)paintSettingsUnder(dc,paint.window,r); // On the large card of the store.
    const bool pill=GetPropW(paint.window,settingPill)!=nullptr;
    if(GetPropW(paint.window,settingPrimary)||(pill&&chosen)){
        const auto quiet=system?c.base:settingsInset(under,1.25);
        auto fill=system?GetSysColor(COLOR_HIGHLIGHT):lightTheme()?c.accent:ui::strong(c.accent,under);
        if(!system&&(isHover||pressed))fill=ui::mix(fill,c.text,pressed?.18:.09);
        if(paint.disabled)fill=quiet;
        const auto ink=paint.disabled?system?GetSysColor(COLOR_GRAYTEXT):ui::readable(c.quiet,c.text,quiet):
            system?GetSysColor(COLOR_HIGHLIGHTTEXT):inkOn(fill);
        ui::card(dc,r,height(r)/2,fill,system&&(paint.disabled||!focused)?c.line:CLR_INVALID);
        if(focused){
            // A ring in the colour of the text, inside: the button fills its window.
            RECT ring=r;InflateRect(&ring,-p(2),-p(2));
            ui::card(dc,ring,height(ring)/2,CLR_INVALID,ink);
        }
        ui::label(dc,caption,{r.left+p(8),r.top,r.right-p(8),r.bottom},font,ink,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        return;
    }
    const auto rest=system?c.card:settingsInset(under,1.25);
    const auto face=chosen?ui::mix(rest,c.accent,.16):isHover||pressed?system?c.hover:settingsInset(under,pressed?2.4:1.9):rest;
    ui::card(dc,r,height(r)/2,face,focused?c.focus:system?c.line:CLR_INVALID);
    r.left+=p(8);r.right-=p(8);
    ui::label(dc,caption,r,font,chosen?c.accent:tint,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}
// Each segment draws its part of one track, and the part of the selection that is over it.
void App::drawSettingSegment(const ButtonPaint& paint,HWND row) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const int packed=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(paint.window,segmentPlace)));
    const int index=(packed&0xff)-1,count=packed>>8,w=width(r);
    const int chosen=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(row,segmentChosen)))-1;
    const double at=segmentSlide.start&&segmentSlide.row==row?
        ui::segmentPosition(segmentSlide.from,segmentSlide.to,motionSince(segmentSlide.start)):chosen;
    const int edge=std::max(0,(height(r)-p(ui::controlHeight))/2);
    const RECT track{-index*w,edge,(count-index)*w,r.bottom-edge};
    const int outer=height(track)/2,ring=p(2),round=ui::innerRadius(outer,ring);
    const bool system=highContrast();
    const auto ground=system?c.base:settingsInset(c.card,1.1);
    ui::card(dc,track,outer,ground,system?c.line:CLR_INVALID);
    const RECT inner{ring,track.top+ring,w-ring,track.bottom-ring};
    if(index!=chosen&&(paint.hover||paint.pressed))
        ui::card(dc,inner,round,system?c.hover:settingsInset(ground,paint.pressed?1.4:.8));
    auto ink=index==chosen?c.accent:paint.tint;
    if(chosen>=0){
        // The chosen one lies on the track as a card of its own.
        const int left=static_cast<int>(std::lround((at-index)*w));
        const RECT plate{left+inner.left,inner.top,left+inner.right,inner.bottom};
        const auto face=system||lightTheme()?c.card:ui::mix(ground,c.text,.16);
        if(index==chosen&&!system)ink=ui::readable(c.accent,c.text,face);
        if(!system){
            RECT shade=plate;OffsetRect(&shade,0,1);
            ui::card(dc,shade,round,ui::mix(ground,RGB(0,0,0),lightTheme()?.14:.3));
        }
        ui::card(dc,plate,round,face,system?c.accent:CLR_INVALID);
    }
    if(paint.focused)ui::card(dc,inner,round,CLR_INVALID,c.focus);
    ui::label(dc,paint.caption,inner,font,ink,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}
} // namespace dx
