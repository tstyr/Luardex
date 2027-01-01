// What the widget of a plugin shows on the desktop and what is done with it: the fonts of its display's scale, the
// layout, the painting and the pointer.
#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/plugin_reason.h"
#include <windowsx.h>

namespace dx {
namespace {
constexpr int widgetRadius=ui::widgetRadius; // DIP, as widgetPadding.

// sliderTrack() answers inside a control; a widget paints its slider where it is.
RECT sliderLine(RECT area,int pad,int line) {
    RECT track=sliderTrack({0,0,static_cast<LONG>(width(area)),static_cast<LONG>(height(area))},pad,line);
    OffsetRect(&track,area.left,area.top);
    return track;
}
}

// Every font the widgets are drawn with, each beside the height display() gives it, so that a member and its
// size cannot drift apart. Faces and weights are taken from the primary display's fonts.
std::array<App::DeskFontSlot,DeskFonts::count> App::deskFontTable() const {
    const auto table=std::to_array<DeskFontSlot>({
        {&App::font,typeStyle(1).size},{&App::bold,typeStyle(2).size},{&App::smallFont,typeStyle(0).size},
        {&App::heading,typeStyle(3).size},{&App::hero,typeStyle(4).size},{&App::plainHeading,typeStyle(3).size},
        {&App::headline,ui::type::headline.size},{&App::batteryFont,10},
        {&App::weatherTemperatureFont,typeStyle(5).size},{&App::mono,typeStyle(6).size},
        {&App::pluginIconFont,17},{&App::editFont,typeStyle(1).size}});
    static_assert(std::tuple_size_v<decltype(table)> ==DeskFonts::count,"Every slot needs a font and a size");
    return table;
}

// The faces and weights are those display() made for the primary display; only the heights differ.
const DeskFonts& App::fontsForDisplay(UINT monitorDpi) {
    const UINT scale=deskScale(monitorDpi);
    const auto table=deskFontTable();
    std::array<LOGFONTW,DeskFonts::count> from{};
    for(size_t i=0;i<DeskFonts::count;++i)
        if(const HFONT handle=this->*table[i].font)GetObjectW(handle,sizeof(from[i]),&from[i]);
    auto found=std::find_if(widgetUi.deskFonts.begin(),widgetUi.deskFonts.end(),[&](const auto& set){return set->scale==scale;});
    // Compared by what they are: a new font may be given the handle of a deleted one.
    if(found!=widgetUi.deskFonts.end()&&std::memcmp((*found)->from.data(),from.data(),sizeof(from))==0)return **found;
    auto made=std::make_unique<DeskFonts>();
    made->scale=scale;
    made->from=from;
    bool complete=true;
    for(size_t i=0;i<DeskFonts::count;++i){
        if(!(this->*table[i].font))continue;
        LOGFONTW wanted=from[i];
        wanted.lfHeight=-dip(table[i].size,scale);
        // How the text of an EDIT control is smoothed depends on its size, too.
        made->fonts[i]=table[i].font==&App::editFont?
            ui::createInputFont(from[i].lfFaceName,dip(table[i].size,scale),from[i].lfWeight):CreateFontIndirectW(&wanted);
        complete=complete&&made->fonts[i];
    }
    if(!complete)log(L"Widget fonts for another scale unavailable; the primary ones are used");
    if(found!=widgetUi.deskFonts.end()){*found=std::move(made);return **found;}
    widgetUi.deskFonts.push_back(std::move(made));
    return *widgetUi.deskFonts.back();
}

void App::dropUnusedDeskFonts() {
    std::erase_if(widgetUi.deskFonts,[&](const auto& set){
        return std::none_of(widgetUi.deskWidgets.begin(),widgetUi.deskWidgets.end(),
            [&](const auto& widget){return widget->dpi&&deskScale(widget->dpi)==set->scale;});
    });
}

App::DeskScale::DeskScale(App& owner,const DeskWidget& widget):app(owner),dpi(owner.dpi) {
    // The primary display, or one scaled like it: nothing changes at all.
    if(!widget.dpi||app.deskScale(widget.dpi)==app.deskScale(0))return;
    const auto& set=app.fontsForDisplay(widget.dpi);
    const auto table=app.deskFontTable();
    for(size_t i=0;i<DeskFonts::count;++i){
        fonts[i]=app.*table[i].font;
        if(set.fonts[i])app.*table[i].font=set.fonts[i];
    }
    app.dpi=widget.dpi;
    swapped=true;
}

App::DeskScale::~DeskScale() {
    if(!swapped)return;
    const auto table=app.deskFontTable();
    for(size_t i=0;i<DeskFonts::count;++i)app.*table[i].font=fonts[i];
    app.dpi=dpi;
}

void App::layoutDeskWidget(DeskWidget& widget) {
    widget.layout={};
    if(!widget.window||!widget.shown)return;
    const DeskScale scale(*this,widget);
    RECT client{};
    GetClientRect(widget.window,&client);
    widget.layout=layoutPluginView(widget.view,std::max(0,static_cast<int>(width(client))-2*p(widgetPadding)),
        viewMetrics());
}

// The parts were measured with the fonts that display() has just replaced.
void App::layoutDeskWidgets() {
    for(const auto& widget:widgetUi.deskWidgets){
        if(!widget||!widget->window)continue;
        layoutDeskWidget(*widget);
        InvalidateRect(widget->window,nullptr,FALSE);
    }
}

bool App::giveDeskWidget(DeskWidget& widget,PluginPanelInput input) {
    std::vector<PluginPanelInput> inputs;
    if(widgetUi.field.widget==&widget)inputs=widgetUi.field.live.before(std::move(input));
    else inputs.push_back(std::move(input));
    bool taken=false;
    for(auto& each:inputs){
        const auto number=plugins?plugins->widgetInput(widget.plugin,widget.widget,std::move(each)):0;
        if(number)widget.sent=number;
        taken=number!=0; // Of the last one, which is what was asked for.
    }
    if(taken)return true;
    if(widget.shown){
        widget.view=*widget.shown;
        keepViewDrafts(widget.view,widget.drafts,widgetUi.field.widget==&widget?widgetUi.field.id:std::wstring{});
        layoutDeskWidget(widget);
        if(widget.window)InvalidateRect(widget.window,nullptr,FALSE);
    }
    return false;
}

void App::paintDeskWidget(DeskWidget& widget,HDC dc,const RECT& client) {
    const auto c=palette();
    const int pad=p(widgetPadding);
    ui::fill(dc,client,c.base);
    ui::widgetSurface(dc,client,p(widgetRadius),c.base,ui::widgetShade(c.base,lightTheme()),c.line,RGB(255,255,255),highContrast());
    const auto marks=[&]{
        if(widgetUi.toolbar)paintArrangeMarks(widget,dc,client);
        else if(widget.stack.count>1&&(widget.over||widgetUi.stackCycled==widget.stackId))
            paintStackDots(dc,client,widget.stack,deskScale(widget.dpi));
    };
    if(deskWidgetShielded(widget)){
        // In place of the view, and of a message too, which may quote the plugin.
        const int top=client.top+pad,mark=p(16),row=p(18);
        ui::icon(dc,Glyph::shield,symbolAt(pad,top+(row-mark)/2,mark),c.accent);
        ui::label(dc,uiText(L"プライバシー保護中"),{pad+mark+p(6),top,client.right-pad,top+row},bold,c.text,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        // Only where at least a line of it fits.
        if(const RECT body{pad,top+p(24),client.right-pad,client.bottom-pad};height(body)>=row)
            ui::label(dc,uiText(L"画面共有中は内容を非表示にしています"),body,font,c.quiet,DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX);
        marks();
        return;
    }
    if(!widget.message.empty()){
        const int top=client.top+pad,across=std::max(0,static_cast<int>(width(client))-2*pad);
        const auto notice=widgetNotice(widget.name,widget.message,across,
            std::max(0,static_cast<int>(height(client))-2*pad-p(24)),
            [&](std::wstring_view text){return ui::textWidth(text,smallFont);},
            [&](std::wstring_view text){return static_cast<int>(ui::textSize(text,font,std::max(1,across)).cy);});
        ui::label(dc,notice.title,{pad,top,client.right-pad,top+p(18)},smallFont,notice.body.empty()?c.text:c.quiet,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        if(!notice.body.empty())ui::label(dc,notice.body,{pad,top+p(24),client.right-pad,client.bottom-pad},font,c.text,
            DT_WORDBREAK|DT_END_ELLIPSIS);
        marks();
        return;
    }
    drawViewLayout(dc,widget.layout,{pad,pad},widget.pressed,widget.hover);
    marks();
}

void App::drawViewLayout(HDC dc,const ViewLayout& layout,POINT origin,std::wstring_view pressed,std::wstring_view hover) {
    const auto c=palette();
    const auto sizes=viewMetrics();
    for(const auto& part:layout.parts){
        const auto& node=*part.node;
        RECT box=part.box;
        OffsetRect(&box,origin.x,origin.y);
        ViewPartState state;
        state.corner=appearanceEdit.cardCorner?cardCorner():ui::innerRadius(ui::widgetRadius,widgetPadding); // Both curves have one centre.
        state.pressed=!node.id.empty()&&node.id==pressed;
        state.hover=!node.id.empty()&&node.id==hover&&!node.disabled;
        if(node.type==ViewType::slider){
            drawViewPart(dc,node,{box.left,box.top,box.right,box.top+sizes.caption},{});
            const RECT area{box.left,box.top+sizes.caption,box.right,box.bottom};
            const auto share=static_cast<int>(std::lround(100.0*viewSliderPosition(node)/
                std::max(1,viewSliderCount(node))));
            ui::progress(dc,sliderLine(area,p(10),p(5)),share,c,!node.disabled);
        }else if(node.type==ViewType::list){
            int top=box.top;
            if(!node.text.empty()){
                drawViewPart(dc,node,{box.left,top,box.right,top+sizes.caption},{});
                top+=sizes.caption;
            }
            // A widget does not scroll: the rows that fit are the first ones.
            for(size_t i=0;i<node.entries.size()&&i<static_cast<size_t>(sizes.listRows);++i){
                const RECT row{box.left,top,box.right,top+sizes.listRow};
                drawViewRow(dc,node,i,row,c.base,node.entries[i].id==node.selected,false);
                top+=sizes.listRow;
            }
            // Only a preview keeps a line for the rows left out (ViewMetrics::listMore).
            const int left=static_cast<int>(node.entries.size())-sizes.listRows;
            if(left>0&&box.bottom>top)
                ui::label(dc,L"ほか "+std::to_wstring(left)+L" 行",{box.left,top,box.right,box.bottom},smallFont,
                    c.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }else drawViewPart(dc,node,box,state);
    }
}

LRESULT App::deskWidgetMessage(DeskWidget& widget,HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(widget.builtIn()&&msg==WM_PAINT){ // Asked for as of the others, when another one is selected.
        ValidateRect(hwnd,nullptr);
        paintBuiltInStandIn(widget);
        return 0;
    }
    const int pad=p(widgetPadding);
    const POINT at{GET_X_LPARAM(l)-pad,GET_Y_LPARAM(l)-pad};
    const auto part=[&](const std::wstring& id)->const ViewPlacement*{
        for(const auto& placement:widget.layout.parts)if(!id.empty()&&placement.node->id==id)return &placement;
        return nullptr;
    };
    // Last in whatever calls it: a refused input puts the view back, so parts of the old one are gone.
    const auto send=[&](PluginPanelInput input){giveDeskWidget(widget,std::move(input));};
    // The layout hands out const parts; the widget owns the view they are in and records the user's input there.
    const auto slide=[&](const ViewPlacement& placement){
        auto& node=const_cast<ViewNode&>(*placement.node);
        const RECT track=sliderLine(placement.box,p(10),p(5));
        const double share=std::clamp((at.x-track.left)/static_cast<double>(std::max<LONG>(1,width(track))),0.0,1.0);
        const double value=viewSliderValue(node,static_cast<int>(std::lround(share*viewSliderCount(node))));
        if(value==node.value)return;
        node.value=value;
        InvalidateRect(hwnd,nullptr,FALSE);
        send({node.id,value});
    };
    // While arranging, the pointer moves and sizes the widget instead of using it.
    if(widgetUi.toolbar&&(msg==WM_SETCURSOR||msg==WM_CAPTURECHANGED||(msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)))
        return arrangeDeskWidget(widget,hwnd,msg,w,l);
    if(widget.hidden&&msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)deskWidgetSeen(widget); // Before it is handled.
    // Behind the privacy shield nothing of the view is pointed at, pressed or given to the plugin. The stack it may
    // be in is turned as ever.
    const bool shielded=deskWidgetShielded(widget);
    switch(msg){
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_ERASEBKGND:return 1;
    case WM_CLOSE:return 0;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){paintDeskWidget(widget,out,client);});
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&track);
        if(!widget.over){
            widget.over=true;
            if(widget.stack.count>1)InvalidateRect(hwnd,nullptr,FALSE); // The marks come.
        }
        if(shielded)return 0;
        if(const auto* dragged=part(widget.pressed);dragged&&dragged->node->type==ViewType::slider){
            slide(*dragged);
            return 0;
        }
        const auto* under=viewHit(widget.layout,at);
        const auto hover=under?under->node->id:std::wstring{};
        if(hover!=widget.hover){widget.hover=hover;InvalidateRect(hwnd,nullptr,FALSE);}
        return 0;
    }
    case WM_MOUSELEAVE:
        if(!widget.hover.empty()||widget.stack.count>1){widget.hover.clear();InvalidateRect(hwnd,nullptr,FALSE);}
        widget.over=false;
        return 0;
    case WM_MOUSEWHEEL:
        if(widget.stack.count<2)break;
        turnStackWheel(hwnd,GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    case WM_TIMER:
        if(w!=stackMarkTimer)break;
        KillTimer(hwnd,stackMarkTimer);
        if(widgetUi.stackCycled==widget.stackId)widgetUi.stackCycled.clear();
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    case WM_LBUTTONDOWN:{
        if(widget.stack.count>1){
            RECT client{};GetClientRect(hwnd,&client);
            if(const auto dot=stackDotAt(client,widget.stack.count,deskScale(widget.dpi),{GET_X_LPARAM(l),GET_Y_LPARAM(l)})){
                PostMessageW(hwnd,stackStepLater,0,*dot-widget.stack.index);
                return 0;
            }
        }
        const auto* under=shielded?nullptr:viewHit(widget.layout,at);
        if(!under&&!widgetUi.field.window)return 0;
        SetCapture(hwnd); // Beside the parts, too: an open field closes once it is lost.
        if(!under)return 0;
        widget.pressed=under->node->id;
        if(under->node->type==ViewType::slider)slide(*under);
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    case WM_LBUTTONUP:{
        const auto pressed=std::exchange(widget.pressed,{});
        if(GetCapture()==hwnd)ReleaseCapture(); // Asks an open field to close, before another one is asked to open.
        const auto* under=shielded?nullptr:viewHit(widget.layout,at);
        if(under&&!pressed.empty()&&under->node->id==pressed){
            auto& node=const_cast<ViewNode&>(*under->node);
            if(node.type==ViewType::button)send({node.id});
            else if(node.type==ViewType::field){widget.wanted=node.id;PostMessageW(hwnd,openWidgetFieldLater,0,0);}
            else if(node.type==ViewType::toggle){ node.on=!node.on; send({node.id,{},node.on}); }
            else if(node.type==ViewType::list){
                const auto sizes=viewMetrics();
                const int top=under->box.top+(node.text.empty()?0:sizes.caption);
                const int row=at.y<top?-1:(at.y-top)/std::max(1,sizes.listRow);
                if(row>=0&&row<static_cast<int>(node.entries.size())&&row<sizes.listRows){
                    node.selected=node.entries[static_cast<size_t>(row)].id;
                    send({node.id,{},{},node.selected});
                }
            }
        }
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED:
        // A widget does not become active, which would close the field. Not before the press is over: closing changes
        // the active window, and that would take the capture away. Posted, so that the press is handled first.
        if(widgetUi.field.window)PostMessageW(widgetUi.field.window,WM_CLOSE,0,0);
        if(!widget.pressed.empty()){widget.pressed.clear();InvalidateRect(hwnd,nullptr,FALSE);}
        return 0;
    case openWidgetFieldLater:{
        const auto* node=viewPart(widget.view,std::exchange(widget.wanted,{}));
        if(node&&node->type==ViewType::field&&!node->disabled&&!widgetUi.toolbar&&!full&&!shielded)openWidgetField(widget,*node);
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
