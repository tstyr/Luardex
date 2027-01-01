#include "app/app.h"
#include "app/debug/appearance_values.h"
#include "app/tool/settings_choices.h"

// The appearance editor of the debug menu. Colours, the face, the type ramp and the shape values are
// held in App::appearanceEdit, which palette(), display() and the bar read in place of the settings, so a
// change shows at once in the bar, the Dock, the panels, the settings and the other debug windows. Nothing
// is saved; resetting or closing the editor puts the settings' values back.
namespace dx {
namespace {
constexpr wchar_t appearanceClass[]=L"DesktopExtension.DebugAppearance";
constexpr UINT_PTR applyTimer=1;
constexpr UINT applyDelay=90; // Sliders apply once they rest, so dragging does not remake fonts every pixel.
constexpr int windowWidth=980, windowHeight=750;
constexpr int lightId=10, darkId=11, resetId=12, copyId=13, faceId=200;
constexpr int swatchBase=100, hexBase=120, colorResetBase=140, sizeBase=300, weightBase=320, shapeBase=400;
constexpr int top=150, colorTop=top+30, colorRow=44, typeRow=46, shapeRow=44;
constexpr int rightColumn=500;

constexpr std::array<const wchar_t*,11> colorNames{L"背景 base",L"カード card",L"サイドバー sidebar",L"文字 text",
    L"弱い文字 quiet",L"線 line",L"アクセント accent",L"ホバー hover",L"浮き上がり raised",L"フォーカス focus",L"トラック track"};
constexpr std::array<COLORREF Palette::*,11> colorFields{&Palette::base,&Palette::card,&Palette::sidebar,&Palette::text,
    &Palette::quiet,&Palette::line,&Palette::accent,&Palette::hover,&Palette::raised,&Palette::focus,&Palette::track};
static_assert(sizeof(Palette)==sizeof(COLORREF)*colorFields.size(),"every theme colour is editable");
COLORREF& colorAt(Palette& palette,size_t which) { return palette.*colorFields[which]; }
COLORREF colorOf(const Palette& palette,size_t which) { return palette.*colorFields[which]; }
bool samePalette(const Palette& a,const Palette& b) {
    return std::all_of(colorFields.begin(),colorFields.end(),[&](auto field){return a.*field==b.*field;});
}

constexpr std::array<const wchar_t*,7> typeNames{L"caption 注記",L"body 本文",L"strong 強調",L"title 見出し",
    L"hero 大見出し",L"numeral 数字",L"mono 等幅"};
struct Shape { const wchar_t* name; int low, high; };
constexpr std::array<Shape,4> shapes{{
    {L"パネルの角丸",0,40},{L"カードの角丸",0,30},{L"バーの間隔",0,24},{L"面の不透明度",40,100},
}};
int shapeValue(int which,int corner,int card,int spacing,int opacity) {
    switch(which){
    case 0:return corner;
    case 1:return card;
    case 2:return spacing;
    default:return opacity;
    }
}
}

void App::showDebugAppearance() {
    if(!debugMenuShown())return;
    if(debugUi.appearance){
        ShowWindow(debugUi.appearance,SW_SHOWNORMAL);
        SetForegroundWindow(debugUi.appearance);
        return;
    }
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};
        type.hInstance=instance();type.lpszClassName=appearanceClass;type.lpfnWndProc=debugAppearanceProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);type.hIcon=LoadIconW(instance(),MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&type)){log(L"Debug appearance window class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        classReady=true;
    }
    const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    RECT frame{0,0,p(windowWidth),std::min(p(windowHeight),height(screen.rcWork)-p(40))};
    AdjustWindowRectExForDpi(&frame,style,FALSE,0,dpi);
    debugUi.appearance=CreateWindowExW(0,appearanceClass,L"Luardex 見た目エディタ",style,
        screen.rcWork.right-width(frame)-p(40),screen.rcWork.top+p(40),width(frame),height(frame),nullptr,nullptr,instance(),this);
    if(!debugUi.appearance){log(L"Debug appearance window could not be created");return;}
    const BOOL dark=!lightTheme();
    DwmSetWindowAttribute(debugUi.appearance,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    debugUi.editLight=lightTheme();
    button(debugUi.appearance,L"ライト",lightId,0,0,1);
    button(debugUi.appearance,L"ダーク",darkId,0,0,1);
    button(debugUi.appearance,L"すべて元に戻す",resetId,0,0,1);
    button(debugUi.appearance,L"値をコピー",copyId,0,0,1);
    for(int i=0;i<static_cast<int>(colorNames.size());++i){
        button(debugUi.appearance,L"",swatchBase+i,0,0,1);
        const auto edit=child(debugUi.appearance,L"EDIT",L"",hexBase+i,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL|ES_UPPERCASE);
        if(edit)SendMessageW(edit,EM_SETLIMITTEXT,7,0);
        button(debugUi.appearance,L"戻す",colorResetBase+i,0,0,1);
    }
    const auto face=CreateWindowExW(0,WC_COMBOBOXW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWNLIST|CBS_HASSTRINGS,
        0,0,1,1,debugUi.appearance,reinterpret_cast<HMENU>(static_cast<INT_PTR>(faceId)),instance(),nullptr);
    if(face){
        SendMessageW(face,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        if(!lightTheme())SetWindowTheme(face,L"DarkMode_CFD",nullptr);
        const auto faces=ui::installedFaces(fontChoices);
        for(const auto& name:faces)SendMessageW(face,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        if(faces.empty())log(L"Debug appearance: installed fonts could not be listed");
    }
    const auto addSlider=[&](int id,int low,int high){
        const auto control=child(debugUi.appearance,TRACKBAR_CLASSW,L"",id,0,0,1,1,WS_TABSTOP|TBS_NOTICKS);
        if(!control)return;
        SetWindowSubclass(control,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
        SendMessageW(control,TBM_SETRANGE,TRUE,MAKELPARAM(low,high));
    };
    for(int i=0;i<static_cast<int>(typeNames.size());++i){addSlider(sizeBase+i,8,64);addSlider(weightBase+i,100,900);}
    for(int i=0;i<static_cast<int>(shapes.size());++i)addSlider(shapeBase+i,shapes[static_cast<size_t>(i)].low,shapes[static_cast<size_t>(i)].high);
    layoutDebugAppearance();
    syncDebugAppearance();
    ShowWindow(debugUi.appearance,SW_SHOWNORMAL);
    log(L"Debug appearance window opened");
}

void App::layoutDebugAppearance() {
    if(!debugUi.appearance)return;
    const auto place=[&](int id,int x,int y,int w,int h){
        if(const auto control=GetDlgItem(debugUi.appearance,id))
            SetWindowPos(control,nullptr,p(x),p(y),p(w),p(h),SWP_NOZORDER|SWP_NOACTIVATE);
    };
    place(lightId,24,96,90,32);place(darkId,118,96,90,32);
    place(resetId,rightColumn,96,150,32);place(copyId,rightColumn+158,96,120,32);
    for(int i=0;i<static_cast<int>(colorNames.size());++i){
        const int y=colorTop+i*colorRow;
        place(swatchBase+i,190,y+6,64,30);
        place(hexBase+i,264,y+10,110,24);
        place(colorResetBase+i,384,y+6,72,30);
    }
    place(faceId,rightColumn+110,top+6,330,400);
    for(int i=0;i<static_cast<int>(typeNames.size());++i){
        const int y=top+56+i*typeRow;
        place(sizeBase+i,rightColumn+108,y+8,132,30);
        place(weightBase+i,rightColumn+300,y+8,116,30);
    }
    for(int i=0;i<static_cast<int>(shapes.size());++i)
        place(shapeBase+i,rightColumn+110,top+56+static_cast<int>(typeNames.size())*typeRow+36+i*shapeRow+6,240,30);
}

// Puts the edited values, or the settings' where nothing is edited, into the controls.
void App::syncDebugAppearance() {
    if(!debugUi.appearance)return;
    const auto colors=paletteFor(debugUi.editLight,false);
    for(int i=0;i<static_cast<int>(colorNames.size());++i){
        const auto text=debug::formatColor(colorOf(colors,static_cast<size_t>(i)));
        const auto edit=GetDlgItem(debugUi.appearance,hexBase+i);
        if(edit&&GetFocus()!=edit&&windowText(edit)!=text)SetWindowTextW(edit,text.c_str());
        if(const auto swatch=GetDlgItem(debugUi.appearance,swatchBase+i))InvalidateRect(swatch,nullptr,FALSE);
        if(const auto reset=GetDlgItem(debugUi.appearance,colorResetBase+i))
            EnableWindow(reset,appearanceEdit.palette[debugUi.editLight?1:0].has_value());
    }
    if(const auto face=GetDlgItem(debugUi.appearance,faceId)){
        const auto chosen=appearanceFace();
        const auto shown=ui::installedPair(chosen)?chosen:ui::installedFace(chosen);
        const auto at=SendMessageW(face,CB_FINDSTRINGEXACT,static_cast<WPARAM>(-1),reinterpret_cast<LPARAM>(shown.c_str()));
        SendMessageW(face,CB_SETCURSEL,at>=0?at:static_cast<WPARAM>(-1),0);
    }
    for(int i=0;i<static_cast<int>(typeNames.size());++i){
        const auto style=typeStyle(static_cast<size_t>(i));
        if(const auto size=GetDlgItem(debugUi.appearance,sizeBase+i))SendMessageW(size,TBM_SETPOS,TRUE,style.size);
        if(const auto weight=GetDlgItem(debugUi.appearance,weightBase+i))SendMessageW(weight,TBM_SETPOS,TRUE,style.weight);
    }
    for(int i=0;i<static_cast<int>(shapes.size());++i)
        if(const auto shape=GetDlgItem(debugUi.appearance,shapeBase+i))
            SendMessageW(shape,TBM_SETPOS,TRUE,shapeValue(i,panelCorner(),cardCorner(),barSpacing(),surfaceOpacity()));
    for(const int id:{lightId,darkId})if(const auto control=GetDlgItem(debugUi.appearance,id))InvalidateRect(control,nullptr,FALSE);
    InvalidateRect(debugUi.appearance,nullptr,FALSE);
}

void App::applyAppearanceEdit(bool fonts) {
    if(exiting)return;
    // display() makes the fonts again and measures and lays out everything that depends on them.
    if(fonts)display();
    material();
    measureBar();
    layoutDropdown();
    for(const auto window:{bar,dropdown,dock,tool,storeWindow,debugUi.animation,debugUi.components,debugUi.appearance})
        if(window)RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_FRAME);
    if(debugUi.components)layoutDebugComponents(); // The type ramp changes the height of its sections.
    syncDebugAppearance();
}

void App::refreshDebugFonts() {
    for(const auto window:{debugUi.animation,debugUi.components,debugUi.appearance}){
        if(!window)continue;
        EnumChildWindows(window,[](HWND control,LPARAM value){
            SendMessageW(control,WM_SETFONT,static_cast<WPARAM>(value),FALSE);
            return TRUE;
        },reinterpret_cast<LPARAM>(font));
    }
    if(debugUi.appearance)for(int i=0;i<static_cast<int>(colorNames.size());++i)
        SendDlgItemMessageW(debugUi.appearance,hexBase+i,WM_SETFONT,reinterpret_cast<WPARAM>(editFont),FALSE);
}

// The values in the form they are written in design.h and the settings, ready to be pasted.
void App::copyAppearanceEdit() {
    std::wstring text=L"// Luardex 見た目エディタ\r\n";
    for(const bool light:{false,true}){
        const auto colors=paletteFor(light,false);
        text+=std::wstring(light?L"day{":L"night{");
        for(size_t i=0;i<colorNames.size();++i){
            if(i)text+=L",";
            text+=debug::rgbLiteral(colorOf(colors,i));
        }
        text+=L"};\r\n";
    }
    text+=L"face: "+appearanceFace()+L"\r\n";
    constexpr std::array<const wchar_t*,7> keys{L"caption",L"body",L"strong",L"title",L"hero",L"numeral",L"mono"};
    for(size_t i=0;i<keys.size();++i){
        const auto style=typeStyle(i);
        text+=std::wstring(keys[i])+L"{"+std::to_wstring(style.size)+L","+std::to_wstring(style.weight)+L"}"+
            (i+1<keys.size()?L",":L";\r\n");
    }
    text+=L"corner: "+std::to_wstring(panelCorner())+L", cardRadius: "+std::to_wstring(cardCorner())+
        L", spacing: "+std::to_wstring(barSpacing())+L", surfaceOpacity: "+std::to_wstring(surfaceOpacity())+L"\r\n";
    if(!OpenClipboard(debugUi.appearance)){log(L"Debug appearance: clipboard unavailable");return;}
    EmptyClipboard();
    const size_t bytes=(text.size()+1)*sizeof(wchar_t);
    if(const auto memory=GlobalAlloc(GMEM_MOVEABLE,bytes)){
        if(auto* target=static_cast<wchar_t*>(GlobalLock(memory))){
            std::copy(text.c_str(),text.c_str()+text.size()+1,target);
            GlobalUnlock(memory);
            if(!SetClipboardData(CF_UNICODETEXT,memory))GlobalFree(memory);
        }else GlobalFree(memory);
    }
    CloseClipboard();
}

LRESULT CALLBACK App::debugAppearanceProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    return self?self->debugAppearanceMessage(hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}

LRESULT App::debugAppearanceMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    const auto edited=[&]()->Palette&{
        auto& slot=appearanceEdit.palette[debugUi.editLight?1:0];
        if(!slot)slot=paletteBase(debugUi.editLight,false);
        return *slot;
    };
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paintDebugAppearance(hwnd);return 0;
    case WM_DRAWITEM:drawDebugAppearanceButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{
        static HBRUSH brush{};
        static COLORREF color=CLR_INVALID;
        const auto c=palette();
        if(color!=c.card){if(brush)DeleteObject(brush);brush=CreateSolidBrush(c.card);color=c.card;}
        SetBkColor(reinterpret_cast<HDC>(w),c.card);
        SetTextColor(reinterpret_cast<HDC>(w),c.text);
        return reinterpret_cast<LRESULT>(brush);
    }
    case WM_HSCROLL:{
        const auto control=reinterpret_cast<HWND>(l);
        if(!control)break;
        const int id=GetDlgCtrlID(control);
        const int value=static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));
        if(id>=sizeBase&&id<sizeBase+static_cast<int>(typeNames.size())){
            auto style=typeStyle(static_cast<size_t>(id-sizeBase));style.size=value;
            appearanceEdit.type[static_cast<size_t>(id-sizeBase)]=style;debugUi.fontsPending=true;
        }else if(id>=weightBase&&id<weightBase+static_cast<int>(typeNames.size())){
            auto style=typeStyle(static_cast<size_t>(id-weightBase));style.weight=debug::snapWeight(value);
            appearanceEdit.type[static_cast<size_t>(id-weightBase)]=style;debugUi.fontsPending=true;
        }else if(id>=shapeBase&&id<shapeBase+static_cast<int>(shapes.size())){
            switch(id-shapeBase){
            case 0:appearanceEdit.corner=value;break;
            case 1:appearanceEdit.cardCorner=value;break;
            case 2:appearanceEdit.spacing=value;break;
            default:appearanceEdit.opacity=value;break;
            }
        }else break;
        InvalidateRect(hwnd,nullptr,FALSE);
        SetTimer(hwnd,applyTimer,applyDelay,nullptr);
        return 0;
    }
    case WM_TIMER:
        if(w==applyTimer){
            KillTimer(hwnd,applyTimer);
            applyAppearanceEdit(std::exchange(debugUi.fontsPending,false));
            return 0;
        }
        break;
    case WM_COMMAND:{
        const int id=LOWORD(w),code=HIWORD(w);
        if(id==faceId&&code==CBN_SELCHANGE){
            const auto control=reinterpret_cast<HWND>(l);
            const auto at=SendMessageW(control,CB_GETCURSEL,0,0);
            if(at<0)return 0;
            const auto length=SendMessageW(control,CB_GETLBTEXTLEN,at,0);
            if(length<=0)return 0;
            std::wstring name(static_cast<size_t>(length)+1,L'\0');
            name.resize(static_cast<size_t>(std::max<LRESULT>(0,SendMessageW(control,CB_GETLBTEXT,at,reinterpret_cast<LPARAM>(name.data())))));
            appearanceEdit.face=name;
            applyAppearanceEdit(true);
            return 0;
        }
        if(id>=hexBase&&id<hexBase+static_cast<int>(colorNames.size())&&(code==EN_CHANGE||code==EN_KILLFOCUS)){
            // A colour applies as soon as it is typed in full; text that is not one is left alone while typing
            // and goes back to the colour in use when the box is left.
            const auto parsed=debug::parseColor(windowText(reinterpret_cast<HWND>(l)));
            const auto which=static_cast<size_t>(id-hexBase);
            if(parsed&&*parsed!=colorOf(paletteFor(debugUi.editLight,false),which)){
                colorAt(edited(),which)=static_cast<COLORREF>(*parsed);
                applyAppearanceEdit(false);
            }else if(code==EN_KILLFOCUS)syncDebugAppearance();
            return 0;
        }
        if(code!=BN_CLICKED)break;
        if(id==lightId||id==darkId){debugUi.editLight=id==lightId;syncDebugAppearance();return 0;}
        if(id==resetId){appearanceEdit={};applyAppearanceEdit(true);return 0;}
        if(id==copyId){copyAppearanceEdit();return 0;}
        if(id>=colorResetBase&&id<colorResetBase+static_cast<int>(colorNames.size())){
            // The colour goes back to the settings' one; the theme's other edits stay.
            auto& slot=appearanceEdit.palette[debugUi.editLight?1:0];
            if(slot){
                const auto which=static_cast<size_t>(id-colorResetBase);
                colorAt(*slot,which)=colorOf(paletteBase(debugUi.editLight,false),which);
                if(samePalette(*slot,paletteBase(debugUi.editLight,false)))slot.reset();
                applyAppearanceEdit(false);
            }
            return 0;
        }
        if(id>=swatchBase&&id<swatchBase+static_cast<int>(colorNames.size())){
            const auto which=static_cast<size_t>(id-swatchBase);
            static std::array<COLORREF,16> custom{};
            CHOOSECOLORW choice{sizeof(choice)};
            choice.hwndOwner=hwnd;choice.rgbResult=colorOf(paletteFor(debugUi.editLight,false),which);
            choice.lpCustColors=custom.data();choice.Flags=CC_FULLOPEN|CC_RGBINIT;
            if(ChooseColorW(&choice)){
                colorAt(edited(),which)=choice.rgbResult;
                applyAppearanceEdit(false);
            }else if(const auto error=CommDlgExtendedError())log(L"Debug appearance: colour dialog failed "+std::to_wstring(error));
            return 0;
        }
        break;
    }
    case WM_DPICHANGED:{
        const auto* next=reinterpret_cast<const RECT*>(l);
        SetWindowPos(hwnd,nullptr,next->left,next->top,width(*next),height(*next),SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_CLOSE:DestroyWindow(hwnd);return 0;
    case WM_DESTROY:{
        KillTimer(hwnd,applyTimer);
        debugUi.appearance=nullptr;
        debugUi.fontsPending=false;
        // The edits last only while the editor is open.
        if(!appearanceEdit.empty()){appearanceEdit={};applyAppearanceEdit(true);}
        log(L"Debug appearance window closed");
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

void App::paintDebugAppearance(HWND hwnd) {
    PAINTSTRUCT ps{};
    const auto dc=BeginPaint(hwnd,&ps);
    RECT area{};GetClientRect(hwnd,&area);
    const auto c=palette();
    bufferedPaint(dc,area,[&](HDC out){
        ui::fill(out,area,c.base);
        const int right=area.right-p(24);
        ui::label(out,L"見た目エディタ",{p(24),p(16),right,p(46)},heading,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        const std::wstring state=appearanceEdit.empty()?L"変更はありません。":L"変更を表示中です。";
        ui::label(out,state+L"変更は保存されず、「すべて元に戻す」かこのウィンドウを閉じると設定の値に戻ります。",
            {p(24),p(52),right,p(72)},smallFont,appearanceEdit.empty()?c.quiet:c.accent,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        const bool shown=debugUi.editLight==lightTheme();
        ui::label(out,shown?L"編集中のテーマを表示しています。":
            L"編集中のテーマは今は表示されていません。UI コンポーネントでは両方を確認できます。",
            {p(220),p(100),p(rightColumn-12),p(126)},smallFont,shown?c.quiet:c.accent,DT_WORDBREAK|DT_NOPREFIX);
        ui::fill(out,{p(24),p(138),right,p(138)+1},c.line);
        ui::label(out,L"テーマの色",{p(24),p(top+4),p(rightColumn),p(top+30)},bold,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        for(size_t i=0;i<colorNames.size();++i){
            const int y=p(colorTop+static_cast<int>(i)*colorRow);
            ui::label(out,colorNames[i],{p(24),y+p(6),p(186),y+p(36)},font,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        }
        const int x=rightColumn;
        ui::label(out,L"フォント",{p(x),p(top+6),p(x+104),p(top+36)},font,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        ui::label(out,L"文字スタイル",{p(x),p(top+40),p(x+104),p(top+62)},bold,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        ui::label(out,L"サイズ",{p(x+110),p(top+40),p(x+240),p(top+62)},smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        ui::label(out,L"太さ",{p(x+302),p(top+40),p(x+420),p(top+62)},smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        for(size_t i=0;i<typeNames.size();++i){
            const int y=p(top+56+static_cast<int>(i)*typeRow);
            const auto style=typeStyle(i);
            ui::label(out,typeNames[i],{p(x),y+p(8),p(x+104),y+p(38)},font,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
            ui::label(out,std::to_wstring(style.size)+L" DIP",{p(x+244),y+p(8),p(x+298),y+p(38)},smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            ui::label(out,std::to_wstring(style.weight),{p(x+420),y+p(8),right,y+p(38)},smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }
        const int shapeTop=top+56+static_cast<int>(typeNames.size())*typeRow;
        ui::label(out,L"形",{p(x),p(shapeTop+12),p(x+200),p(shapeTop+32)},bold,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        for(size_t i=0;i<shapes.size();++i){
            const int y=p(shapeTop+36+static_cast<int>(i)*shapeRow);
            ui::label(out,shapes[i].name,{p(x),y+p(6),p(x+104),y+p(36)},font,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            const int value=shapeValue(static_cast<int>(i),panelCorner(),cardCorner(),barSpacing(),surfaceOpacity());
            ui::label(out,std::to_wstring(value)+(i==3?L"%":L" DIP"),{p(x+356),y+p(6),right,y+p(36)},smallFont,c.quiet,
                DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }
    });
    EndPaint(hwnd,&ps);
}

void App::drawDebugAppearanceButton(const DRAWITEMSTRUCT& item) {
    const auto c=palette();
    const int id=static_cast<int>(item.CtlID);
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
    const bool focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT);
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    ui::fill(item.hDC,item.rcItem,c.base);
    RECT box=item.rcItem;
    InflateRect(&box,-p(1),-p(1));
    if(id>=swatchBase&&id<swatchBase+static_cast<int>(colorNames.size())){
        const auto color=colorOf(paletteFor(debugUi.editLight,false),static_cast<size_t>(id-swatchBase));
        ui::card(item.hDC,box,p(8),color,focused||hover?c.focus:c.line);
        return;
    }
    const bool selected=(id==lightId&&debugUi.editLight)||(id==darkId&&!debugUi.editLight);
    ui::card(item.hDC,box,p(9),pressed||hover?c.hover:selected?ui::mix(c.raised,c.accent,.16):c.raised,
        focused?c.focus:selected?c.accent:c.line);
    ui::label(item.hDC,windowText(item.hwndItem),box,font,disabled?c.quiet:selected?c.accent:c.text,
        DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOPREFIX);
}

} // namespace dx
