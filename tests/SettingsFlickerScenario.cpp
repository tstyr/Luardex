// What keeps the settings from flickering, checked on real controls: nothing draws before it has its place or outside
// WM_PAINT, no control loses WS_VISIBLE on the way, and one repaint without erasing leaves no old pixel behind.
#include "app/redraw_hold.h"
#include "app/tool/settings_paint.h"

#include <commctrl.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
using namespace dx;
constexpr COLORREF ground=RGB(40,60,80);
constexpr COLORREF face=RGB(30,30,30),old=RGB(255,0,255); // The same as a COLORREF and as a pixel of a picture.
constexpr wchar_t paneClass[]=L"SettingsFlickerScenario";
constexpr UINT atOnce=RDW_INVALIDATE|RDW_FRAME|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW;

struct Counts {
    int paints{},draws{},outside{}; // outside: native drawing of a label that is not in its WM_PAINT.
    int unplaced{};                 // Drawn while a control still was where it is made.
    int hidden{};                   // WM_SETREDRAW, which takes WS_VISIBLE away.
} counts;
bool inPaint{};

void require(bool condition,const char* message) {
    if(condition)return;
    std::fprintf(stderr,"%s\n",message);
    std::exit(1);
}
HBRUSH brush(HDC dc,COLORREF color) {
    SetDCBrushColor(dc,color);
    return static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
}
void unplaced(HWND control) {
    RECT area{};
    GetClientRect(control,&area);
    if(area.right<=1)++counts.unplaced;
}

LRESULT CALLBACK pane(HWND window,UINT message,WPARAM w,LPARAM l) {
    switch(message){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        ++counts.paints;
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(window,&ps);
        FillRect(dc,&ps.rcPaint,brush(dc,ground));
        EndPaint(window,&ps);
        return 0;
    }
    case WM_MEASUREITEM:reinterpret_cast<MEASUREITEMSTRUCT*>(l)->itemHeight=20;return TRUE;
    case WM_DRAWITEM:{
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        ++counts.draws;
        unplaced(item.hwndItem);
        FillRect(item.hDC,&item.rcItem,brush(item.hDC,item.CtlType==ODT_LISTBOX?RGB(10,60,200):RGB(200,120,20)));
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:
        unplaced(reinterpret_cast<HWND>(l));
        if(message==WM_CTLCOLORSTATIC&&!inPaint)++counts.outside;
        SetTextColor(reinterpret_cast<HDC>(w),RGB(255,255,255));
        SetBkColor(reinterpret_cast<HDC>(w),face);
        return reinterpret_cast<LRESULT>(brush(reinterpret_cast<HDC>(w),face));
    }
    return DefWindowProcW(window,message,w,l);
}

enum class Text {native,held,stored};
Text textMode=Text::stored;
// As the skins of the settings: the label stores its text, the list erases only what no row covers.
LRESULT CALLBACK skin(HWND window,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR isList) {
    if(message==WM_NCDESTROY)RemoveWindowSubclass(window,skin,id);
    if(message==WM_SETREDRAW)++counts.hidden;
    if(message==WM_ERASEBKGND&&isList){eraseBelowRows(window,reinterpret_cast<HDC>(w));return 1;}
    if(message==WM_SETTEXT&&textMode==Text::stored)return storeControlText(window,reinterpret_cast<const wchar_t*>(l));
    if(message==WM_SETTEXT&&textMode==Text::held){ // What the label did before.
        SendMessageW(window,WM_SETREDRAW,FALSE,0);
        const auto result=DefSubclassProc(window,message,w,l);
        SendMessageW(window,WM_SETREDRAW,TRUE,0);
        InvalidateRect(window,nullptr,FALSE);
        return result;
    }
    if(message!=WM_PAINT)return DefSubclassProc(window,message,w,l);
    ++counts.paints;
    inPaint=true;
    const auto result=DefSubclassProc(window,message,w,l);
    inPaint=false;
    return result;
}

struct Image {
    int width{},height{};
    std::vector<DWORD> pixels;
    int count(DWORD color) const {return static_cast<int>(std::count(pixels.begin(),pixels.end(),color));}
    bool operator==(const Image&) const=default;
};
// As ui::Crossfade reads the window: the whole of it, with its controls.
Image capture(HWND window) {
    RECT bounds{};
    GetWindowRect(window,&bounds);
    Image image{bounds.right-bounds.left,bounds.bottom-bounds.top,{}};
    const auto source=GetDCEx(window,nullptr,DCX_WINDOW|DCX_CACHE);
    require(source!=nullptr,"the window could be read");
    const auto dc=CreateCompatibleDC(source);
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),image.width,-image.height,1,32,BI_RGB};
    void* data{};
    const auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
    require(bitmap&&data,"a picture could be made");
    const auto before=SelectObject(dc,bitmap);
    require(BitBlt(dc,0,0,image.width,image.height,source,0,0,SRCCOPY)!=FALSE,"the picture could be copied");
    GdiFlush();
    const auto* first=static_cast<const DWORD*>(data);
    image.pixels.assign(first,first+static_cast<size_t>(image.width)*image.height);
    for(auto& pixel:image.pixels)pixel&=0xffffff;
    SelectObject(dc,before);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(window,source);
    return image;
}
// Old pixels everywhere, over the controls as well.
void soil(HWND window) {
    const auto dc=GetDCEx(window,nullptr,DCX_WINDOW|DCX_CACHE);
    const RECT all{0,0,4000,4000};
    FillRect(dc,&all,brush(dc,old));
    ReleaseDC(window,dc);
    GdiFlush();
}
void pump(DWORD ms) {
    const auto end=GetTickCount64()+ms;
    MSG message{};
    do{
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
        Sleep(1);
    }while(GetTickCount64()<end);
}
bool visible(HWND window) {return (GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE)!=0;}

struct Window {
    HWND top{},body{},label{},button{},edit{},slider{},list{};
    std::array<HWND,5> controls() const {return {label,button,edit,slider,list};}
    void place(int y) const {
        ControlMoves moves(body);
        moves.add(label,10,y,150,20);
        moves.add(button,200,y,100,30);
        moves.add(edit,10,y+40,150,16);
        moves.add(slider,10,y+65,200,30);
        moves.add(list,10,y+100,200,100); // Three rows of 20: the rest of it is below them.
        require(moves.apply(),"the controls move together");
    }
};
Window make(bool composited) {
    Window w;
    w.top=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED|(composited?WS_EX_COMPOSITED:0),paneClass,L"",
        WS_POPUP|WS_CLIPCHILDREN,0,0,420,320,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    require(w.top!=nullptr,"the window could be made");
    SetLayeredWindowAttributes(w.top,0,0,LWA_ALPHA); // On screen for Windows, not for anyone who looks.
    require(SetWindowRgn(w.top,CreateRoundRectRgn(0,0,421,321,20,20),FALSE)!=0,"the window has round corners");
    ShowWindow(w.top,SW_SHOWNOACTIVATE);
    w.body=CreateWindowExW(WS_EX_CONTROLPARENT,paneClass,L"",WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,0,0,400,280,w.top,
        nullptr,GetModuleHandleW(nullptr),nullptr);
    require(w.body!=nullptr,"the pane could be made");
    return w;
}
// As App::child(): in the corner first.
HWND child(HWND parent,const wchar_t* type,const wchar_t* text,DWORD style,bool redraw=false) {
    const auto control=CreateWindowExW(0,type,text,WS_CHILD|WS_VISIBLE|style,0,0,1,1,parent,nullptr,nullptr,nullptr);
    require(control!=nullptr,"a control could be made");
    SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),redraw);
    return control;
}
void fill(Window& w) {
    w.label=child(w.body,L"STATIC",L"Label",SS_NOPREFIX);
    w.button=child(w.body,L"BUTTON",L"Button",BS_OWNERDRAW);
    w.edit=child(w.body,L"EDIT",L"Text",ES_AUTOHSCROLL);
    w.slider=child(w.body,TRACKBAR_CLASSW,L"Slider",TBS_NOTICKS);
    w.list=child(w.body,L"LISTBOX",L"List",WS_VSCROLL|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
    for(int i=0;i<3;++i)SendMessageW(w.list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"Row"));
    for(const auto control:w.controls())SetWindowSubclass(control,skin,1,control==w.list);
}
// As App::paintSettings().
void paint(const Window& w) {
    RedrawWindow(w.top,nullptr,nullptr,atOnce&~RDW_UPDATENOW);
    InvalidateRect(w.list,nullptr,TRUE);
    RedrawWindow(w.top,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
}

void building() {
    auto w=make(false);
    ShowWindow(w.body,SW_SHOWNA);
    counts={};
    const auto early=child(w.body,L"STATIC",L"x",SS_NOPREFIX,true);
    require(counts.unplaced>0,"in a pane on screen a control draws itself in the corner: else this test shows nothing");
    DestroyWindow(early);
    ShowWindow(w.body,SW_HIDE);
    RedrawWindow(w.top,nullptr,nullptr,atOnce);

    counts={};
    fill(w);
    w.place(10);
    require(!counts.draws&&!counts.paints&&!counts.unplaced,"nothing draws while a hidden page is made");
    SetWindowPos(w.body,nullptr,0,0,0,0,
        SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
    require(visible(w.body)&&!counts.draws&&!counts.paints,"showing the pane draws nothing by itself");
    paint(w);
    require(counts.draws>0&&!counts.unplaced,"every control draws first where it belongs");
    const auto built=capture(w.top);

    // Another page in the pane that stays on screen.
    counts={};
    {
        RedrawHold hold(w.body);
        for(const auto control:w.controls())DestroyWindow(control);
        fill(w);
        w.place(10);
        require(!counts.draws&&!counts.paints&&!counts.unplaced,"nothing draws while a held page is made again");
        require(capture(w.top)==built,"the last picture stays meanwhile");
    }
    paint(w);
    require(!counts.unplaced&&capture(w.top)==built,"the same page looks the same afterwards");
    DestroyWindow(w.top);
}

void texts() {
    auto w=make(false);
    fill(w);
    w.place(10);
    ShowWindow(w.body,SW_SHOWNA);
    const auto change=[&](Text mode) {
        textMode=Text::stored;
        SetWindowTextW(w.label,L"1");
        paint(w);
        const auto before=capture(w.top);
        textMode=mode;
        counts={};
        SetWindowTextW(w.label,L"A longer text");
        GdiFlush();
        wchar_t text[32]{};
        GetWindowTextW(w.label,text,32);
        require(std::wstring_view(text)==L"A longer text","the text is the new one at once");
        require(visible(w.label),"the label is still there");
        return capture(w.top)==before;
    };
    require(!change(Text::native)&&counts.outside>0,"the native label draws outside WM_PAINT: else this test shows nothing");
    change(Text::held);
    require(counts.hidden==2,"WM_SETREDRAW hides the label for a moment: else this test shows nothing");
    require(change(Text::stored),"a stored text is not drawn at once");
    require(!counts.outside&&!counts.paints&&!counts.hidden,"and neither hides the label nor draws outside WM_PAINT");
    require(GetUpdateRect(w.label,nullptr,FALSE)!=FALSE,"the label waits for its WM_PAINT");
    const auto before=capture(w.top);
    UpdateWindow(w.label);
    require(counts.paints==1&&!counts.outside&&capture(w.top)!=before,"which then draws the text");

    // The switch of a setting is a button whose name says its state.
    paint(w);
    counts={};
    SetWindowTextW(w.button,L"On");
    require(!counts.draws,"a stored name does not draw the button");
    textMode=Text::native;
    SetWindowTextW(w.button,L"Off");
    require(counts.draws==1,"the native button draws at once: else this test shows nothing");
    textMode=Text::stored;
    DestroyWindow(w.top);
}

void strips() {
    const RECT client{0,0,200,600};
    const auto is=[&](RECT strip,LONG top,LONG bottom) {return strip.top==top&&strip.bottom==bottom&&strip.right==200;};
    require(is(plateStrip(100,140,36,0,2,client),98,178),"the strip covers both places");
    require(is(plateStrip(140,100,36,0,2,client),98,178),"in either direction");
    require(is(plateStrip(100,140,36,50,2,client),48,128),"it follows the scrolled list");
    require(is(plateStrip(0,10,36,0,2,client),0,48),"it ends with the list");
    const auto unseen=plateStrip(700,710,36,0,2,client);
    require(IsRectEmpty(&unseen)!=FALSE,"out of sight nothing is drawn");

    // One step of the plate leaves the other rows alone.
    auto w=make(false);
    std::array<HWND,17> rows{};
    ControlMoves moves(w.body);
    for(size_t i=0;i<rows.size();++i)moves.add(rows[i]=child(w.body,L"BUTTON",L"x",BS_OWNERDRAW),0,static_cast<int>(i)*16,150,15);
    moves.apply();
    ShowWindow(w.body,SW_SHOWNA);
    RedrawWindow(w.top,nullptr,nullptr,atOnce);
    counts={};
    RECT area{};
    GetClientRect(w.body,&area);
    const auto strip=plateStrip(32,36,15,0,1,area);
    RedrawWindow(w.body,&strip,nullptr,atOnce&~RDW_FRAME);
    require(counts.draws>0&&counts.draws<=3,"a step of the plate draws only the rows it touches");
    DestroyWindow(w.top);
}

// The same window with and without WS_EX_COMPOSITED. The settings do without: on a layered window, which they are for
// their fade, it is correct but changes nothing that is seen, and every change paints more (Windows 11, 26300).
Image composition(bool composited) {
    auto w=make(composited);
    fill(w);
    w.place(10);
    ShowWindow(w.body,SW_SHOWNA);
    soil(w.top);
    paint(w);
    const auto first=capture(w.top);
    require(static_cast<size_t>(first.count(0))<first.pixels.size()/10,"the captured window is not empty");
    require(first.count(old)==0,"one repaint without erasing covers every old pixel");

    // Native lists count on WM_ERASEBKGND below their rows: without it something old stays.
    RECT below{};
    GetWindowRect(w.list,&below);
    MapWindowPoints(HWND_DESKTOP,w.top,reinterpret_cast<POINT*>(&below),2);
    const auto pixel=first.pixels[static_cast<size_t>(below.top+80)*first.width+below.left+20];
    require(pixel==face,"the list is filled below its rows");

    // Scrolled: all controls move in one step.
    w.place(30);
    require(capture(w.top)==first,"moving draws nothing");
    paint(w);
    const auto moved=capture(w.top);
    require(!(moved==first),"the page has moved");
    soil(w.top);
    paint(w);
    require(capture(w.top)==moved,"and left nothing behind");
    ControlMoves none(w.body);
    none.add(w.label,10,30,150,20);
    require(!none.apply(),"what is in its place is left alone");

    // Typing draws at once, natively; a full repaint has to agree with it.
    SendMessageW(w.edit,EM_SETSEL,0,-1);
    for(const wchar_t key:{L'W',L'W',L'i',L'\b',L'a'})SendMessageW(w.edit,WM_CHAR,key,0);
    SendMessageW(w.slider,TBM_SETPOS,FALSE,40);
    InvalidateRect(w.slider,nullptr,FALSE);
    pump(30);
    const auto typed=capture(w.top);
    paint(w);
    require(capture(w.top)==typed&&!(typed==moved),"the edit and the slider agree with a full repaint");

    counts={};
    pump(100);
    require(!counts.paints&&!counts.draws,"at rest nothing is painted");
    for(int i=0;i<20;++i){InvalidateRect(w.button,nullptr,FALSE);UpdateWindow(w.button);}
    pump(20);
    std::printf("%s: %d paints for 20 changes of a button\n",composited?"composited":"plain",counts.paints);
    DestroyWindow(w.top);
    return typed;
}
}

int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES|ICC_STANDARD_CLASSES};
    require(InitCommonControlsEx(&controls)!=FALSE,"the controls are there");
    WNDCLASSW type{};
    type.lpfnWndProc=pane;type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=paneClass;
    require(RegisterClassW(&type)!=0,"the class could be registered");
    building();
    texts();
    strips();
    require(composition(false)==composition(true),"both ways of painting give the same picture");
    std::puts("settings-flicker: ok");
}
