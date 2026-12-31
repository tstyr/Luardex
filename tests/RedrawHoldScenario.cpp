// Controls made in a pane on screen paint themselves at once, before they have their place. RedrawHold stops that.
#include "app/redraw_hold.h"

#include <cstdio>
#include <cstdlib>

namespace {
using dx::RedrawHold;
int painted=0;

void require(bool condition,const char* message) {
    if(condition)return;
    std::fprintf(stderr,"%s\n",message);
    std::exit(1);
}

LRESULT CALLBACK pane(HWND window,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_DRAWITEM){++painted;return TRUE;}
    return DefWindowProcW(window,message,w,l);
}

// As a page of the settings makes a control: at the corner first, in its place when all are there.
HWND build(HWND parent) {
    HWND last{};
    for(int i=0;i<20;++i){
        last=CreateWindowExW(0,L"BUTTON",L"x",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,1,20,parent,nullptr,nullptr,nullptr);
        require(last!=nullptr,"a button could be made");
        SendMessageW(last,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
        SendMessageW(last,BM_SETSTATE,TRUE,0); // Paints outside WM_PAINT, as native controls do.
    }
    return last;
}
void clear(HWND parent) {
    while(const HWND child=GetWindow(parent,GW_CHILD))DestroyWindow(child);
    painted=0;
}
bool visible(HWND window) {return (GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE)!=0;}
}

int main() {
    WNDCLASSW type{};
    type.lpfnWndProc=pane;type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"RedrawHoldScenario";
    require(RegisterClassW(&type)!=0,"the class could be registered");
    const auto top=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED,type.lpszClassName,L"",WS_POPUP,
        0,0,200,100,nullptr,nullptr,type.hInstance,nullptr);
    require(top!=nullptr,"the window could be made");
    SetLayeredWindowAttributes(top,0,0,LWA_ALPHA); // On screen for Windows, not for anyone who looks.
    const auto body=CreateWindowExW(0,type.lpszClassName,L"",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,0,0,200,100,top,nullptr,
        type.hInstance,nullptr);
    require(body!=nullptr,"the pane could be made");
    ShowWindow(top,SW_SHOWNOACTIVATE);

    build(body);
    require(painted>0,"without the hold the controls paint while they are made: else this test shows nothing");
    clear(body);

    {
        RedrawHold hold(body);
        build(body);
        require(painted==0,"nothing paints while the page is made");
        hold.release();
        require(visible(body)&&painted==0,"the pane is on screen again and waits for the redraw of the caller");
        RedrawWindow(body,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        require(painted>0,"the controls paint afterwards");
        const int once=painted;
        hold.release();
        require(visible(body)&&painted==once,"a second release does nothing");
    }
    clear(body);

    {RedrawHold hold(body);require(!visible(body),"the pane is held");}
    require(visible(body),"leaving the block ends the hold, also after an exception");

    ShowWindow(body,SW_HIDE);
    {RedrawHold hold(body);}
    require(!visible(body),"a hidden pane is not shown by the hold");
    {RedrawHold none(nullptr);}
    {
        RedrawHold hold(body);
        DestroyWindow(body);
    }
    DestroyWindow(top);
    std::puts("redraw-hold: ok");
}
