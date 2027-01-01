#include "app/app.h"
#include "../../../sdk/cpp/luardex_view.h"

// The plugin part window of the debug menu: every part a plugin view can hold, drawn and operated as a
// plugin's would be. The view is built and read by the same code as a plugin's answer.
namespace dx {
namespace {
constexpr wchar_t viewsClass[]=L"DesktopExtension.DebugViews";
constexpr int contrastId=10;
constexpr int barHeight=48;
}

void App::rebuildDebugViews() {
    luardex::View view;
    view.text(L"プラグインの画面部品",L"title").label(L"プラグインが宣言し、本体が描きます。");
    auto state=view.row();
    state.icon(L'\uE9D9').text(L"状態",L"strong").badge(L"新着",L"accent").badge(L"注意",L"warning")
        .badge(L"失敗",L"danger").badge(L"下書き");
    auto numbers=view.card();
    numbers.progress(debugUi.viewLevel/100,L"音量").number(debugUi.viewLevel,L"%");
    numbers.slider(L"level",L"音量",debugUi.viewLevel,0,100,5);
    numbers.slider(L"interval",L"更新の間隔（秒）",debugUi.viewSeconds,5,95,10);
    numbers.toggle(L"sync",L"自動で同期する",debugUi.viewOn);
    numbers.toggle(L"locked",L"変更できない項目",false,true);
    auto media=view.row();
    media.image(L"media.artwork",64,L"再生中の曲の画像")
        .field(L"entry",L"入力（Enter で確定）",debugUi.viewTyped,L"入力して Enter",true).field(L"shut",L"無効な入力",L"変更できません",{},false,true);
    std::vector<luardex::Cell> days{{L"日",L"danger"},{L"月"},{L"火"},{L"水"},{L"木"},{L"金"},{L"土",L"warning"},{},{}};
    for(int day=1;day<=30;++day)days.push_back({std::to_wstring(day),day==17?L"accent":L"",day==17});
    auto figures=view.card();
    figures.grid(7,days).chart({.2,.35,.3,.6,.55,.8,.4,debugUi.viewLevel/100},L"推移",{},64)
        .chart({0,1,.5,.75},{},L"#20C060",24);
    view.separator();
    auto group=view.group(L"ファイル");
    group.list(L"files",L"ファイル",{{L"notes",L"メモ.txt",L"1 KB",L'\uE8A5'},{L"photo",L"写真.png",L"2 MB",L'\uEB9F'},
        {L"music",L"曲.flac",L"31 MB",L'\uE8D6'},{L"sheet",L"表.csv",L"4 KB",L'\uE80A'},{L"book",L"本.pdf",L"3 MB",L'\uE736'},
        {L"clip",L"動画.mp4",L"88 MB",L'\uE714'},{L"more",L"長い名前のファイルは末尾を省略して表示します.txt",L"9 KB"}},
        debugUi.viewChosen);
    auto actions=view.row();
    actions.button(L"reload",L"更新",L'\uE72C').button(L"reset",L"初期値に戻す").button(L"off",L"無効",0,true);
    if(!debugUi.viewNote.empty())view.label(debugUi.viewNote);
    view.spacer(4).text(L"長い本文は折り返します。表示面の幅に収まらない内容は、画面内でスクロールして読みます。");
    std::wstring error;
    if(auto root=parsePluginView(view.result(),error))showView(debugUi.viewPane,std::move(*root));
    else log(L"Debug plugin view refused: "+error);
}

void App::showDebugViews() {
    if(!debugMenuShown())return;
    if(debugUi.views){
        ShowWindow(debugUi.views,SW_SHOWNORMAL);
        SetForegroundWindow(debugUi.views);
        return;
    }
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};type.hInstance=instance();type.lpszClassName=viewsClass;type.lpfnWndProc=debugViewsProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);type.hIcon=LoadIconW(instance(),MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&type)){log(L"Debug view window class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        classReady=true;
    }
    const DWORD style=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
    debugUi.views=CreateWindowExW(WS_EX_CONTROLPARENT,viewsClass,L"Luardex プラグインの画面部品",style,
        screen.rcWork.left+p(100),screen.rcWork.top+p(60),p(440),
        std::min(p(720),static_cast<int>(height(screen.rcWork))-p(80)),nullptr,nullptr,instance(),this);
    if(!debugUi.views){log(L"Debug view window could not be created");return;}
    const BOOL dark=!lightTheme();
    DwmSetWindowAttribute(debugUi.views,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    child(debugUi.views,L"BUTTON",L"高コントラストの描画 オフ",contrastId,12,8,240,32,BS_OWNERDRAW|WS_TABSTOP);
    debugUi.viewContrast=false;
    debugUi.viewPane={};
    debugUi.viewPane.act=[this](const ViewEvent& event){
        // Stands in for the plugin: it records what happened and answers with a new view.
        if(event.id==L"level"&&event.number)debugUi.viewLevel=*event.number;
        else if(event.id==L"interval"&&event.number)debugUi.viewSeconds=*event.number;
        else if(event.id==L"sync"&&event.on)debugUi.viewOn=*event.on;
        else if(event.id==L"files")debugUi.viewChosen=event.item;
        else if(event.id==L"reset"){debugUi.viewLevel=40;debugUi.viewSeconds=15;debugUi.viewOn=true;debugUi.viewChosen=L"notes";}
        debugUi.viewNote=L"最後の操作: "+event.id+(event.number?L" = "+std::to_wstring(std::lround(*event.number)):
            event.on?std::wstring(*event.on?L" = オン":L" = オフ"):
            event.text?(event.committed?L" 確定 ":L" 入力中 ")+std::to_wstring(event.text->size())+L" 文字":
            event.item.empty()?std::wstring{}:L" = "+event.item);
        if(event.text&&event.committed)debugUi.viewTyped=*event.text;
        rebuildDebugViews();
    };
    RECT client{};GetClientRect(debugUi.views,&client);
    client.top=p(barHeight);
    if(!createViewPane(debugUi.viewPane,debugUi.views,client)){DestroyWindow(debugUi.views);return;}
    debugUi.viewNote.clear();
    rebuildDebugViews();
    ShowWindow(debugUi.views,SW_SHOWNORMAL);
    SetForegroundWindow(debugUi.views);
    log(L"Debug view window opened");
}

LRESULT CALLBACK App::debugViewsProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!self)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_SIZE:
        if(const auto pane=self->debugUi.viewPane.window)
            SetWindowPos(pane,nullptr,0,self->p(barHeight),LOWORD(l),std::max(0,HIWORD(l)-self->p(barHeight)),
                SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    case WM_ERASEBKGND:{
        RECT client{};GetClientRect(hwnd,&client);
        ui::fill(reinterpret_cast<HDC>(w),client,self->palette().base);
        return 1;
    }
    case WM_DRAWITEM:{
        // The preview switch is drawn as a toggle of a view is, so that it reads in either theme.
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if(item.CtlID!=contrastId)break;
        ViewNode node;
        node.type=ViewType::toggle;node.text=L"高コントラストの描画";node.on=self->debugUi.viewContrast;
        ViewPartState state;
        state.pressed=(item.itemState&ODS_SELECTED)!=0;
        state.focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT);
        ui::fill(item.hDC,item.rcItem,self->palette().base);
        self->drawViewPart(item.hDC,node,item.rcItem,state);
        return TRUE;
    }
    case WM_COMMAND:
        if(LOWORD(w)==IDCANCEL){DestroyWindow(hwnd);return 0;}
        if(LOWORD(w)==contrastId&&HIWORD(w)==BN_CLICKED){
            self->debugUi.viewContrast=!self->debugUi.viewContrast;
            SetDlgItemTextW(hwnd,contrastId,self->debugUi.viewContrast?L"高コントラストの描画 オン":L"高コントラストの描画 オフ");
            self->debugUi.viewPane.contrast=self->debugUi.viewContrast;
            if(self->debugUi.viewPane.window)
                RedrawWindow(self->debugUi.viewPane.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
        return 0;
    case WM_DESTROY:
        self->debugUi.views=nullptr;
        log(L"Debug view window closed");
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
