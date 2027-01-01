#include "app/app.h"
#include "app/accessibility.h"

// A field of a plugin's view: a line of text the user types. In a panel it is an EDIT control of the view. The window
// of a widget holds no controls and never becomes active, so that a small window with the control opens over the field
// while the user types in it. What is typed goes to the plugin alone; it is never logged.
namespace dx {
namespace {
constexpr wchar_t fieldClass[]=L"DesktopExtension.WidgetField";
constexpr UINT_PTR pauseTimer=1; // Of the window over a field, while a live one is typed in.
constexpr int textInset=10;      // DIP, between the edge of a field and its text.
constexpr wchar_t textWaiting[]=L"DesktopExtension.FieldTextWaiting"; // The plugin set a text during a composition.

// Edit controls may share an IME context. Only the focused control can use it as a fallback.
bool composingPluginField(HWND edit) {
    return (GetPropW(edit,launcherImeActive)||GetFocus()==edit)&&composingLauncherText(edit);
}
}

// The control draws the empty field itself: the native cue is too faint on a dark one. A disabled one, too: the native
// drawing takes the system's gray for its text, whatever colour the parent sets.
LRESULT CALLBACK App::fieldSkin(HWND edit,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(msg==WM_GETOBJECT&&!app.exiting){
        const auto name=[&app](HWND field){
            const auto [node,filling]=app.viewField(field);
            return node&&node->type==ViewType::field?node->text:std::wstring{};
        };
        if(const auto answer=answerEdit(edit,w,l,name))return *answer;
    }
    if(msg==WM_PAINT&&(!GetWindowTextLengthW(edit)||!IsWindowEnabled(edit))){
        std::array<wchar_t,luardex::wire::placeholderUnits+1> hint{};
        SendMessageW(edit,EM_GETCUEBANNER,reinterpret_cast<WPARAM>(hint.data()),static_cast<LPARAM>(hint.size()));
        const auto typed=windowText(edit);
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(edit,&ps);
        RECT area{};
        GetClientRect(edit,&area);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            // The parent sets the colours, as for the native drawing.
            const auto brush=reinterpret_cast<HBRUSH>(SendMessageW(GetParent(edit),WM_CTLCOLOREDIT,
                reinterpret_cast<WPARAM>(out),reinterpret_cast<LPARAM>(edit)));
            const COLORREF face=GetBkColor(out),ink=GetTextColor(out);
            FillRect(out,&area,brush);
            if(composingPluginField(edit))return;
            RECT text=area;
            text.left+=LOWORD(SendMessageW(edit,EM_GETMARGINS,0,0));
            // Nothing is sent from here on.
            std::optional<DeskScale> scale;
            if(edit==app.widgetUi.field.edit)scale.emplace(app,*app.widgetUi.field.widget);
            if(typed.empty())app.drawFieldHint(out,hint.data(),text,ink,face);
            else ui::label(out,typed,text,app.editFont,ink,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        });
        EndPaint(edit,&ps);
        return 0;
    }
    if(msg==WM_IME_STARTCOMPOSITION||msg==WM_IME_ENDCOMPOSITION){
        if(msg==WM_IME_STARTCOMPOSITION)app.beginFieldComposition(edit); // Before anything is written.
        const auto result=composeOverCue(edit,msg,w,l);
        if(msg==WM_IME_ENDCOMPOSITION)PostMessageW(edit,fieldComposed,0,0); // After the characters it leaves behind.
        return result;
    }
    if(msg==fieldComposed){app.settleField(edit);return 0;}
    if(app.widgetFieldKey(edit,msg,w,l))return 0;
    if(msg==WM_NCDESTROY){
        RemovePropW(edit,launcherImeActive);
        RemovePropW(edit,textWaiting);
        nameControl(edit,{});
        RemoveWindowSubclass(edit,fieldSkin,key);
    }
    return DefSubclassProc(edit,msg,w,l);
}

COLORREF App::fieldFace(bool enabled) const {
    const auto c=palette();
    return enabled?c.raised:ui::mix(c.base,c.raised,.5); // As a button.
}
void App::drawFieldFace(HDC dc,RECT face,bool enabled,bool focused) const {
    const auto c=palette();
    ui::card(dc,face,p(ui::controlRadius),fieldFace(enabled),focused?c.focus:highContrast()?c.line:CLR_INVALID);
}
void App::drawFieldHint(HDC dc,std::wstring_view hint,RECT area,COLORREF ink,COLORREF face) const {
    surfaceText(dc,hint,area,font,ui::readable(ui::mix(ink,face,.4),ink,face));
}
// The control is one line tall; the rest of the field is drawn around it.
RECT App::fieldLine(RECT face) const {
    int line=p(20);
    if(const auto dc=GetDC(nullptr)){
        const auto previous=SelectObject(dc,editFont);
        TEXTMETRICW metrics{};
        if(GetTextMetricsW(dc,&metrics)&&metrics.tmHeight)line=metrics.tmHeight;
        SelectObject(dc,previous);
        ReleaseDC(nullptr,dc);
    }
    const int top=face.top+std::max(0,(static_cast<int>(height(face))-line)/2);
    const int left=std::min<int>(face.left+p(textInset),face.right),right=std::max<int>(left,face.right-p(textInset));
    return {left,top,right,std::min<LONG>(top+line,face.bottom)};
}
LRESULT App::fieldColors(HDC dc,HWND edit) const {
    const auto c=palette();
    const bool enabled=IsWindowEnabled(edit)!=FALSE;
    const COLORREF face=fieldFace(enabled);
    SetTextColor(dc,enabled?c.text:ui::readable(c.quiet,c.text,face));
    SetBkColor(dc,face);
    SetDCBrushColor(dc,face);
    return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
}
HWND App::createField(HWND parent,const ViewNode& node,int id) {
    const auto edit=child(parent,L"EDIT",node.typed.c_str(),id,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    if(!edit){log(L"Plugin field could not be created");return nullptr;}
    SendMessageW(edit,EM_LIMITTEXT,luardex::wire::fieldUnits,0);
    SetWindowSubclass(edit,fieldSkin,0,reinterpret_cast<DWORD_PTR>(this));
    updateField(edit,node,editFont);
    return edit;
}
void App::updateField(HWND edit,const ViewNode& node,HFONT face) {
    SendMessageW(edit,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(node.hint.c_str()));
    SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(face),FALSE);
    nameControl(edit,node.text);
}
// What it holds, as a plugin may be given it: a tab can be pasted.
std::wstring App::fieldText(HWND edit) {
    auto text=windowText(edit);
    for(auto& each:text)if(each<32||each==127)each=L' ';
    return text;
}

void App::showTyped(HWND edit,const std::wstring& text,bool& filling) {
    if(fieldText(edit)==text){RemovePropW(edit,textWaiting);return;}
    // Setting it moves the caret, and would end a composition.
    if(composingPluginField(edit)){SetPropW(edit,textWaiting,reinterpret_cast<HANDLE>(1));return;}
    RemovePropW(edit,textWaiting);
    filling=true;
    SetWindowTextW(edit,text.c_str());
    filling=false;
}
void App::fieldTyped(HWND edit) {
    RemovePropW(edit,textWaiting); // What the user typed since takes the place of it.
}
std::pair<const ViewNode*,bool*> App::viewField(HWND edit) {
    if(edit==widgetUi.field.edit&&widgetUi.field.widget)
        return {viewPart(widgetUi.field.widget->view,widgetUi.field.id),&widgetUi.field.filling};
    for(auto* pane:{&pluginPane,&debugUi.viewPane}){
        const auto at=std::find(pane->controls.begin(),pane->controls.end(),edit);
        if(!pane->window||at==pane->controls.end())continue;
        const auto index=static_cast<size_t>(at-pane->controls.begin());
        if(index<pane->layout.parts.size())return {pane->layout.parts[index].node,&pane->filling};
    }
    return {};
}
void App::settleField(HWND edit) {
    if(composingLauncherText(edit))return; // The next one has begun.
    const auto [node,filling]=viewField(edit);
    if(!node||node->type!=ViewType::field)return;
    if(GetPropW(edit,textWaiting))showTyped(edit,node->typed,*filling);
    else if(fieldText(edit)!=node->typed) // Taken back without a word: as if typed.
        SendMessageW(GetParent(edit),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(edit),EN_CHANGE),reinterpret_cast<LPARAM>(edit));
}

bool App::pressedInputMethod(POINT at) const {
    const HWND edit=GetFocus();
    if(!pluginPane.window||typedField(pluginPane).empty())return false;
    const HWND window=GetAncestor(WindowFromPoint(at),GA_ROOT);
    if(!window)return false;
    if(window==ImmGetDefaultIMEWnd(edit)||(GetClassLongPtrW(window,GCL_STYLE)&CS_IME))return true;
    std::array<wchar_t,64> name{};
    GetClassNameW(window,name.data(),static_cast<int>(name.size()));
    for(const auto* known:{L"IME",L"MSCTFIME UI"})if(!lstrcmpiW(name.data(),known))return true;
    // The input panel of Windows (emoji, touch keyboard, candidates) is a program of its own.
    DWORD owner{};
    GetWindowThreadProcessId(window,&owner);
    const winrt::handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,owner)};
    std::array<wchar_t,MAX_PATH> program{},windows{};
    DWORD size=static_cast<DWORD>(program.size());
    if(!process||!QueryFullProcessImageNameW(process.get(),0,program.data(),&size)||
        !GetSystemWindowsDirectoryW(windows.data(),static_cast<UINT>(windows.size())))return false;
    const std::wstring path=program.data(),apps=std::wstring(windows.data())+L"\\SystemApps\\";
    constexpr std::wstring_view panel=L"\\TextInputHost.exe";
    return path.size()>apps.size()+panel.size()&&!_wcsnicmp(path.c_str(),apps.c_str(),apps.size())&&
        !_wcsicmp(path.c_str()+path.size()-panel.size(),panel.data());
}

void App::openWidgetField(DeskWidget& widget,ViewNode node) {
    closeWidgetField();
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};
        type.hInstance=instance();
        type.lpszClassName=fieldClass;
        type.lpfnWndProc=widgetFieldProc;
        type.hCursor=LoadCursorW(nullptr,IDC_IBEAM);
        if(!RegisterClassW(&type)){log(L"Widget field class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        classReady=true;
    }
    const auto previous=GetForegroundWindow();
    // Not owned by the widget: activating it would bring the desktop that owns the widget forward, too.
    const auto window=CreateWindowExW(WS_EX_TOOLWINDOW|(widgetUi.backdrop?WS_EX_TOPMOST:0),fieldClass,node.text.c_str(),WS_POPUP|WS_CLIPCHILDREN,
        0,0,1,1,nullptr,nullptr,instance(),this);
    if(!window){log(L"Widget field window could not be created");return;}
    widgetUi.field={window,nullptr,&widget,node.id,previous,node.typed};
    widgetUi.field.edit=createField(window,node,1);
    if(!widgetUi.field.edit){closeWidgetField();return;}
    placeWidgetField();
    if(!widgetUi.field.window)return;
    ShowWindow(window,SW_SHOWNORMAL);
    SetForegroundWindow(window);
    if(widgetUi.field.window!=window)return;
    // Without the keyboard it would stay open with nothing to close it.
    if(GetForegroundWindow()!=window){log(L"Widget field did not get the keyboard");closeWidgetField();return;}
    SetFocus(widgetUi.field.edit);
    SendMessageW(widgetUi.field.edit,EM_SETSEL,static_cast<WPARAM>(GetWindowTextLengthW(widgetUi.field.edit)),-1);
}

std::optional<WidgetFieldPlace> App::widgetFieldPlace() {
    const auto& widget=*widgetUi.field.widget;
    const auto part=std::find_if(widget.layout.parts.begin(),widget.layout.parts.end(),[&](const ViewPlacement& each){
        return each.node->type==ViewType::field&&each.node->id==widgetUi.field.id;});
    if(!widget.window||part==widget.layout.parts.end()||part->node->disabled)return std::nullopt;
    RECT client{};
    GetClientRect(widget.window,&client);
    WidgetFieldPlace place;
    { // Only sizes: a window must not be sent anything under another scale.
        const DeskScale scale(*this,widget);
        place.face=part->box;
        place.face.top+=viewMetrics().caption;
        OffsetRect(&place.face,p(widgetPadding),p(widgetPadding));
        if(!IntersectRect(&place.face,&place.face,&client))return std::nullopt;
        place.line=fieldLine({0,0,width(place.face),height(place.face)});
        place.radius=p(ui::controlRadius);
        GetObjectW(editFont,sizeof(place.font),&place.font);
    }
    MapWindowPoints(widget.window,nullptr,reinterpret_cast<POINT*>(&place.face),2);
    return place;
}

// Over its field, wherever a new view or a new place of the widget has put that.
void App::placeWidgetField() {
    if(!widgetUi.field.window)return;
    const auto place=widgetFieldPlace();
    const auto* node=viewPart(widgetUi.field.widget->view,widgetUi.field.id);
    if(!place||!node){closeWidgetField();return;}
    showTyped(widgetUi.field.edit,node->typed,widgetUi.field.filling);
    LOGFONTW used{};
    if(widgetUi.field.font)GetObjectW(widgetUi.field.font,sizeof(used),&used);
    const HFONT replaced=widgetUi.field.font;
    const bool renewed=!replaced||std::memcmp(&used,&place->font,sizeof(used));
    if(renewed)if(const HFONT made=CreateFontIndirectW(&place->font))widgetUi.field.font=made;
    updateField(widgetUi.field.edit,*node,widgetUi.field.font);
    if(replaced&&replaced!=widgetUi.field.font)DeleteObject(replaced);
    const RECT &face=place->face,&line=place->line;
    SetWindowPos(widgetUi.field.window,nullptr,face.left,face.top,width(face),height(face),SWP_NOZORDER|SWP_NOACTIVATE);
    crop(widgetUi.field.window,width(face),height(face),place->radius);
    SetWindowPos(widgetUi.field.edit,nullptr,line.left,line.top,width(line),height(line),SWP_NOZORDER|SWP_NOACTIVATE);
    InvalidateRect(widgetUi.field.window,nullptr,TRUE);
}

// What was typed stays in the field as a draft. The plugin of a live field is still told the last of it.
void App::closeWidgetField() {
    auto closing=std::exchange(widgetUi.field,{}); // First: closing the window sends it messages.
    if(!closing.window)return;
    // The keyboard goes back to where it was, unless the user has already taken it elsewhere.
    if(GetForegroundWindow()==closing.window&&IsWindow(closing.previous))SetForegroundWindow(closing.previous);
    // Asked after that, which can end a composition, and while the control is still there.
    const bool composing=composingLauncherText(closing.edit);
    DestroyWindow(closing.window);
    if(closing.font)DeleteObject(closing.font);
    if(auto text=closing.live.leave(composing))giveDeskWidget(*closing.widget,std::move(*text));
    if(closing.widget->window)InvalidateRect(closing.widget->window,nullptr,FALSE);
}
// Enter gives the text to the plugin; Esc puts back what the field held when it was opened.
void App::finishWidgetField(bool enter) {
    if(!widgetUi.field.window)return;
    auto& widget=*widgetUi.field.widget;
    PluginPanelInput input;
    input.id=widgetUi.field.id;
    input.text=fieldText(widgetUi.field.edit);
    input.committed=enter;
    const auto opened=widgetUi.field.opened;
    const bool typed=widgetUi.field.typed;
    widgetUi.field.live.drop(); // What is sent below takes its place.
    closeWidgetField();
    auto* part=const_cast<ViewNode*>(viewPart(widget.view,input.id));
    if(!part||part->type!=ViewType::field)return;
    if(enter){
        const auto id=input.id;
        part->typed=*input.text;
        if(giveDeskWidget(widget,std::move(input)))widget.drafts.erase(id); // Not taken: the draft stays.
    }else if(typed){
        typeInField(*part,widget.drafts,opened);
        input.text=opened;
        // The plugin of a live field may have been given some of what is taken back.
        if(part->live)giveDeskWidget(widget,std::move(input));
    }
    if(widget.window)InvalidateRect(widget.window,nullptr,FALSE);
}

bool App::widgetFieldKey(HWND edit,UINT msg,WPARAM w,LPARAM l) {
    if(edit!=widgetUi.field.edit)return false;
    if(msg==WM_CHAR)return w==L'\r'||w==L'\t'||w==VK_ESCAPE; // They would only beep.
    if(msg!=WM_KEYDOWN||(w!=VK_RETURN&&w!=VK_ESCAPE)||composingLauncherText(edit))return false;
    if(!(l&(1LL<<30)))finishWidgetField(w==VK_RETURN);
    return true;
}

LRESULT CALLBACK App::widgetFieldProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    return self&&hwnd==self->widgetUi.field.window?self->widgetFieldMessage(hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}

LRESULT App::widgetFieldMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    const auto edit=widgetUi.field.edit;
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            const DeskScale scale(*this,*widgetUi.field.widget);
            ui::fill(out,client,fieldFace(true));
            drawFieldFace(out,client,true,true);
        });
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_CTLCOLOREDIT:return fieldColors(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    case WM_SETFOCUS:if(edit)SetFocus(edit);return 0;
    case WM_LBUTTONDOWN:SetFocus(edit);return 0; // Beside the text.
    case WM_ACTIVATE: // Another place was pressed. Posted: the change of the active window is still under way.
        if(LOWORD(w)!=WA_INACTIVE)break;
        PostMessageW(hwnd,WM_CLOSE,0,0);
        return 0;
    case WM_CLOSE:closeWidgetField();return 0;
    case WM_COMMAND:{
        if(HIWORD(w)!=EN_CHANGE||widgetUi.field.filling||!edit)return 0;
        auto& widget=*widgetUi.field.widget;
        auto* part=const_cast<ViewNode*>(viewPart(widget.view,widgetUi.field.id));
        if(!part||part->type!=ViewType::field)return 0;
        fieldTyped(edit);
        typeInField(*part,widget.drafts,fieldText(edit));
        widgetUi.field.typed=true;
        if(part->live){
            widgetUi.field.live.typed(part->id,part->typed);
            SetTimer(hwnd,pauseTimer,fieldPause,nullptr);
        }
        return 0;
    }
    case WM_TIMER:{
        if(w!=pauseTimer||composingLauncherText(edit))return 0; // Asked again until the composition ends.
        KillTimer(hwnd,pauseTimer);
        if(auto text=widgetUi.field.live.take())giveDeskWidget(*widgetUi.field.widget,std::move(*text));
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
