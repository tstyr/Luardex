#include "app/app.h"

namespace dx {
namespace {
constexpr wchar_t viewClass[]=L"DesktopExtension.PluginView";
constexpr wchar_t viewProp[]=L"DesktopExtension.ViewPane";
constexpr int viewControlBase=1000;
constexpr UINT_PTR typingTimer=1; // Of a pane, while a live field of it is typed in.

std::wstring viewNumber(const ViewNode& node) {
    wchar_t number[32]{};
    swprintf_s(number,L"%.10g",node.value);
    return node.text.empty()?std::wstring(number):std::wstring(number)+L" "+node.text;
}
std::wstring viewPercent(double share) { return std::to_wstring(static_cast<int>(std::lround(share*100)))+L"%"; }
std::wstring viewSliderText(const ViewNode& node) {
    wchar_t number[32]{};
    swprintf_s(number,L"%.10g",viewSliderValue(node,viewSliderPosition(node)));
    return number;
}

// What a screen reader is given for a part.
std::wstring viewText(const ViewNode& node) {
    switch(node.type){
    case ViewType::number: return viewNumber(node);
    case ViewType::progress: return (node.text.empty()?std::wstring(L"進捗"):node.text)+L" "+viewPercent(node.value);
    case ViewType::toggle: return node.text+(node.on?L" オン":L" オフ");
    case ViewType::separator: case ViewType::spacer: return {};
    case ViewType::chart: return (node.text.empty()?std::wstring(L"グラフ"):node.text)+L" "+viewPercent(node.points.back());
    case ViewType::grid: {
        std::wstring cells;
        for(const auto& cell:node.cells)if(!cell.text.empty())cells+=(cells.empty()?L"":L" ")+cell.text;
        return cells;
    }
    // An icon or an image is named by its label; one without is decoration.
    default: return node.text;
    }
}
bool hasControl(ViewType type) {
    return !viewContainer(type)&&type!=ViewType::separator&&type!=ViewType::spacer;
}
// The pane paints the caption of these above their control, and all of a field but its line of text.
bool captioned(const ViewNode& node) {
    return node.type==ViewType::slider||node.type==ViewType::field||(node.type==ViewType::list&&!node.text.empty());
}
// Their window text is not their name.
bool namedApart(ViewType type) { return type==ViewType::slider||type==ViewType::list||type==ViewType::field; }
bool sameRows(const std::vector<ViewEntry>& a,const std::vector<ViewEntry>& b) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const ViewEntry& x,const ViewEntry& y){
        return x.id==y.id&&x.title==y.title&&x.detail==y.detail&&x.glyph==y.glyph;
    });
}
// A list box keeps the wheel even when all its rows are in sight, which would stop a scrolled view under the pointer.
LRESULT CALLBACK viewListWheel(HWND list,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR) {
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(list,viewListWheel,key);
    if(msg==WM_MOUSEWHEEL&&(GetWindowLongPtrW(GetParent(list),GWL_STYLE)&WS_VSCROLL)){
        RECT area{};
        GetClientRect(list,&area);
        if(SendMessageW(list,LB_GETCOUNT,0,0)*SendMessageW(list,LB_GETITEMHEIGHT,0,0)<=area.bottom)
            return SendMessageW(GetParent(list),msg,w,l);
    }
    return DefSubclassProc(list,msg,w,l);
}
// The layout hands out const parts; the pane owns the tree they are in and records the user's input there.
ViewNode& editable(const PluginViewPane& pane,size_t part) {
    return const_cast<ViewNode&>(*pane.layout.parts[part].node);
}
}

ViewMetrics App::viewMetrics() const {
    ViewMetrics sizes;
    sizes.dpi=static_cast<int>(scaledDpi(dpi,cfg.uiScale));
    sizes.gap=p(8);sizes.cardPadding=p(12);sizes.control=p(34);sizes.slider=p(30);
    sizes.progress=p(6);sizes.separator=std::max(1,p(1));sizes.listRow=p(36);sizes.cell=p(26);
    sizes.caption=static_cast<int>(ui::textSize(L"あ",smallFont).cy)+p(2);
    sizes.measure=[this](const ViewNode& node,int width){
        const auto text=[&](std::wstring_view value,HFONT face,int extra){
            SIZE size=ui::textSize(value,face);
            const int room=std::max(1,width-extra);
            if(size.cx>room)size=ui::textSize(value,face,room);
            return SIZE{size.cx+extra,size.cy};
        };
        switch(node.type){
        case ViewType::text:
            return text(node.text,node.style==ViewStyle::title?heading:node.style==ViewStyle::strong?bold:font,0);
        case ViewType::label: return text(node.text,smallFont,0);
        case ViewType::number: { const auto size=ui::textSize(viewNumber(node),bold); return size; }
        case ViewType::icon: return SIZE{p(22),p(22)};
        case ViewType::badge: {
            const auto size=ui::textSize(node.text,smallFont);
            return SIZE{size.cx+p(16),size.cy+p(4)};
        }
        case ViewType::button:
            return SIZE{ui::textSize(node.text,font).cx+p(28)+(node.glyph?p(24):0),p(34)};
        default: return SIZE{ui::textSize(node.text,font).cx+p(60),p(34)};
        }
    };
    return sizes;
}

namespace {
COLORREF toneColor(ViewTone tone,const ui::Theme& c,bool light) {
    return tone==ViewTone::accent?c.accent:tone==ViewTone::warning?(light?RGB(138,83,0):RGB(236,202,151)):
        tone==ViewTone::danger?(light?RGB(168,38,38):RGB(245,170,170)):c.text;
}
}

void App::drawViewGrid(HDC dc,const ViewNode& node,RECT area) const {
    const auto c=palette();
    // The box holds whole rows: the usual ones, or as tall as the plugin asked for.
    const int rows=static_cast<int>((node.cells.size()+node.columns-1)/node.columns);
    if(!rows)return;
    const int high=static_cast<int>(height(area))/rows,wide=static_cast<int>(width(area));
    const int disc=std::min(high,viewMetrics().cell)-p(2); // Today's disc keeps its size in a taller row.
    for(size_t i=0;i<node.cells.size();++i){
        const auto& cell=node.cells[i];
        if(cell.text.empty())continue;
        const int column=static_cast<int>(i)%node.columns,top=area.top+static_cast<int>(i)/node.columns*high;
        const RECT box{area.left+MulDiv(wide,column,node.columns),top,area.left+MulDiv(wide,column+1,node.columns),top+high};
        const HFONT face=cell.strong?bold:font;
        COLORREF ink=highContrast()?c.text:toneColor(cell.tone,c,lightTheme());
        if(cell.tone==ViewTone::accent){
            // A disc, or a pill where the text is wider.
            const int room=static_cast<int>(width(box)),side=std::min(disc,room);
            const int across=std::clamp(static_cast<int>(ui::textWidth(cell.text,face))+p(10),side,std::max(side,room));
            const int left=box.left+(room-across)/2,above=box.top+(high-side)/2;
            ui::card(dc,{left,above,left+across,above+side},side/2,c.accent,highContrast()?c.line:CLR_INVALID);
            ink=ui::contrast(c.base,c.accent)>=ui::contrast(c.text,c.accent)?c.base:c.text;
        }
        ui::label(dc,cell.text,box,face,ink,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
    }
}

void App::drawViewChart(HDC dc,const ViewNode& node,RECT area) const {
    const auto c=palette();
    if(!node.text.empty()){
        const RECT caption{area.left,area.top,area.right,area.top+viewMetrics().caption};
        const UINT line=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
        ui::label(dc,node.text,caption,smallFont,c.quiet,line);
        ui::label(dc,viewPercent(node.points.back()),caption,smallFont,c.quiet,line|DT_RIGHT);
        area.top=caption.bottom;
    }
    if(width(area)<=p(4)||height(area)<=p(4))return;
    // Half the line stays inside at the highest and the lowest value.
    const float thick=static_cast<float>(p(2)),left=static_cast<float>(area.left)+thick/2,
        across=static_cast<float>(width(area))-thick,top=static_cast<float>(area.top)+thick/2,
        down=static_cast<float>(height(area))-thick;
    std::vector<Gdiplus::PointF> line;
    line.reserve(node.points.size()+2);
    for(size_t i=0;i<node.points.size();++i)
        line.emplace_back(left+across*static_cast<float>(i)/static_cast<float>(node.points.size()-1),
            top+down*static_cast<float>(1-node.points[i]));
    const COLORREF color=highContrast()?c.text:node.color.value_or(c.accent);
    const auto shade=[&](BYTE alpha){return Gdiplus::Color(alpha,GetRValue(color),GetGValue(color),GetBValue(color));};
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    if(highContrast())ui::card(dc,area,0,CLR_INVALID,c.line);
    else{
        auto under=line;
        under.emplace_back(line.back().X,static_cast<float>(area.bottom));
        under.emplace_back(line.front().X,static_cast<float>(area.bottom));
        const Gdiplus::SolidBrush fill(shade(46));
        graphics.FillPolygon(&fill,under.data(),static_cast<int>(under.size()));
    }
    Gdiplus::Pen pen(shade(255),thick);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    graphics.DrawLines(&pen,line.data(),static_cast<int>(line.size()));
}

void App::drawViewArtwork(HDC dc,RECT r) {
    const int side=static_cast<int>(width(r));
    if(!art||side<=0||!RectVisible(dc,&r))return;
    auto found=std::find_if(viewArt.begin(),viewArt.end(),[&](const ViewArtwork& each){return each.side==side;});
    if(found==viewArt.end()){
        auto image=std::make_unique<Gdiplus::Bitmap>(side,side,PixelFormat32bppPARGB);
        const int wide=static_cast<int>(art->GetWidth()),high=static_cast<int>(art->GetHeight()),square=std::min(wide,high);
        Gdiplus::Graphics graphics(image.get());
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        Gdiplus::ImageAttributes attributes;
        attributes.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        if(!square||graphics.DrawImage(art.get(),Gdiplus::Rect(0,0,side,side),(wide-square)/2,(high-square)/2,square,square,
            Gdiplus::UnitPixel,&attributes)!=Gdiplus::Ok){drawArtwork(dc,r);return;}
        constexpr size_t kept=4;
        if(viewArt.size()>=kept)viewArt.erase(viewArt.begin());
        viewArt.push_back({side,std::move(image)});
    }else std::rotate(found,found+1,viewArt.end());
    drawArtwork(dc,r,*viewArt.back().image);
}

void App::trimViewArtwork() {
    if(viewArt.empty())return;
    const auto shows=[](const ViewLayout& layout){
        return std::any_of(layout.parts.begin(),layout.parts.end(),
            [](const ViewPlacement& part){return part.node->type==ViewType::image;});
    };
    for(const auto* pane:{&pluginPane,&debugViewPane})if(pane->window&&shows(pane->layout))return;
    for(const auto& widget:deskWidgets)
        if(widget->window&&IsWindowVisible(widget->window)&&shows(widget->layout))return;
    viewArt.clear();
}

void App::viewArtworkChanged() {
    viewArt.clear();
    for(const auto* pane:{&pluginPane,&debugViewPane})
        for(size_t i=0;pane->window&&i<pane->controls.size();++i)
            if(pane->controls[i]&&pane->layout.parts[i].node->type==ViewType::image)
                InvalidateRect(pane->controls[i],nullptr,FALSE);
    // All of a widget: where its parts are in pixels depends on the display it is on.
    for(const auto& widget:deskWidgets)
        if(widget->window&&std::any_of(widget->layout.parts.begin(),widget->layout.parts.end(),
            [](const ViewPlacement& part){return part.node->type==ViewType::image;}))
            InvalidateRect(widget->window,nullptr,FALSE);
}

void App::drawViewPart(HDC dc,const ViewNode& node,RECT r,const ViewPartState& state) {
    const auto c=palette();
    const bool light=lightTheme(),enabled=!node.disabled;
    const COLORREF ink=enabled?c.text:c.quiet;
    const COLORREF chosenColor=!highContrast()&&node.color?*node.color:ink;
    const UINT line=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
    const auto focusRing=[&](RECT box,int radius){if(state.focused)ui::card(dc,box,radius,CLR_INVALID,c.focus);};
    const auto glyph=[&](wchar_t code,RECT box,COLORREF color){
        const wchar_t text[]{code,0};
        ui::label(dc,text,box,pluginIconFont,color,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
    };
    switch(node.type){
    case ViewType::card:
        ui::card(dc,r,p(cardCorner()),c.card,highContrast()?c.line:CLR_INVALID);break;
    case ViewType::group:
        if(!node.text.empty())
            ui::label(dc,node.text,{r.left,r.top,r.right,r.top+p(18)},smallFont,c.quiet,line);
        break;
    case ViewType::separator:
        ui::fill(dc,r,c.line);break;
    case ViewType::text:
        ui::label(dc,node.text,r,node.style==ViewStyle::title?heading:node.style==ViewStyle::strong?bold:font,
            chosenColor,DT_WORDBREAK|DT_END_ELLIPSIS);
        break;
    case ViewType::label:
        ui::label(dc,node.text,r,smallFont,c.quiet,DT_WORDBREAK|DT_END_ELLIPSIS);break;
    case ViewType::number:
        ui::label(dc,viewNumber(node),r,bold,chosenColor,line);break;
    case ViewType::icon:
        glyph(node.glyph,r,chosenColor);break;
    case ViewType::badge: {
        const COLORREF tone=toneColor(node.tone,c,light);
        const int radius=static_cast<int>(height(r))/2;
        if(highContrast())ui::card(dc,r,radius,c.card,c.line);
        else ui::card(dc,r,radius,node.tone==ViewTone::neutral?c.raised:ui::mix(c.card,tone,.18));
        ui::label(dc,node.text,r,smallFont,highContrast()?c.text:tone,line|DT_CENTER);
        break;
    }
    case ViewType::progress: {
        RECT track=r;
        if(!node.text.empty()){
            const RECT caption{r.left,r.top,r.right,r.bottom-p(6)};
            ui::label(dc,node.text,caption,smallFont,c.quiet,line);
            ui::label(dc,viewPercent(node.value),caption,smallFont,c.quiet,line|DT_RIGHT);
            track.top=r.bottom-p(6);
        }
        ui::progress(dc,track,static_cast<int>(std::lround(node.value*100)),c,false);
        if(highContrast())ui::card(dc,track,static_cast<int>(height(track))/2,CLR_INVALID,c.line);
        break;
    }
    case ViewType::button: {
        const COLORREF face=state.pressed||state.hover?c.hover:c.raised;
        ui::card(dc,r,p(ui::rowRadius),enabled?face:ui::mix(c.base,c.raised,.5),highContrast()?c.line:CLR_INVALID);
        RECT text=r;
        InflateRect(&text,-p(10),0);
        if(node.glyph){
            const int wide=p(24);
            const int used=std::min<int>(static_cast<int>(width(text)),ui::textSize(node.text,font).cx+wide);
            const int left=text.left+(static_cast<int>(width(text))-used)/2;
            glyph(node.glyph,{left,r.top,left+p(18),r.bottom},ink);
            ui::label(dc,node.text,{left+wide,r.top,text.right,r.bottom},font,ink,line);
        }else ui::label(dc,node.text,text,font,ink,line|DT_CENTER);
        focusRing(r,p(10));
        break;
    }
    case ViewType::toggle: {
        if(state.pressed||state.hover)ui::card(dc,r,p(8),c.raised);
        const int y=r.top+(static_cast<int>(height(r))-p(21))/2,x=r.right-p(44);
        ui::label(dc,node.text,{r.left+p(4),r.top,x-p(8),r.bottom},font,ink,line);
        const auto onKnob=light?c.card:c.base;
        ui::card(dc,{x,y,x+p(38),y+p(21)},p(11),node.on?(enabled?c.accent:c.quiet):c.track,
            highContrast()?c.line:CLR_INVALID);
        const int knob=x+(node.on?p(19):p(3));
        ui::card(dc,symbolAt(knob,y+p(3),p(15)),p(8),node.on?onKnob:c.card);
        focusRing(r,p(8));
        break;
    }
    case ViewType::slider: {
        // The caption above the track; the track itself belongs to the slider.
        ui::label(dc,node.text,r,smallFont,c.quiet,line);
        if(node.valueShown)ui::label(dc,viewSliderText(node),r,smallFont,ink,line|DT_RIGHT);
        break;
    }
    case ViewType::list: // The label above the rows; the rows belong to the list box.
        ui::label(dc,node.text,r,smallFont,c.quiet,line);break;
    case ViewType::image: {
        if(art){drawViewArtwork(dc,r);break;}
        const int side=static_cast<int>(width(r)),mark=side*2/5;
        ui::card(dc,r,std::max(1,MulDiv(side,23,200)),c.raised,highContrast()?c.line:CLR_INVALID); // Rounded as the art is.
        ui::icon(dc,Glyph::music,symbolAt(r.left+(side-mark)/2,r.top+(side-mark)/2,mark),c.accent);
        break;
    }
    case ViewType::field: {
        RECT face=r;
        face.top+=viewMetrics().caption;
        ui::label(dc,node.text,{r.left,r.top,r.right,face.top},smallFont,c.quiet,line);
        drawFieldFace(dc,face,enabled,state.focused||(state.hover&&enabled));
        const RECT text=fieldLine(face);
        if(!node.typed.empty())ui::label(dc,node.typed,text,font,ink,line);
        else if(!node.hint.empty())drawFieldHint(dc,node.hint,text,ink,fieldFace(enabled));
        break;
    }
    case ViewType::grid: drawViewGrid(dc,node,r);break;
    case ViewType::chart: drawViewChart(dc,node,r);break;
    case ViewType::column: case ViewType::row: case ViewType::spacer: break;
    }
}

void App::drawViewRow(HDC dc,const ViewNode& node,size_t index,RECT area,COLORREF back,bool chosen,
    bool focused) const {
    if(index>=node.entries.size())return;
    const auto c=palette();
    const auto& entry=node.entries[index];
    RECT row=area;InflateRect(&row,-p(2),-p(2));
    if(chosen||focused)ui::card(dc,row,p(8),chosen?ui::mix(back,c.accent,.18):CLR_INVALID,
        focused?c.focus:highContrast()&&chosen?c.line:CLR_INVALID);
    int left=row.left+p(10);
    if(entry.glyph){
        const wchar_t text[]{entry.glyph,0};
        ui::label(dc,text,{left,row.top,left+p(20),row.bottom},pluginIconFont,c.text,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
        left+=p(28);
    }
    const COLORREF ink=node.disabled?c.quiet:c.text;
    const UINT line=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
    int right=row.right-p(10);
    if(!entry.detail.empty()){
        const int wide=std::min<int>(ui::textSize(entry.detail,smallFont).cx,(right-left)/2);
        ui::label(dc,entry.detail,{right-wide,row.top,right,row.bottom},smallFont,c.quiet,line);
        right-=wide+p(10);
    }
    ui::label(dc,entry.title,{left,row.top,right,row.bottom},font,ink,line);
}

// On the glass panel the color key stands for the material behind it.
COLORREF App::viewBackground(HWND pane) const {
    return GetParent(pane)==dropdown&&dropdownGlass?paintKey:palette().base;
}

bool App::createViewPane(PluginViewPane& pane,HWND parent,const RECT& area) {
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};type.hInstance=instance();type.lpszClassName=viewClass;type.lpfnWndProc=viewPaneProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"Plugin view class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return false;}
        classReady=true;
    }
    pane.window=CreateWindowExW(WS_EX_CONTROLPARENT,viewClass,L"プラグインの画面",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,
        area.left,area.top,static_cast<int>(width(area)),static_cast<int>(height(area)),parent,nullptr,instance(),this);
    if(!pane.window){log(L"Plugin view could not be created");return false;}
    SetPropW(pane.window,viewProp,&pane);
    // On glass, the pointer over a keyed pixel reaches the backing window, which looks for the control here.
    SetPropW(pane.window,inputContainer,reinterpret_cast<HANDLE>(1));
    SetPropW(pane.window,ui::surfaceWheelControl,reinterpret_cast<HANDLE>(1));
    if(!lightTheme())SetWindowTheme(pane.window,L"DarkMode_Explorer",nullptr);
    return true;
}

namespace {
// Scrolls a long list only as far as the chosen row needs, keeping the place the user scrolled to.
void fillList(HWND list,const ViewNode& node,int top) {
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    int chosen=-1;
    for(size_t i=0;i<node.entries.size();++i){
        const auto& entry=node.entries[i];
        const auto text=entry.detail.empty()?entry.title:entry.title+L"、"+entry.detail;
        SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
        if(entry.id==node.selected)chosen=static_cast<int>(i);
    }
    SendMessageW(list,LB_SETTOPINDEX,static_cast<WPARAM>(top),0);
    SendMessageW(list,LB_SETCURSEL,static_cast<WPARAM>(chosen),0);
    SendMessageW(list,WM_SETREDRAW,TRUE,0);
    InvalidateRect(list,nullptr,TRUE);
}
}

std::wstring App::typedField(const PluginViewPane& pane) {
    const HWND focus=GetFocus();
    for(size_t i=0;focus&&i<pane.controls.size();++i)
        if(pane.controls[i]==focus&&pane.layout.parts[i].node->type==ViewType::field)return pane.layout.parts[i].node->id;
    return {};
}

void App::showView(PluginViewPane& pane,ViewNode root) {
    if(!pane.window)return;
    refreshView(pane.root,root,pane.drafts,typedField(pane));
    fillView(pane,std::move(root));
}
bool App::updateView(PluginViewPane& pane,ViewNode root) {
    if(!pane.window||!refreshView(pane.root,root,pane.drafts,typedField(pane)))return false;
    fillView(pane,std::move(root));
    return true;
}

void App::fillView(PluginViewPane& pane,ViewNode root) {
    // Controls are kept by their part's type and id, so that a part added or removed elsewhere in the view
    // does not take the focus, a drag or a list's scroll position with it.
    struct Previous { ViewType type; std::wstring id,selected; HWND control; std::vector<ViewEntry> entries; double value; };
    std::vector<Previous> previous;
    for(size_t i=0;i<pane.controls.size();++i)
        if(pane.controls[i]){
            const auto& node=*pane.layout.parts[i].node;
            previous.push_back({node.type,node.id,node.selected,pane.controls[i],node.entries,node.value});
        }
    const HWND focus=GetFocus(),capture=GetCapture();
    const bool focusInside=focus&&GetParent(focus)==pane.window;
    pane.layout={};
    pane.controls.clear();
    pane.root=std::move(root);
    const auto sizes=viewMetrics();
    pane.layout=layoutPluginView(pane.root,1,sizes); // For the parts; layoutViewPane() gives them places.
    pane.controls.assign(pane.layout.parts.size(),nullptr);
    struct Fill { size_t part; int top; };
    std::vector<Fill> lists;
    for(size_t i=0;i<pane.layout.parts.size();++i){
        auto& node=editable(pane,i);
        if(!hasControl(node.type))continue;
        const auto found=std::find_if(previous.begin(),previous.end(),[&](const Previous& old){
            return old.control&&old.type==node.type&&old.id==node.id;
        });
        const bool made=found==previous.end();
        auto& control=pane.controls[i];
        const int id=viewControlBase+static_cast<int>(i);
        if(!made){
            control=std::exchange(found->control,nullptr);
            SetWindowLongPtrW(control,GWLP_ID,id);
            // A slider being dragged keeps the user's value: the plugin has not seen the latest one yet.
            if(node.type==ViewType::slider&&control==capture)node.value=std::clamp(found->value,node.minimum,node.maximum);
        }
        const auto text=viewText(node);
        if(made){
            if(node.type==ViewType::button||node.type==ViewType::toggle)control=button(pane.window,text.c_str(),id,0,0,1,1);
            else if(node.type==ViewType::slider){
                control=child(pane.window,TRACKBAR_CLASSW,text.c_str(),id,0,0,1,1,WS_TABSTOP|TBS_NOTICKS);
                if(control)SetWindowSubclass(control,viewSliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
            }else if(node.type==ViewType::list){
                control=child(pane.window,L"LISTBOX",text.c_str(),id,0,0,1,1,
                    WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
                if(control){
                    SendMessageW(control,LB_SETITEMHEIGHT,0,sizes.listRow);
                    SetWindowSubclass(control,viewListWheel,0,0);
                }
                if(control&&!lightTheme())SetWindowTheme(control,L"DarkMode_Explorer",nullptr);
            }else if(node.type==ViewType::field)control=createField(pane.window,node,id);
            else control=child(pane.window,L"STATIC",text.c_str(),id,0,0,1,1,SS_OWNERDRAW);
        }
        if(!control)continue;
        if(node.type==ViewType::field){
            if(!made){
                updateField(control,node,editFont);
                showTyped(control,node.typed,pane.filling);
            }
            EnableWindow(control,node.disabled?FALSE:TRUE);
            continue;
        }
        SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        if(!made)SetWindowTextW(control,text.c_str());
        if(namedApart(node.type))nameControl(control,node.text);
        if(node.type==ViewType::slider){
            SendMessageW(control,TBM_SETRANGE,FALSE,MAKELPARAM(0,viewSliderCount(node)));
            if(control!=capture)SendMessageW(control,TBM_SETPOS,TRUE,viewSliderPosition(node));
        }else if(node.type==ViewType::list){
            if(made)lists.push_back({i,0});
            else if(found->selected!=node.selected||!sameRows(found->entries,node.entries))
                lists.push_back({i,static_cast<int>(SendMessageW(control,LB_GETTOPINDEX,0,0))});
        }
        if(viewInteractive(node.type))EnableWindow(control,node.disabled?FALSE:TRUE);
    }
    for(const auto& old:previous)if(old.control){
        if(namedApart(old.type))nameControl(old.control,{});
        DestroyWindow(old.control);
    }
    layoutViewPane(pane);
    // Only now that each list has its size can it tell which rows are in sight.
    for(const auto& fill:lists)fillList(pane.controls[fill.part],*pane.layout.parts[fill.part].node,fill.top);
    // A focused part that is gone or disabled would leave the keyboard with nowhere to go.
    if(focusInside&&(!IsWindow(focus)||!IsWindowEnabled(focus)))SetFocus(pane.window);
    trimViewArtwork();
}

void App::sendViewEvent(PluginViewPane& pane,ViewEvent event) {
    KillTimer(pane.window,typingTimer);
    for(const auto& each:pane.live.before(std::move(event)))
        if(const auto act=pane.act)act(each);
}

void App::beginFieldComposition(HWND edit) {
    if(edit==widgetField.edit)widgetField.live.composes();
    else if(std::find(pluginPane.controls.begin(),pluginPane.controls.end(),edit)!=pluginPane.controls.end())
        pluginPane.live.composes();
}

std::optional<ViewEvent> App::leaveViewTyping(PluginViewPane& pane) {
    if(!pane.window||pane.live.field().empty())return std::nullopt;
    KillTimer(pane.window,typingTimer);
    // Of the field itself: the keyboard may have gone elsewhere by now.
    bool composing=false;
    for(size_t i=0;i<pane.controls.size()&&i<pane.layout.parts.size();++i)
        if(pane.controls[i]&&pane.layout.parts[i].node->id==pane.live.field())
            composing=composingLauncherText(pane.controls[i]);
    return pane.live.leave(composing);
}

void App::layoutViewPane(PluginViewPane& pane) {
    // Showing or hiding the scroll bar resizes the pane, which would ask for this layout again.
    if(!pane.window||pane.arranging)return;
    pane.arranging=true;
    const int margin=p(16);
    const auto sizes=viewMetrics();
    RECT outer{};
    GetWindowRect(pane.window,&outer);
    const int whole=static_cast<int>(width(outer)),viewport=static_cast<int>(height(outer));
    const auto arrange=[&](int room){
        pane.layout=layoutPluginView(pane.root,std::max(0,room-2*margin),sizes);
        return pane.layout.height+2*margin;
    };
    int content=arrange(whole);
    // With a scroll bar the view is narrower and may need more height.
    const bool scrolls=content>viewport;
    if(scrolls)content=arrange(whole-GetSystemMetricsForDpi(SM_CXVSCROLL,GetDpiForWindow(pane.window)));
    pane.scroll=std::clamp(pane.scroll,0,std::max(0,content-viewport));
    SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,content-1,static_cast<UINT>(viewport),pane.scroll};
    SetScrollInfo(pane.window,SB_VERT,&info,TRUE);
    ShowScrollBar(pane.window,SB_VERT,scrolls);
    HWND after=HWND_TOP;
    for(size_t i=0;i<pane.controls.size()&&i<pane.layout.parts.size();++i){
        const auto control=pane.controls[i];
        if(!control)continue;
        RECT box=pane.layout.parts[i].box;
        OffsetRect(&box,margin,margin-pane.scroll);
        const auto& node=*pane.layout.parts[i].node;
        if(captioned(node))box.top+=sizes.caption;
        if(node.type==ViewType::field)box=fieldLine(box);
        // The order of the windows is the order of Tab.
        SetWindowPos(control,after,box.left,box.top,static_cast<int>(width(box)),static_cast<int>(height(box)),
            SWP_NOACTIVATE);
        after=control;
        // What the part is drawn on: a card, or the pane itself.
        bool onCard=false;
        for(const auto& part:pane.layout.parts){
            RECT both{};
            if(part.node->type==ViewType::card&&IntersectRect(&both,&part.box,&pane.layout.parts[i].box)&&
                EqualRect(&both,&pane.layout.parts[i].box))onCard=true;
        }
        if(onCard)SetPropW(control,L"DesktopExtension.ViewCard",reinterpret_cast<HANDLE>(1));
        else RemovePropW(control,L"DesktopExtension.ViewCard");
        InvalidateRect(control,nullptr,FALSE);
    }
    InvalidateRect(pane.window,nullptr,FALSE);
    pane.arranging=false;
}

void App::scrollViewPane(PluginViewPane& pane,int to) {
    const int before=pane.scroll;
    SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE};
    GetScrollInfo(pane.window,SB_VERT,&info);
    pane.scroll=std::clamp(to,0,std::max(0,info.nMax+1-static_cast<int>(info.nPage)));
    if(pane.scroll!=before)layoutViewPane(pane);
}

// Scrolls so that a control given the focus by the keyboard can be seen.
void App::revealViewControl(PluginViewPane& pane,HWND control) {
    if(!pane.window||GetParent(control)!=pane.window)return;
    RECT box{},client{};
    GetWindowRect(control,&box);
    MapWindowPoints(nullptr,pane.window,reinterpret_cast<POINT*>(&box),2);
    GetClientRect(pane.window,&client);
    if(box.top<0)scrollViewPane(pane,pane.scroll+box.top-p(24));
    else if(box.bottom>client.bottom)scrollViewPane(pane,pane.scroll+box.bottom-client.bottom+p(8));
}

// The keys of a view, ahead of the dialog handling of the window that holds it.
bool App::viewPaneKey(PluginViewPane& pane,const MSG& msg) {
    if(!pane.window||msg.message!=WM_KEYDOWN||(msg.wParam!=VK_RETURN&&msg.wParam!=VK_ESCAPE)||
        GetParent(msg.hwnd)!=pane.window)return false;
    const int part=GetDlgCtrlID(msg.hwnd)-viewControlBase;
    if(part<0||part>=static_cast<int>(pane.layout.parts.size()))return false;
    const auto type=pane.layout.parts[static_cast<size_t>(part)].node->type;
    if(type==ViewType::field&&composingLauncherText(msg.hwnd)){ // Both belong to the input method now.
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        return true;
    }
    if(msg.wParam==VK_ESCAPE)return false;
    // IsDialogMessage would turn Enter into the window's default command instead; on a slider or a list it
    // does nothing.
    if((type==ViewType::button||type==ViewType::toggle)&&!(msg.lParam&(1LL<<30)))SendMessageW(msg.hwnd,BM_CLICK,0,0);
    if(type==ViewType::field&&!(msg.lParam&(1LL<<30))){
        auto& node=editable(pane,static_cast<size_t>(part));
        ViewEvent event{node.id};
        event.text=node.typed=fieldText(msg.hwnd);
        event.committed=true;
        pane.drafts.erase(node.id);
        SendMessageW(msg.hwnd,EM_SETSEL,0,-1); // What is typed next takes its place, also before the plugin answers.
        sendViewEvent(pane,std::move(event));
    }
    return true;
}

LRESULT CALLBACK App::viewPaneProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    auto* pane=static_cast<PluginViewPane*>(GetPropW(hwnd,viewProp));
    if(msg==WM_NCDESTROY){
        RemovePropW(hwnd,viewProp);
        RemovePropW(hwnd,inputContainer);
        RemovePropW(hwnd,ui::surfaceWheelControl);
        if(pane){
            pane->window=nullptr;pane->controls.clear();pane->layout={};pane->scroll=0;
            pane->drafts.clear();pane->live.drop();
            if(self)self->trimViewArtwork();
        }
    }
    return self&&pane?self->viewPaneMessage(*pane,hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}

std::optional<bool> App::viewToggleState(HWND control) {
    const auto* pane=static_cast<PluginViewPane*>(GetPropW(GetParent(control),viewProp));
    if(!pane)return std::nullopt;
    const auto at=std::find(pane->controls.begin(),pane->controls.end(),control);
    if(at==pane->controls.end())return std::nullopt;
    const auto& node=*pane->layout.parts[static_cast<size_t>(at-pane->controls.begin())].node;
    if(node.type!=ViewType::toggle)return std::nullopt;
    return node.on;
}

LRESULT CALLBACK App::viewSliderSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(msg==WM_GETOBJECT)if(const auto answer=answerSlider(hwnd,w,l))return *answer;
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,viewSliderSkin,key);
    if(msg==WM_ERASEBKGND)return 1;
    // In a view that scrolls, the wheel moves the view and not the value under the pointer.
    if(msg==WM_MOUSEWHEEL&&(GetWindowLongPtrW(GetParent(hwnd),GWL_STYLE)&WS_VSCROLL))
        return SendMessageW(GetParent(hwnd),msg,w,l);
    // The knob drawn here is wider than the trackbar's own thumb, as in the settings.
    if(app.sliderDragInput(hwnd,msg,l))return 0;
    if(msg==WM_PAINT){
        const auto* pane=static_cast<PluginViewPane*>(GetPropW(GetParent(hwnd),viewProp));
        const auto high=app.paletteFor(app.lightTheme(),true);
        std::optional<PaletteScope> shown;
        if(pane&&pane->contrast)shown.emplace(app,high,app.lightTheme(),true);
        const auto c=app.palette();
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);RECT area{};GetClientRect(hwnd,&area);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            ui::fill(out,area,GetPropW(hwnd,L"DesktopExtension.ViewCard")?c.card:app.viewBackground(GetParent(hwnd)));
            const auto top=SendMessageW(hwnd,TBM_GETRANGEMAX,0,0),at=SendMessageW(hwnd,TBM_GETPOS,0,0);
            const auto share=static_cast<int>(std::lround(100.0*at/std::max<LRESULT>(1,top)));
            ui::progress(out,sliderTrack(area,app.p(10),app.p(5)),share,c,IsWindowEnabled(hwnd)!=FALSE);
            if(GetFocus()==hwnd&&!(SendMessageW(hwnd,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS))
                ui::card(out,{1,1,area.right-1,area.bottom-1},app.p(8),CLR_INVALID,c.focus);
        });
        EndPaint(hwnd,&ps);return 0;
    }
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    // The trackbar invalidates the area of its own thumb, which differs from the one drawn here.
    if(msg==TBM_SETPOS||msg==TBM_SETRANGE||msg==WM_MOUSEWHEEL||msg==WM_KEYDOWN||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||
        msg==WM_ENABLE||msg==WM_UPDATEUISTATE)InvalidateRect(hwnd,nullptr,FALSE);
    return result;
}

LRESULT App::viewPaneMessage(PluginViewPane& pane,HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    const auto high=paletteFor(lightTheme(),true);
    std::optional<PaletteScope> shown;
    if(pane.contrast&&(msg==WM_PAINT||msg==WM_DRAWITEM||msg==WM_CTLCOLORLISTBOX||msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORSTATIC))
        shown.emplace(*this,high,lightTheme(),true);
    const auto partOf=[&](HWND control)->int{
        for(size_t i=0;i<pane.controls.size();++i)if(pane.controls[i]==control)return static_cast<int>(i);
        return -1;
    };
    const auto emit=[&](ViewEvent event){sendViewEvent(pane,std::move(event));}; // Last, as it may show a new view.
    switch(msg){
    case WM_GETOBJECT:return answerAutomation(hwnd,w,l).value_or(0);
    case WM_ERASEBKGND:return 1;
    case WM_DESTROY: // The controls still exist; they are destroyed after this.
        for(size_t i=0;i<pane.controls.size()&&i<pane.layout.parts.size();++i){
            if(pane.controls[i]&&namedApart(pane.layout.parts[i].node->type))nameControl(pane.controls[i],{});
        }
        return 0;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            ui::fill(out,client,viewBackground(hwnd));
            const int margin=p(16);
            for(size_t i=0;i<pane.layout.parts.size();++i){
                const auto& part=pane.layout.parts[i];
                const auto type=part.node->type;
                const bool caption=type==ViewType::slider||type==ViewType::list;
                if(type!=ViewType::card&&type!=ViewType::group&&type!=ViewType::separator&&type!=ViewType::field&&!caption)continue;
                RECT box=part.box;
                OffsetRect(&box,margin,margin-pane.scroll);
                if(type==ViewType::field){ // All but the text, which the control draws.
                    ViewNode frame=*part.node;
                    frame.typed.clear();frame.hint.clear();
                    ViewPartState state;
                    state.focused=pane.controls[i]&&GetFocus()==pane.controls[i];
                    drawViewPart(out,frame,box,state);
                    continue;
                }
                if(caption)box.bottom=box.top+viewMetrics().caption;
                drawViewPart(out,*part.node,box,{});
            }
        });
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_DRAWITEM:{
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        const int part=partOf(item.hwndItem);
        if(part<0)return TRUE;
        const auto& node=*pane.layout.parts[static_cast<size_t>(part)].node;
        const auto c=palette();
        const bool onCard=GetPropW(item.hwndItem,L"DesktopExtension.ViewCard")!=nullptr;
        const COLORREF back=onCard?c.card:viewBackground(hwnd);
        const bool focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT);
        if(node.type==ViewType::list){
            bufferedPaint(item.hDC,item.rcItem,[&](HDC out){
                ui::fill(out,item.rcItem,back);
                if(item.itemID!=static_cast<UINT>(-1))drawViewRow(out,node,static_cast<size_t>(item.itemID),item.rcItem,
                    back,(item.itemState&ODS_SELECTED)!=0,focused);
            });
            return TRUE;
        }
        ViewPartState state;
        state.pressed=(item.itemState&ODS_SELECTED)!=0;
        state.focused=focused;
        state.hover=item.CtlType==ODT_BUTTON&&GetPropW(item.hwndItem,buttonHover)!=nullptr;
        bufferedPaint(item.hDC,item.rcItem,[&](HDC out){
            ui::fill(out,item.rcItem,back);
            drawViewPart(out,node,item.rcItem,state);
        });
        return TRUE;
    }
    case WM_MEASUREITEM:{
        auto& measure=*reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        measure.itemHeight=static_cast<UINT>(p(36));return TRUE;
    }
    case WM_CTLCOLORLISTBOX:{
        const auto control=reinterpret_cast<HWND>(l);
        const bool onCard=GetPropW(control,L"DesktopExtension.ViewCard")!=nullptr;
        SetDCBrushColor(reinterpret_cast<HDC>(w),onCard?palette().card:viewBackground(hwnd));
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{ // The second is of a disabled field.
        const auto control=reinterpret_cast<HWND>(l);
        const int part=partOf(control);
        if(part<0||pane.layout.parts[static_cast<size_t>(part)].node->type!=ViewType::field)break;
        return fieldColors(reinterpret_cast<HDC>(w),control);
    }
    case WM_TIMER:{
        if(w!=typingTimer)break;
        // Asked again until the composition ends.
        if(!pane.live.field().empty()&&typedField(pane)==pane.live.field()&&composingLauncherText(GetFocus()))return 0;
        KillTimer(hwnd,typingTimer);
        if(auto text=pane.live.take())emit(std::move(*text));
        return 0;
    }
    case WM_LBUTTONDOWN:{ // Beside the text of a field.
        const POINT at{GET_X_LPARAM(l)-p(16),GET_Y_LPARAM(l)-p(16)+pane.scroll};
        const auto* under=viewHit(pane.layout,at);
        if(!under||under->node->type!=ViewType::field)break;
        const auto control=pane.controls[static_cast<size_t>(under-pane.layout.parts.data())];
        if(control)SetFocus(control);
        return 0;
    }
    case WM_COMMAND:{
        const int part=partOf(reinterpret_cast<HWND>(l));
        if(part<0)break;
        auto& node=editable(pane,static_cast<size_t>(part));
        if(node.type==ViewType::field&&(HIWORD(w)==EN_SETFOCUS||HIWORD(w)==EN_KILLFOCUS)){
            RECT box=pane.layout.parts[static_cast<size_t>(part)].box;
            OffsetRect(&box,p(16),p(16)-pane.scroll);
            InvalidateRect(hwnd,&box,FALSE);
            return 0;
        }
        if(node.disabled)return 0;
        if(node.type==ViewType::field&&HIWORD(w)==EN_CHANGE&&!pane.filling){
            fieldTyped(reinterpret_cast<HWND>(l));
            typeInField(node,pane.drafts,fieldText(reinterpret_cast<HWND>(l)));
            if(!node.live)return 0;
            SetTimer(hwnd,typingTimer,fieldPause,nullptr);
            if(const auto other=pane.live.typed(node.id,node.typed))
                if(const auto act=pane.act)act(*other); // Last, as above.
            return 0;
        }
        if((node.type==ViewType::button||node.type==ViewType::toggle)&&buttonPressed(HIWORD(w))){
            ViewEvent event{node.id};
            if(node.type==ViewType::toggle){
                node.on=!node.on;
                event.on=node.on;
                SetWindowTextW(pane.controls[static_cast<size_t>(part)],viewText(node).c_str());
                InvalidateRect(pane.controls[static_cast<size_t>(part)],nullptr,FALSE);
            }
            emit(std::move(event));
        }else if(node.type==ViewType::list&&HIWORD(w)==LBN_SELCHANGE){
            const auto chosen=SendMessageW(pane.controls[static_cast<size_t>(part)],LB_GETCURSEL,0,0);
            if(chosen<0||chosen>=static_cast<LRESULT>(node.entries.size()))return 0;
            node.selected=node.entries[static_cast<size_t>(chosen)].id;
            ViewEvent event{node.id};
            event.item=node.selected;
            emit(std::move(event));
        }
        return 0;
    }
    case WM_HSCROLL:{
        const auto control=reinterpret_cast<HWND>(l);
        const int part=partOf(control);
        if(part<0)return 0;
        auto& node=editable(pane,static_cast<size_t>(part));
        if(node.disabled)return 0;
        const auto at=static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));
        if(at==viewSliderPosition(node))return 0;
        node.value=viewSliderValue(node,at);
        InvalidateRect(control,nullptr,FALSE);
        RECT box=pane.layout.parts[static_cast<size_t>(part)].box;
        OffsetRect(&box,p(16),p(16)-pane.scroll);
        InvalidateRect(hwnd,&box,FALSE);
        ViewEvent event{node.id};
        event.number=node.value;
        emit(std::move(event));
        return 0;
    }
    case WM_VSCROLL:{
        SCROLLINFO info{sizeof(info),SIF_ALL};
        GetScrollInfo(hwnd,SB_VERT,&info);
        int to=pane.scroll;
        switch(LOWORD(w)){
        case SB_LINEUP:to-=p(32);break;
        case SB_LINEDOWN:to+=p(32);break;
        case SB_PAGEUP:to-=static_cast<int>(info.nPage);break;
        case SB_PAGEDOWN:to+=static_cast<int>(info.nPage);break;
        case SB_THUMBTRACK:case SB_THUMBPOSITION:to=info.nTrackPos;break;
        case SB_TOP:to=0;break;
        case SB_BOTTOM:to=info.nMax;break;
        default:return 0;
        }
        scrollViewPane(pane,to);
        return 0;
    }
    case WM_MOUSEWHEEL:
        scrollViewPane(pane,pane.scroll-MulDiv(GET_WHEEL_DELTA_WPARAM(w),p(64),WHEEL_DELTA));
        return 0;
    case WM_SIZE:layoutViewPane(pane);return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
