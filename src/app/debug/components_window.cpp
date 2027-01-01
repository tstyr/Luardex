#include "app/app.h"

// The component window of the debug menu. Each cell is a real control drawn by the shell's own drawing
// function, with the state of its column forced and palette() and lightTheme() giving the theme of its
// section, so that light and dark, and every state, are seen side by side. Toggles, segments, the mute
// button and sliders can be used; nothing here reaches the settings or the sound volume.
namespace dx {
namespace {
constexpr wchar_t componentsClass[]=L"DesktopExtension.DebugComponents";
constexpr int windowWidth=1080, headerHeight=118, nameWidth=120, columnWidth=150, rowHeight=48;
constexpr int sectionHeader=40, sectionGap=14;
constexpr int categoryId=10, contrastId=11, cellBase=100;
constexpr int controlCategory=6;
constexpr wchar_t debugCellTheme[]=L"DesktopExtension.DebugTheme";

using Kind=DebugCell::Kind;
using State=DebugCell::State;
constexpr std::array<const wchar_t*,6> stateNames{L"通常",L"ホバー",L"押下",L"無効",L"フォーカス",L"選択中"};
constexpr std::array<const wchar_t*,12> categories{L"主要な部品",L"トップバー",L"アイコン",L"文字スタイル",
    L"メディア",L"通知",L"操作センター",L"監視",L"カレンダー",L"天気",L"壁紙",L"常駐アプリ"};

struct Row {
    const wchar_t* name;
    Kind kind;
    std::vector<State> states;
    const wchar_t* caption;
    int module;
    SIZE size{}; // DIPs; a zero fills the cell.
    ControlTile tile{};
    ControlLevel level{};
};
int rowExtent(const Row& row) { return row.size.cy?row.size.cy+12:rowHeight; }
int rowTop(const std::vector<Row>& rows,size_t at) {
    return std::accumulate(rows.begin(),rows.begin()+static_cast<ptrdiff_t>(at),0,
        [](int sum,const Row& row){return sum+rowExtent(row);});
}

// The controls of the control centre overview at the size they have there. Levels are as wide as their cell.
std::vector<Row> controlRows() {
    using enum State;
    using Tile=ControlTile::Kind;
    std::vector<Row> rows;
    const auto tile=[&](const wchar_t* name,std::vector<State> states,ControlTile shown){
        const auto size=controlTileSize(shown.kind);
        rows.push_back({name,Kind::tile,std::move(states),name,0,size,std::move(shown)});
    };
    const auto level=[&](const wchar_t* name,std::vector<State> states,ControlLevel shown){
        rows.push_back({name,Kind::level,std::move(states),name,0,{0,controlLevelHeight},{},shown});
    };
    tile(L"プラグインストア",{normal,hover,focus},{Tile::settings,Glyph::store});
    tile(L"設定",{normal,hover,focus},{Tile::settings,Glyph::settings});
    tile(L"Wi-Fi",{normal,hover,focus,selected},{Tile::connection,Glyph::wifi,L"Wi-Fi"});
    tile(L"イーサネット",{normal,hover,focus,selected},{Tile::connection,Glyph::ethernet,L"イーサネット"});
    tile(L"Bluetooth",{normal,hover,focus,selected},{Tile::connection,Glyph::bluetooth,L"Bluetooth"});
    for(const auto& action:controlActions)
        tile(action.caption,{normal,hover,focus},{Tile::action,action.glyph,action.caption});
    tile(L"シーン",{normal,hover,focus,selected},{Tile::scene,{},L"プレゼン"});
    tile(L"プラグインの操作",{normal,hover,disabled,focus},{Tile::plugin,Glyph::apps,L"操作の名前",L"プラグイン名"});
    tile(L"すべて表示",{normal,hover,focus},{Tile::more,Glyph::chevron,L"すべて表示"});
    tile(L"ミュート",{normal,hover,disabled,focus,selected},{Tile::mute,Glyph::sound});
    level(L"音量",{normal,disabled,focus,selected},{true,60});
    level(L"音量 0%",{normal,focus,selected},{true,0});
    level(L"音量 100%",{normal,focus,selected},{true,100});
    level(L"明るさ",{normal,focus},{false,60});
    return rows;
}

struct Columns { std::span<const State> states; int width; };
Columns columnsOf(int category) {
    static constexpr std::array all{State::normal,State::hover,State::pressed,State::disabled,State::focus,State::selected};
    // The control centre has no pressed look, which leaves room for its cards at their own width.
    static constexpr std::array control{State::normal,State::hover,State::disabled,State::focus,State::selected};
    if(category==controlCategory)return {control,178};
    return {all,columnWidth};
}

const std::vector<Row>& rowsOf(int category) {
    static const std::vector<Row> shared{
        {L"トグル",Kind::toggle,{State::normal,State::pressed,State::disabled,State::focus,State::selected},L"",0},
        {L"セグメント",Kind::segment,{State::normal,State::hover,State::pressed,State::disabled,State::focus},L"",0},
        {L"項目ボタン",Kind::command,{State::normal,State::hover,State::pressed,State::disabled,State::focus},L"開く",0},
        {L"選択肢",Kind::choice,{State::normal,State::hover,State::pressed,State::disabled,State::focus},L"Segoe UI",0},
        {L"文字ボタン",Kind::text,{State::normal,State::hover,State::pressed,State::disabled,State::focus,State::selected},L"ボタン",0},
        {L"ナビ項目",Kind::nav,{State::normal,State::hover,State::pressed,State::disabled,State::focus,State::selected},L"外観",0},
        {L"スライダー",Kind::slider,{State::normal,State::disabled},L"",0},
    };
    static const std::vector<Row> bar{
        {L"検索",Kind::bar,{State::normal,State::pressed,State::focus,State::selected},L"検索",1},
        {L"タスクビュー",Kind::bar,{State::normal,State::pressed,State::focus,State::selected},L"タスクビュー",2},
        {L"操作",Kind::bar,{State::normal,State::pressed,State::focus,State::selected},L"操作",7},
        {L"デバッグ",Kind::debug,{State::normal,State::pressed,State::focus},L"デバッグ",0},
    };
    static const std::vector<Row> control=controlRows();
    static const std::vector<Row> none;
    return category==0?shared:category==1?bar:category==controlCategory?control:none;
}

constexpr std::array<std::pair<Glyph,const wchar_t*>,53> glyphNames{{
    {Glyph::search,L"search"},{Glyph::workspaces,L"workspaces"},{Glyph::music,L"music"},{Glyph::chart,L"chart"},
    {Glyph::clock,L"clock"},{Glyph::bell,L"bell"},{Glyph::controls,L"controls"},{Glyph::wallpaper,L"wallpaper"},
    {Glyph::cloud,L"cloud"},{Glyph::grid,L"grid"},{Glyph::wifi,L"wifi"},{Glyph::bluetooth,L"bluetooth"},
    {Glyph::sound,L"sound"},{Glyph::brightness,L"brightness"},{Glyph::chevron,L"chevron"},{Glyph::back,L"back"},
    {Glyph::play,L"play"},{Glyph::pause,L"pause"},{Glyph::previous,L"previous"},{Glyph::next,L"next"},
    {Glyph::close,L"close"},{Glyph::check,L"check"},{Glyph::palette,L"palette"},{Glyph::settings,L"settings"},
    {Glyph::shield,L"shield"},{Glyph::info,L"info"},{Glyph::apps,L"apps"},{Glyph::folder,L"folder"},
    {Glyph::battery,L"battery"},{Glyph::keyboard,L"keyboard"},{Glyph::pin,L"pin"},{Glyph::trash,L"trash"},
    {Glyph::plus,L"plus"},{Glyph::heart,L"heart"},{Glyph::monitor,L"monitor"},{Glyph::minus,L"minus"},
    {Glyph::power,L"power"},{Glyph::droplet,L"droplet"},{Glyph::ethernet,L"ethernet"},{Glyph::moon,L"moon"},
    {Glyph::chevronDown,L"chevronDown"},{Glyph::chevronUp,L"chevronUp"},{Glyph::bug,L"bug"},{Glyph::list,L"list"},
    {Glyph::muted,L"muted"},{Glyph::headphones,L"headphones"},{Glyph::lock,L"lock"},{Glyph::mouse,L"mouse"},{Glyph::phone,L"phone"},
    {Glyph::gamepad,L"gamepad"},{Glyph::dock,L"dock"},{Glyph::widgets,L"widgets"},{Glyph::store,L"store"},
}};
static_assert(static_cast<int>(Glyph::store)+1==glyphNames.size(),"every glyph is listed");
constexpr int glyphColumns=11, glyphCell=88, glyphHeight=64;

// In the order of App::typeRamp.
constexpr std::array<const wchar_t*,7> typeNames{L"caption 注記",L"body 本文",L"strong 強調",L"title 見出し",
    L"hero 大見出し",L"numeral 数字",L"mono 等幅"};

int sectionCount(bool contrast) { return contrast?1:2; }
}

int App::debugSectionHeight() const {
    const auto& rows=rowsOf(debugUi.category);
    if(!rows.empty())return sectionHeader+rowTop(rows,rows.size())+12;
    if(debugUi.category==2)return sectionHeader+static_cast<int>((glyphNames.size()+glyphColumns-1)/glyphColumns)*glyphHeight+8;
    if(debugUi.category==3){
        int total=sectionHeader;
        for(size_t i=0;i<typeNames.size();++i)total+=std::max(30,typeStyle(i).size+18);
        return total+8;
    }
    return sectionHeader+70;
}

Palette App::debugSectionPalette(int section) const {
    if(debugUi.contrast)return paletteFor(lightTheme(),true);
    return paletteFor(section==0,false);
}

bool App::debugSectionLight(int section) const {
    return debugUi.contrast?lightTheme():section==0;
}

void App::showDebugComponents() {
    if(!debugMenuShown())return;
    if(debugUi.components){
        ShowWindow(debugUi.components,SW_SHOWNORMAL);
        SetForegroundWindow(debugUi.components);
        return;
    }
    static bool registered=false;
    if(!registered){
        WNDCLASSW type{};
        type.hInstance=instance();type.lpszClassName=componentsClass;type.lpfnWndProc=debugComponentsProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);type.hIcon=LoadIconW(instance(),MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&type)){log(L"Debug component window class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        registered=true;
    }
    const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN|WS_VSCROLL;
    debugUi.components=CreateWindowExW(0,componentsClass,L"Luardex UI コンポーネント",style,
        screen.rcWork.left+p(80),screen.rcWork.top+p(60),p(windowWidth),p(600),nullptr,nullptr,instance(),this);
    if(!debugUi.components){log(L"Debug component window could not be created");return;}
    const BOOL dark=!lightTheme();
    DwmSetWindowAttribute(debugUi.components,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    const auto combo=CreateWindowExW(0,WC_COMBOBOXW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|
        CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS,p(24),p(64),p(240),p(400),debugUi.components,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(categoryId)),instance(),nullptr);
    if(combo){
        SendMessageW(combo,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        for(const auto* name:categories)SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendMessageW(combo,CB_SETCURSEL,static_cast<WPARAM>(debugUi.category),0);
        if(!lightTheme())SetWindowTheme(combo,L"DarkMode_CFD",nullptr);
    }
    button(debugUi.components,L"ハイコントラスト",contrastId,0,0,1);
    buildDebugComponents();
    ShowWindow(debugUi.components,SW_SHOWNORMAL);
    log(L"Debug component window opened");
}

void App::buildDebugComponents() {
    if(!debugUi.components)return;
    // Off the list first: a cell that still draws while it goes would look for its row in the new category.
    for(const auto& cell:std::exchange(debugUi.cells,{}))DestroyWindow(cell.window);
    debugUi.componentsScroll=0;
    const auto& rows=rowsOf(debugUi.category);
    const auto columns=columnsOf(debugUi.category).states;
    int id=cellBase;
    for(int section=0;section<sectionCount(debugUi.contrast);++section){
        for(size_t r=0;r<rows.size();++r){
            const auto& row=rows[r];
            for(const auto state:row.states){
                // Each state keeps its own column, so that a row without some states leaves them empty.
                const int column=static_cast<int>(std::find(columns.begin(),columns.end(),state)-columns.begin());
                const auto at=[&](int segment){
                    DebugCell cell{row.kind,state,section,static_cast<int>(r),column,segment,row.module,nullptr};
                    if(row.kind==Kind::slider||row.kind==Kind::level){
                        cell.window=child(debugUi.components,TRACKBAR_CLASSW,L"",id++,0,0,1,1,WS_TABSTOP|TBS_NOTICKS);
                        if(cell.window){
                            SetWindowSubclass(cell.window,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
                            // Installed last, so it runs first and the slider paints in its section's theme.
                            SetWindowSubclass(cell.window,debugThemeSkin,0,reinterpret_cast<DWORD_PTR>(this));
                            SendMessageW(cell.window,TBM_SETRANGE,TRUE,MAKELPARAM(0,100));
                            SendMessageW(cell.window,TBM_SETPOS,TRUE,row.kind==Kind::level?row.level.value:60);
                        }
                    }else cell.window=button(debugUi.components,row.caption,id++,0,0,1);
                    if(!cell.window)return HWND{};
                    SetPropW(cell.window,debugCellTheme,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(section+1)));
                    if(state==State::disabled)EnableWindow(cell.window,FALSE);
                    debugUi.cells.push_back(cell);
                    return cell.window;
                };
                if(row.kind==Kind::segment){
                    const auto first=at(0);
                    const auto second=at(1);
                    for(const auto [control,place]:{std::pair{first,1},std::pair{second,2}}){
                        if(!control)continue;
                        SetWindowTextW(control,place==1?L"ライト":L"ダーク");
                        SetPropW(control,segmentRow,first);
                        SetPropW(control,segmentPlace,reinterpret_cast<HANDLE>(static_cast<INT_PTR>((2<<8)|place)));
                    }
                    if(first)SetPropW(first,segmentChosen,reinterpret_cast<HANDLE>(1));
                }else{
                    const auto control=at(0);
                    if(control&&(row.kind==Kind::toggle||row.kind==Kind::tile)&&state==State::selected)
                        SetPropW(control,L"DesktopExtension.SettingOn",reinterpret_cast<HANDLE>(1));
                    if(control&&row.kind==Kind::command)
                        SetPropW(control,L"DesktopExtension.SettingCommand",reinterpret_cast<HANDLE>(1));
                    if(control&&row.kind==Kind::choice)SetPropW(control,settingChoice,reinterpret_cast<HANDLE>(1));
                    if(control&&row.kind==Kind::text&&state==State::selected)
                        SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
                }
            }
        }
    }
    layoutDebugComponents();
}

void App::layoutDebugComponents() {
    if(!debugUi.components)return;
    const int sections=sectionCount(debugUi.contrast);
    const int content=headerHeight+sections*(debugSectionHeight()+sectionGap);
    RECT work=screen.rcWork;
    const DWORD style=static_cast<DWORD>(GetWindowLongPtrW(debugUi.components,GWL_STYLE));
    RECT frame{0,0,p(windowWidth),p(content)};
    AdjustWindowRectExForDpi(&frame,style,FALSE,0,dpi);
    // The limit is for the whole window, so that its caption does not push the end below the work area.
    SetWindowPos(debugUi.components,nullptr,0,0,width(frame)+GetSystemMetricsForDpi(SM_CXVSCROLL,dpi),
        std::min(height(frame),height(work)-p(80)),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    RECT client{};GetClientRect(debugUi.components,&client);
    const int viewport=height(client);
    debugUi.componentsScroll=std::clamp(debugUi.componentsScroll,0,std::max(0,p(content)-viewport));
    SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,p(content)-1,static_cast<UINT>(viewport),debugUi.componentsScroll};
    SetScrollInfo(debugUi.components,SB_VERT,&info,TRUE);
    const int shift=-debugUi.componentsScroll;
    const auto& rows=rowsOf(debugUi.category);
    const int cellWidth=columnsOf(debugUi.category).width;
    if(const auto combo=GetDlgItem(debugUi.components,categoryId))
        SetWindowPos(combo,nullptr,p(24),p(64)+shift,p(240),p(400),SWP_NOZORDER|SWP_NOACTIVATE);
    if(const auto toggle=GetDlgItem(debugUi.components,contrastId))
        SetWindowPos(toggle,nullptr,p(276),p(62)+shift,p(150),p(34),SWP_NOZORDER|SWP_NOACTIVATE);
    for(const auto& cell:debugUi.cells){
        const auto& row=rows[static_cast<size_t>(cell.row)];
        const int top=headerHeight+cell.section*(debugSectionHeight()+sectionGap)+sectionHeader+
            rowTop(rows,static_cast<size_t>(cell.row));
        int left=24+nameWidth+cell.column*cellWidth;
        if(row.size.cy){
            SetWindowPos(cell.window,nullptr,p(left),p(top+6)+shift,p(row.size.cx?row.size.cx:cellWidth-10),p(row.size.cy),
                SWP_NOZORDER|SWP_NOACTIVATE);
            continue;
        }
        int w=cellWidth-10;
        if(cell.kind==Kind::segment){w/=2;left+=cell.segment*w;}
        const int h=cell.kind==Kind::slider?32:rowHeight-6;
        SetWindowPos(cell.window,nullptr,p(left),p(top+3)+shift+(cell.kind==Kind::slider?p(5):0),p(w),p(h),
            SWP_NOZORDER|SWP_NOACTIVATE);
    }
    InvalidateRect(debugUi.components,nullptr,TRUE);
}

LRESULT CALLBACK App::debugComponentsProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    return self?self->debugComponentsMessage(hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}

// Paints a slider in the theme of its section: the slider's own skin asks palette() as it paints.
// A level is painted here, since its skin does that in the panel only.
LRESULT CALLBACK App::debugThemeSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,debugThemeSkin,key);
    const auto cell=std::find_if(app.debugUi.cells.begin(),app.debugUi.cells.end(),[&](const DebugCell& c){return c.window==hwnd;});
    if(cell!=app.debugUi.cells.end()&&cell->kind==Kind::level&&app.debugLevelMessage(*cell,msg,l))return 0;
    if(msg!=WM_PAINT&&msg!=WM_PRINTCLIENT)return DefSubclassProc(hwnd,msg,w,l);
    const int section=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(hwnd,debugCellTheme)))-1;
    const auto colors=app.debugSectionPalette(std::max(0,section));
    const PaletteScope scope{app,colors,app.debugSectionLight(std::max(0,section)),app.debugUi.contrast};
    return DefSubclassProc(hwnd,msg,w,l);
}

// As in the panel, a press moves the value to the pointer and dragging follows it.
bool App::debugLevelMessage(const DebugCell& cell,UINT msg,LPARAM l) {
    RECT area{};GetClientRect(cell.window,&area);
    switch(msg){
    case WM_PAINT:{
        const auto colors=debugSectionPalette(cell.section);
        const PaletteScope scope{*this,colors,debugSectionLight(cell.section),debugUi.contrast};
        auto level=controlLevelOf(cell.window,rowsOf(debugUi.category)[static_cast<size_t>(cell.row)].level.volume,
            cell.state==State::selected);
        level.focused|=cell.state==State::focus;
        const std::array plates{controlPlate({0,0,columnsOf(debugUi.category).width-10,controlLevelHeight},
            controlLevelHeight/2,ControlVeil::track)};
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(cell.window,&ps);
        paintOnPlates(dc,area,area,plates,[&](HDC out,RECT r){drawControlLevel(out,r,level);});
        EndPaint(cell.window,&ps);
        return true;
    }
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        SendMessageW(GetAncestor(cell.window,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        SetFocus(cell.window);
        SetCapture(cell.window);
        [[fallthrough]];
    case WM_MOUSEMOVE:case WM_LBUTTONUP:
        if(GetCapture()!=cell.window)return msg!=WM_MOUSEMOVE;
        SendMessageW(cell.window,TBM_SETPOS,TRUE,controlLevelAt(area,GET_X_LPARAM(l)));
        if(msg==WM_LBUTTONUP)ReleaseCapture();
        return true;
    default:return false;
    }
}

LRESULT App::debugComponentsMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paintDebugComponents(hwnd);return 0;
    case WM_MEASUREITEM:{
        auto& item=*reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        if(item.CtlType==ODT_COMBOBOX){item.itemHeight=static_cast<UINT>(p(28));return TRUE;}
        break;
    }
    case WM_DRAWITEM:{
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if(item.CtlType==ODT_COMBOBOX){
            const auto c=palette();
            const bool selected=(item.itemState&ODS_SELECTED)!=0;
            ui::fill(item.hDC,item.rcItem,selected?c.hover:c.card);
            if(item.itemID<categories.size()){
                RECT text=item.rcItem;text.left+=p(10);
                ui::label(item.hDC,categories[item.itemID],text,font,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            }
            return TRUE;
        }
        if(item.CtlID==contrastId){
            const auto c=palette();
            ui::fill(item.hDC,item.rcItem,c.base);
            RECT box=item.rcItem;InflateRect(&box,-p(1),-p(1));
            const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr||(item.itemState&ODS_SELECTED);
            ui::card(item.hDC,box,p(9),hover?c.hover:debugUi.contrast?ui::mix(c.raised,c.accent,.16):c.raised,
                debugUi.contrast?c.accent:c.line);
            ui::label(item.hDC,windowText(item.hwndItem),box,font,debugUi.contrast?c.accent:c.text,
                DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOPREFIX);
            return TRUE;
        }
        drawDebugCell(item);
        return TRUE;
    }
    case WM_CTLCOLORLISTBOX:{
        // The open list of the category box.
        static HBRUSH brush{};
        static COLORREF color=CLR_INVALID;
        const auto c=palette();
        if(color!=c.card){if(brush)DeleteObject(brush);brush=CreateSolidBrush(c.card);color=c.card;}
        SetBkColor(reinterpret_cast<HDC>(w),c.card);
        return reinterpret_cast<LRESULT>(brush);
    }
    case WM_COMMAND:{
        const int id=LOWORD(w);
        if(id==categoryId&&HIWORD(w)==CBN_SELCHANGE){
            const auto at=SendMessageW(reinterpret_cast<HWND>(l),CB_GETCURSEL,0,0);
            if(at>=0&&at<static_cast<LRESULT>(categories.size())){debugUi.category=static_cast<int>(at);buildDebugComponents();}
            return 0;
        }
        if(HIWORD(w)!=BN_CLICKED)break;
        if(id==contrastId){debugUi.contrast=!debugUi.contrast;buildDebugComponents();return 0;}
        const auto control=reinterpret_cast<HWND>(l);
        const auto cell=std::find_if(debugUi.cells.begin(),debugUi.cells.end(),[&](const DebugCell& c){return c.window==control;});
        if(cell==debugUi.cells.end())break;
        // Toggles, the mute button, segments and text buttons change as they would in the shell, here only.
        if(cell->kind==Kind::toggle||(cell->kind==Kind::tile&&
            rowsOf(debugUi.category)[static_cast<size_t>(cell->row)].tile.kind==ControlTile::Kind::mute)){
            if(GetPropW(control,L"DesktopExtension.SettingOn"))RemovePropW(control,L"DesktopExtension.SettingOn");
            else SetPropW(control,L"DesktopExtension.SettingOn",reinterpret_cast<HANDLE>(1));
        }else if(cell->kind==Kind::text){
            if(GetPropW(control,L"DesktopExtension.SettingSelected"))RemovePropW(control,L"DesktopExtension.SettingSelected");
            else SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        }else if(cell->kind==Kind::segment){
            const auto row=static_cast<HWND>(GetPropW(control,segmentRow));
            if(row)SetPropW(row,segmentChosen,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(cell->segment+1)));
            for(const auto& other:debugUi.cells)
                if(other.window&&GetPropW(other.window,segmentRow)==row)InvalidateRect(other.window,nullptr,FALSE);
        }
        InvalidateRect(control,nullptr,FALSE);
        return 0;
    }
    case WM_VSCROLL:case WM_MOUSEWHEEL:{
        RECT client{};GetClientRect(hwnd,&client);
        SCROLLINFO info{sizeof(info),SIF_ALL};
        GetScrollInfo(hwnd,SB_VERT,&info);
        int next=info.nPos;
        if(msg==WM_MOUSEWHEEL)next-=GET_WHEEL_DELTA_WPARAM(w)*p(rowHeight)/WHEEL_DELTA;
        else switch(LOWORD(w)){
            case SB_LINEUP:next-=p(rowHeight);break;
            case SB_LINEDOWN:next+=p(rowHeight);break;
            case SB_PAGEUP:next-=height(client);break;
            case SB_PAGEDOWN:next+=height(client);break;
            case SB_THUMBTRACK:case SB_THUMBPOSITION:next=info.nTrackPos;break;
            default:break;
        }
        next=std::clamp(next,0,std::max(0,info.nMax+1-static_cast<int>(info.nPage)));
        if(next!=debugUi.componentsScroll){debugUi.componentsScroll=next;layoutDebugComponents();}
        return 0;
    }
    case WM_DPICHANGED:{
        const auto* next=reinterpret_cast<const RECT*>(l);
        SetWindowPos(hwnd,nullptr,next->left,next->top,width(*next),height(*next),SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_CLOSE:DestroyWindow(hwnd);return 0;
    case WM_DESTROY:
        debugUi.cells.clear();
        debugUi.components=nullptr;
        log(L"Debug component window closed");
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

void App::drawDebugCell(const DRAWITEMSTRUCT& item) {
    const auto cell=std::find_if(debugUi.cells.begin(),debugUi.cells.end(),[&](const DebugCell& c){return c.window==item.hwndItem;});
    if(cell==debugUi.cells.end())return;
    const auto colors=debugSectionPalette(cell->section);
    const PaletteScope scope{*this,colors,debugSectionLight(cell->section),debugUi.contrast};
    const auto state=cell->state;
    // Segments show hover and press on the one that is not chosen, focus on the chosen one.
    const bool target=cell->kind!=Kind::segment||(state==State::focus?cell->segment==0:cell->segment==1);
    const bool hover=(target&&state==State::hover)||GetPropW(item.hwndItem,buttonHover)!=nullptr;
    const bool pressed=(target&&state==State::pressed)||(item.itemState&ODS_SELECTED)!=0;
    const bool focused=(target&&state==State::focus)||((item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
        !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS));
    const bool disabled=state==State::disabled;
    if(cell->kind==Kind::tile){
        const auto& row=rowsOf(debugUi.category)[static_cast<size_t>(cell->row)];
        auto tile=row.tile;
        tile.active=GetPropW(item.hwndItem,L"DesktopExtension.SettingOn")!=nullptr;
        tile.focused=focused;
        tile.disabled=disabled;
        if(tile.kind==ControlTile::Kind::connection)
            tile.status=tile.glyph==Glyph::bluetooth?(tile.active?L"オン":L"オフ"):tile.active?L"接続済み":L"未接続";
        const ControlBox box{0,0,row.size.cx,row.size.cy};
        std::vector<ui::Plate> plates;
        // The actions share one group in the panel.
        if(tile.kind==ControlTile::Kind::action)plates.push_back(controlPlate(box,ui::cardRadius,ControlVeil::group));
        addControlPlates(plates,box,tile.kind,hover);
        paintOnPlates(item.hDC,item.rcItem,item.rcItem,plates,[&](HDC dc,RECT r){drawControlTile(dc,r,tile);});
        return;
    }
    const auto background=cell->kind==Kind::nav?settingsPanel():cell->kind==Kind::bar||cell->kind==Kind::debug?colors.base:colors.card;
    ui::fill(item.hDC,item.rcItem,background);
    RECT cardBox=item.rcItem;
    InflateRect(&cardBox,-p(2),-p(2));
    const auto caption=windowText(item.hwndItem);
    int id=static_cast<int>(item.CtlID);
    if(cell->kind==Kind::nav)id=nav+1;
    if(cell->kind==Kind::bar)id=cell->module;
    const ButtonPaint paint{colors,item.hDC,item.hwndItem,item.rcItem,cardBox,caption,id,
        disabled?colors.quiet:colors.text,hover,pressed,focused,disabled};
    switch(cell->kind){
    case Kind::toggle:drawSettingToggle(paint);break;
    case Kind::nav:drawSettingsNavButton(paint,state==State::selected);break;
    case Kind::bar:{
        // The open module is the one the bar marks with the accent.
        const int shown=std::exchange(selectedModule,state==State::selected?cell->module:0);
        drawBarButton(paint);
        selectedModule=shown;
        break;
    }
    case Kind::debug:drawDebugButton(paint);break;
    default:drawSettingsBodyButton(paint);break;
    }
}

void App::paintDebugComponents(HWND hwnd) {
    PAINTSTRUCT ps{};
    const auto dc=BeginPaint(hwnd,&ps);
    RECT area{};GetClientRect(hwnd,&area);
    const auto c=palette();
    const int shift=-debugUi.componentsScroll;
    bufferedPaint(dc,area,[&](HDC out){
        ui::fill(out,area,c.base);
        const int right=area.right-p(24);
        ui::label(out,L"UI コンポーネント",{p(24),p(16)+shift,right,p(46)+shift},heading,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        ui::label(out,L"実際の描画コードで表示しています。トグル・セグメント・文字ボタン・ミュート・スライダーは操作できます（設定には影響しません）。",
            {p(24),p(100)+shift,right,p(116)+shift},smallFont,c.quiet,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        const auto& rows=rowsOf(debugUi.category);
        for(int section=0;section<sectionCount(debugUi.contrast);++section){
            const auto colors=debugSectionPalette(section);
            const PaletteScope scope{*this,colors,debugSectionLight(section),debugUi.contrast};
            const int top=p(headerHeight+section*(debugSectionHeight()+sectionGap))+shift;
            const RECT plate{p(12),top,area.right-p(12),top+p(debugSectionHeight())};
            ui::card(out,plate,p(14),colors.base,colors.line);
            const wchar_t* name=debugUi.contrast?L"ハイコントラスト":section==0?L"ライト":L"ダーク";
            ui::label(out,name,{p(24),top+p(8),p(24+nameWidth),top+p(32)},bold,colors.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            if(!rows.empty()){
                const auto columns=columnsOf(debugUi.category);
                for(size_t s=0;s<columns.states.size();++s){
                    const int x=p(24+nameWidth+static_cast<int>(s)*columns.width);
                    ui::label(out,stateNames[static_cast<size_t>(columns.states[s])],
                        {x,top+p(12),x+p(columns.width-10),top+p(32)},smallFont,colors.quiet,
                        DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
                }
                for(size_t r=0;r<rows.size();++r){
                    const int y=top+p(sectionHeader+rowTop(rows,r));
                    ui::label(out,rows[r].name,{p(24),y,p(24+nameWidth-8),y+p(rowExtent(rows[r]))},font,colors.text,
                        DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
                }
            }else if(debugUi.category==2){
                for(size_t i=0;i<glyphNames.size();++i){
                    const int x=p(24+static_cast<int>(i%glyphColumns)*glyphCell);
                    const int y=top+p(sectionHeader+static_cast<int>(i/glyphColumns)*glyphHeight);
                    const int size=p(24);
                    ui::icon(out,glyphNames[i].first,symbolAt(x+(p(glyphCell)-size)/2,y+p(4),size),colors.text);
                    ui::label(out,glyphNames[i].second,{x,y+p(34),x+p(glyphCell),y+p(54)},smallFont,colors.quiet,
                        DT_SINGLELINE|DT_CENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
                }
            }else if(debugUi.category==3){
                const auto face=ui::installedFace(appearanceFace());
                int y=top+p(sectionHeader);
                for(size_t i=0;i<typeNames.size();++i){
                    // The ramp as the appearance editor has it, so that an edit shows here too.
                    const auto style=typeStyle(i);
                    const int h=p(std::max(30,style.size+18));
                    const auto made=CreateFontW(-p(style.size),0,0,0,style.weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,
                        i+1==typeNames.size()?L"Cascadia Mono":face.c_str());
                    ui::label(out,typeNames[i],{p(24),y,p(180),y+h},smallFont,colors.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
                    ui::label(out,std::to_wstring(style.size)+L" DIP / "+std::to_wstring(style.weight),
                        {p(180),y,p(300),y+h},smallFont,colors.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
                    if(made){
                        ui::label(out,L"Luardex あいう アイウ 漢字 0123456789",{p(300),y,right,y+h},made,colors.text,
                            DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
                        DeleteObject(made);
                    }
                    y+=h;
                }
            }else{
                ui::label(out,std::wstring(categories[static_cast<size_t>(debugUi.category)])+
                    L"の部品は、パネルの描画を状態を受け取る関数に切り出す PR で追加します（未実装）。",
                    {p(24),top+p(sectionHeader),right,top+p(sectionHeader+40)},font,colors.quiet,DT_WORDBREAK|DT_NOPREFIX);
            }
        }
    });
    EndPaint(hwnd,&ps);
}

} // namespace dx
