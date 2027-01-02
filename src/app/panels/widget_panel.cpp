// The panel beside the arranging bar, for the selected widget. One page shows how it looks: a built-in one has a sample
// of each of its sizes, drawn as the widget itself is. The other has its place in numbers, and what lines it up. A choice
// is one step that the bar can undo, and is kept or cancelled with it. The last page adds widgets.

#include "app/app.h"
#include "app/accessibility.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/widget_place.h"

namespace dx {
namespace {
constexpr wchar_t lookPanelClass[]=L"DesktopExtension.WidgetPanel";
constexpr int tabFirst=10,styleFirst=20,givenSizeFirst=25,sizeFirst=30,fieldFirst=40,cornerFirst=50,edgeFirst=60,panelDisplay=70,panelSettings=71,
    panelCopy=72,panelRemove=73,panelStack=74,stackFirst=75,panelMediaAlign=78,panelMediaAlbum=79,addFirst=80,offerFirst=90,designFirst=100;
static_assert(styleFirst+static_cast<int>(pluginWidgetChoices)<=givenSizeFirst&&
    givenSizeFirst+static_cast<int>(pluginWidgetChoices)<=sizeFirst&&offerFirst+7<=designFirst);
enum PanelPage { looksPage,placePage,addPage };
enum PanelField { fieldX,fieldY,fieldWide,fieldHigh,fieldOpacity };
constexpr int panelWide=356,panelHigh=650,panelPad=16,panelGap=4; // DIP, as below.
constexpr int rowHigh=32,captionHigh=20,tabTop=46,contentTop=88;
constexpr int styleBlockH=captionHigh+rowHigh+8;
constexpr int sampleTop=contentTop+styleBlockH+captionHigh+2;
constexpr int sampleWide=158,sampleHigh=150,sampleGap=8,sampleCaption=26;
constexpr int sampleScale=36; // Percent.
constexpr int fieldCaption=34;
constexpr int footerTop=panelHigh-panelPad-rowHigh,addTop=contentTop+captionHigh+2,
    offerTop=addTop+2*(rowHigh+panelGap)+10+captionHigh+2;
constexpr size_t offerLimit=7;
constexpr std::array tabNames{L"見た目",L"詳細",L"追加"};
constexpr std::array styleNames{L"ダーク",L"ライト",L"アクセント"};
constexpr std::array designNames{L"カード",L"カバー"};
constexpr std::array sizeNames{L"標準",L"小",L"中",L"大"};
constexpr std::array addNames{L"日付・時計",L"天気",L"システム情報",L"メディア"}; // As BuiltInWidget.
constexpr std::array cornerNames{L"左下",L"右下",L"左上",L"右上"}; // As the settings keep them.
constexpr std::array edgeNames{L"左",L"左右の中央",L"右",L"上",L"上下の中央",L"下"}; // As WidgetEdge.
constexpr std::array stackNames{L"前へ",L"次へ",L"スタック解除"};
constexpr std::array fieldCaptions{L"横",L"縦",L"幅",L"高さ",L"%"};
constexpr std::array fieldNames{L"左からの位置",L"上からの位置",L"幅",L"高さ",L"不透明度"};

// The rows of the page with the numbers, from the top. Those a widget has no use for leave no gap.
struct PlaceRows { int place{},size{},edges{},opacity{},display{},stack{},media{},settings{}; };
PlaceRows placeRows(bool builtIn,bool displays,bool settings,bool media) {
    PlaceRows rows;
    int top=contentTop;
    const auto take=[&](int& row,int lines=1){ row=top+captionHigh+2; top=row+lines*(rowHigh+panelGap)+6; };
    take(rows.place);take(rows.size);take(rows.edges,2);
    if(builtIn)take(rows.opacity);
    if(displays)take(rows.display);
    take(rows.stack);
    if(media)take(rows.media);
    if(settings)rows.settings=footerTop-rowHigh-panelGap;
    return rows;
}
bool within(int id,int first,size_t count) { return id>=first&&id<first+static_cast<int>(count); }
}

const PluginWidget* App::selectedDeclaration() {
    const auto* widget=selectedWidget();
    if(!widget||widget->builtIn()||!widgetUi.deskPlugins)return nullptr;
    for(const auto& found:*widgetUi.deskPlugins)if(found.manifest&&found.manifest->id==widget->plugin)
        return found.manifest->widget(widget->widget);
    return nullptr;
}

// What the settings have for the selected widget besides what is arranged here.
bool App::widgetHasSettings() {
    const auto* widget=selectedWidget();
    if(!widget)return false;
    if(const auto* draft=widget->builtIn()?draftOf(*widget):nullptr)
        return draft->kind==BuiltInWidget::weather||draft->kind==BuiltInWidget::media;
    const auto* declared=selectedDeclaration();
    return declared&&declared->settings;
}

// Keeps what was arranged first: the settings window would end the arranging.
void App::openWidgetSettings() {
    const auto* widget=selectedWidget();
    if(!widget||!widgetHasSettings())return;
    const auto plugin=widget->plugin,name=widget->widget;
    const auto* draft=widget->builtIn()?draftOf(*widget):nullptr;
    const bool mediaKind=draft&&draft->kind==BuiltInWidget::media;
    finishWidgetArrange(true);
    if(plugin.empty())page=mediaKind?mediaPage:weatherPage;
    else{
        page=pluginsPage;pluginPage.editId=plugin;pluginPage.editWidget=name;
        // What was typed there before could leave this plugin out. The box may still be on screen with those words.
        if(pluginSettingsOpen()&&pluginFilterEdit)SetWindowTextW(pluginFilterEdit,L"");
        pluginPage.filter.clear();pluginPage.filterDraft.reset();
    }
    showTool(Tool::settings);
    if(plugin.empty())return;
    if(const auto control=GetDlgItem(settingsBody.window,setting+pluginValue))SetFocus(control);
}

void App::toggleWidgetPanel() {
    if(!widgetUi.toolbar)return;
    if(widgetUi.panel){DestroyWindow(widgetUi.panel);return;}
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};
        type.hInstance=instance();
        type.lpszClassName=lookPanelClass;
        type.lpfnWndProc=widgetPanelProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"Widget panel class unavailable");return;}
        classReady=true;
    }
    // Owned by the bar: it stays above it and goes with it.
    widgetUi.panel=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,lookPanelClass,uiText(L"ウィジェットの編集").c_str(),
        WS_POPUP|WS_CLIPCHILDREN,0,0,0,0,widgetUi.toolbar,nullptr,instance(),this);
    if(!widgetUi.panel){log(L"Widget panel could not be created");return;}
    const auto add=[&](const wchar_t* name,int id,bool first){
        const auto control=button(widgetUi.panel,uiText(name).c_str(),id,0,0,0);
        if(control&&first)SetWindowLongPtrW(control,GWL_STYLE,GetWindowLongPtrW(control,GWL_STYLE)|WS_GROUP);
    };
    for(size_t i=0;i<tabNames.size();++i)add(tabNames[i],tabFirst+static_cast<int>(i),!i);
    for(size_t i=0;i<pluginWidgetChoices;++i)add(i<styleNames.size()?styleNames[i]:L"",styleFirst+static_cast<int>(i),!i);
    for(size_t i=0;i<designNames.size();++i)add(designNames[i],designFirst+static_cast<int>(i),!i);
    for(size_t i=0;i<pluginWidgetChoices;++i)add(L"",givenSizeFirst+static_cast<int>(i),!i);
    for(size_t i=0;i<sizeNames.size();++i)add(sizeNames[i],sizeFirst+static_cast<int>(i),!i);
    const auto field=[&](PanelField which){
        const auto edit=child(widgetUi.panel,L"EDIT",L"",fieldFirst+which,0,0,1,1,WS_TABSTOP|WS_GROUP|ES_AUTOHSCROLL|ES_NUMBER);
        if(!edit){log(L"Widget field could not be created");return;}
        SendMessageW(edit,EM_LIMITTEXT,5,0);
        nameControl(edit,uiText(fieldNames[static_cast<size_t>(which)]));
    };
    for(const auto which:{fieldX,fieldY,fieldWide,fieldHigh})field(which);
    for(size_t i=0;i<cornerNames.size();++i)add(cornerNames[i],cornerFirst+static_cast<int>(i),!i);
    for(size_t i=0;i<edgeNames.size();++i)add(edgeNames[i],edgeFirst+static_cast<int>(i),!i);
    field(fieldOpacity);
    add(L"",panelDisplay,true);
    add(L"いちばん近いウィジェットに重ねる",panelStack,true);
    for(size_t i=0;i<stackNames.size();++i)add(stackNames[i],stackFirst+static_cast<int>(i),!i);
    add(L"大サイズで左揃え",panelMediaAlign,true);
    add(L"アルバム名を表示",panelMediaAlbum,false);
    add(L"確定して設定を開く",panelSettings,true);
    for(size_t i=0;i<addNames.size();++i)add(addNames[i],addFirst+static_cast<int>(i),!i);
    for(size_t i=0;i<offerLimit;++i)add(L"",offerFirst+static_cast<int>(i),!i);
    add(L"複製",panelCopy,true);
    add(L"削除",panelRemove,false);
    updateWidgetPanel();
    ShowWindow(widgetUi.panel,SW_SHOW);
    SetForegroundWindow(widgetUi.panel);
    SetFocus(GetDlgItem(widgetUi.panel,tabFirst+widgetUi.panelPage));
}

// Beside the work area's edge that is farther from the selected widget. It stays where the user drags it.
void App::layoutWidgetPanel() {
    if(!widgetUi.panel)return;
    const int wide=p(panelWide),high=p(panelHigh);
    RECT now{};GetWindowRect(widgetUi.panel,&now);
    RECT box{now.left,now.top,now.left+wide,now.top+high};
    if(width(now)!=wide||height(now)!=high){
        const RECT& work=screen.rcWork;
        RECT area{};
        const auto* widget=selectedWidget();
        const bool onLeft=widget&&widget->window&&GetWindowRect(widget->window,&area)&&
            area.left+area.right<work.left+work.right;
        box.left=onLeft?work.right-wide-p(24):work.left+p(24);
        box.top=work.top+std::max(0,(static_cast<int>(height(work))-high)/3);
        box.right=box.left+wide;box.bottom=box.top+high;
    }
    MONITORINFO info{sizeof(info)};
    if(GetMonitorInfoW(MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST),&info))box=keepWidgetWithin(info.rcWork,box);
    SetWindowPos(widgetUi.panel,nullptr,box.left,box.top,wide,high,SWP_NOZORDER|SWP_NOACTIVATE);
    crop(widgetUi.panel,wide,high,p(ui::cardRadius));
    const auto place=[&](int id,int x,int y,int w,int h){
        const auto control=GetDlgItem(widgetUi.panel,id);
        if(!control)return;
        SetWindowPos(control,nullptr,p(x),p(y),p(w),p(h),SWP_NOZORDER|SWP_NOACTIVATE);
        SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    };
    const auto row=[&](int first,size_t count,int y,int columns){
        const int each=(panelWide-2*panelPad+panelGap)/columns;
        for(int i=0;i<static_cast<int>(count);++i)
            place(first+i,panelPad+i%columns*each,y+i/columns*(rowHigh+panelGap),each-panelGap,rowHigh);
    };
    const auto* selected=selectedWidget();
    const auto* selectedDraft=selected?draftOf(*selected):nullptr;
    const auto* offered=selectedDeclaration(); // Without looks to pick from, its sizes go up.
    const bool isMedia=selected&&selected->builtIn()&&selectedDraft&&selectedDraft->kind==BuiltInWidget::media;
    const size_t styleColumns=selected&&selected->builtIn()?styleNames.size():
        (offered&&!offered->styles.empty()?offered->styles.size():styleNames.size());
    const int styleRowTop=isMedia?contentTop+styleBlockH+captionHigh:contentTop+captionHigh;
    const int sizesTop=isMedia?sampleTop+styleBlockH:sampleTop;
    row(tabFirst,tabNames.size(),tabTop,static_cast<int>(tabNames.size()));
    row(designFirst,designNames.size(),contentTop+captionHigh,static_cast<int>(designNames.size()));
    row(styleFirst,styleColumns,styleRowTop,static_cast<int>(styleColumns));
    row(givenSizeFirst,pluginWidgetChoices,(offered&&offered->styles.empty()?contentTop+captionHigh:sampleTop),static_cast<int>(pluginWidgetChoices));
    for(int i=0;i<static_cast<int>(sizeNames.size());++i)
        place(sizeFirst+i,panelPad+i%2*(sampleWide+sampleGap),sizesTop+i/2*(sampleHigh+sampleGap),sampleWide,sampleHigh);
    const auto rows=placeRows(selected&&selected->builtIn(),widgetUi.screens.size()>1,widgetHasSettings(),isMedia);
    row(cornerFirst,cornerNames.size(),rows.size,static_cast<int>(cornerNames.size()));
    row(edgeFirst,edgeNames.size(),rows.edges,3);
    row(panelDisplay,1,rows.display,1);
    row(panelStack,1,rows.stack,1);
    row(stackFirst,stackNames.size(),rows.stack,static_cast<int>(stackNames.size()));
    row(panelMediaAlign,2,rows.media,2);
    row(panelSettings,1,rows.settings,1);
    row(addFirst,addNames.size(),addTop,2);
    row(offerFirst,offerLimit,offerTop,1);
    row(panelCopy,2,footerTop,2);
    for(size_t i=0;i<fieldNames.size();++i){
        const auto edit=GetDlgItem(widgetUi.panel,fieldFirst+static_cast<int>(i));
        const RECT line=fieldLine(widgetFieldFace(static_cast<int>(i)));
        if(!edit)continue;
        SetWindowPos(edit,nullptr,line.left,line.top,static_cast<int>(width(line)),static_cast<int>(height(line)),
            SWP_NOZORDER|SWP_NOACTIVATE);
        SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(editFont),FALSE);
    }
}

// Where a field is drawn on the panel; the control is the line inside it.
RECT App::widgetFieldFace(int which) {
    const auto* selected=selectedWidget();
    const auto* draft=selected?draftOf(*selected):nullptr;
    const bool isMedia=selected&&selected->builtIn()&&draft&&draft->kind==BuiltInWidget::media;
    const auto rows=placeRows(selected&&selected->builtIn(),widgetUi.screens.size()>1,widgetHasSettings(),isMedia);
    const int top=which<fieldWide?rows.place:which<fieldOpacity?rows.size:rows.opacity,half=(panelWide-2*panelPad-8)/2;
    // The unit of the opacity stands behind it, where the others have their name in front.
    const int left=which==fieldOpacity?panelPad:panelPad+which%2*(half+8)+fieldCaption;
    return {p(left),p(top),p(left+half-fieldCaption),p(top+rowHigh)};
}

void App::updateWidgetPanel() {
    if(!widgetUi.panel)return;
    readWidgetScreens();
    layoutWidgetPanel(); // Another widget may have other rows.
    auto* widget=selectedWidget();
    const auto* draft=widget?draftOf(*widget):nullptr;
    if(!widget)widgetUi.panelPage=addPage; // The others are about one that is there.
    const bool looks=widgetUi.panelPage==looksPage,adding=widgetUi.panelPage==addPage,builtIn=widget&&widget->builtIn();
    const HWND focused=GetFocus();
    const auto show=[&](int id,bool visible,bool chosen=false){
        const auto control=GetDlgItem(widgetUi.panel,id);
        if(!control)return;
        if(chosen)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        else RemovePropW(control,L"DesktopExtension.SettingSelected");
        if(!visible&&control==focused)SetFocus(GetDlgItem(widgetUi.panel,tabFirst+widgetUi.panelPage));
        ShowWindow(control,visible?SW_SHOWNA:SW_HIDE);
    };
    const auto each=[&](int first,size_t count,bool visible,auto chosen){
        for(size_t i=0;i<count;++i)show(first+static_cast<int>(i),visible,visible&&chosen(i));
    };
    each(tabFirst,tabNames.size(),true,[&](size_t i){return static_cast<int>(i)==widgetUi.panelPage;});
    const auto* offered=looks&&draft?selectedDeclaration():nullptr;
    const auto called=[&](int id,const std::wstring& name){
        if(const auto control=GetDlgItem(widgetUi.panel,id);control&&windowText(control)!=name)SetWindowTextW(control,name.c_str());
    };
    const bool isMediaLooks=looks&&builtIn&&draft&&draft->kind==BuiltInWidget::media;
    each(designFirst,designNames.size(),isMediaLooks,[&](size_t i){return (i==1)==draft->mediaCover;});
    for(size_t i=0;i<pluginWidgetChoices;++i){
        const int id=styleFirst+static_cast<int>(i);
        const bool builtInStyle=builtIn&&i<styleNames.size();
        const bool there=looks&&draft&&(builtInStyle||(offered&&i<offered->styles.size()));
        if(there)called(id,builtIn?uiText(styleNames[i]):offered->styles[i].name);
        show(id,there,there&&(builtIn?static_cast<size_t>(draft->look())==i:offered->styled(draft->style)==offered->styles[i].id));
        if(const auto control=GetDlgItem(widgetUi.panel,id))EnableWindow(control,TRUE);
    }
    for(size_t i=0;i<pluginWidgetChoices;++i){
        const int id=givenSizeFirst+static_cast<int>(i);
        const bool there=offered&&i<offered->sizes.size();
        if(there)called(id,offered->sizes[i].name);
        show(id,there,there&&offered->sizes[i].width==draft->width&&offered->sizes[i].height==draft->height);
    }
    each(sizeFirst,sizeNames.size(),looks&&draft&&builtIn,[&](size_t i){return static_cast<size_t>(draft->sized())==i;});
    const bool numbers=widgetUi.panelPage==placePage&&draft;
    each(cornerFirst,cornerNames.size(),numbers&&builtIn,
        [&](size_t i){return draft->automatic&&draft->corner==static_cast<int>(i);});
    each(edgeFirst,edgeNames.size(),numbers,[](size_t){return false;});
    if(numbers){
        // Where it is shown, which its saved place may be too far out for.
        const auto display=widgetDisplay(draft->monitor,screen.rcWork);
        const RECT at=keepWidgetInside(widgetRoom(display.work,std::max(1u,deskScale(display.dpi))),
            {draft->x,draft->y,draft->x+draft->width,draft->y+draft->height});
        const LONG values[]{at.left,at.top,at.right-at.left,at.bottom-at.top,std::clamp(draft->opacity,35,100)};
        for(size_t i=0;i<std::size(values);++i){
            const auto edit=GetDlgItem(widgetUi.panel,fieldFirst+static_cast<int>(i));
            const auto text=std::to_wstring(values[i]);
            if(edit&&!SendMessageW(edit,EM_GETMODIFY,0,0)&&windowText(edit)!=text)SetWindowTextW(edit,text.c_str());
        }
        if(const auto control=GetDlgItem(widgetUi.panel,panelDisplay);control&&!widgetUi.screens.empty())
            SetWindowTextW(control,widgetUi.screens[widgetScreenOf(*draft)].second.c_str());
        show(panelDisplay,widgetUi.screens.size()>1);
    }else show(panelDisplay,false);
    const bool stacked=widget&&widget->stack.count>1;
    const bool isMedia=numbers&&builtIn&&draft&&draft->kind==BuiltInWidget::media;
    show(panelStack,numbers&&!stacked);
    each(stackFirst,stackNames.size(),numbers&&stacked,[](size_t){return false;});
    show(panelMediaAlign,isMedia,isMedia&&draft->mediaLeftAlign);
    show(panelMediaAlbum,isMedia,isMedia&&draft->mediaShowAlbum);
    show(panelSettings,numbers&&widgetHasSettings());
    const auto enable=[&](int id,bool usable){
        const auto control=GetDlgItem(widgetUi.panel,id);
        if(control&&!usable&&GetFocus()==control)SetFocus(GetDlgItem(widgetUi.panel,tabFirst+widgetUi.panelPage));
        if(control)EnableWindow(control,usable);
    };
    enable(panelStack,nearestOther()!=WidgetKey{});
    const bool roomy=roomForWidget(true);
    for(size_t i=0;i<addNames.size();++i){
        const int id=addFirst+static_cast<int>(i);
        show(id,adding);
        enable(id,roomy||std::any_of(widgetUi.draft.begin(),widgetUi.draft.end(),[&](const WidgetDraft& each){
            return each.plugin.empty()&&!each.visible&&static_cast<size_t>(each.kind)==i;}));
    }
    widgetUi.offers=adding?addableWidgets():std::vector<AddableWidget>{};
    for(size_t i=0;i<offerLimit;++i){
        const int id=offerFirst+static_cast<int>(i);
        const bool offered=i<widgetUi.offers.size();
        if(const auto control=offered?GetDlgItem(widgetUi.panel,id):nullptr;control&&windowText(control)!=widgetUi.offers[i].name)
            SetWindowTextW(control,widgetUi.offers[i].name.c_str());
        show(id,offered);
        enable(id,roomForWidget(false));
    }
    show(panelCopy,widget!=nullptr);
    enable(panelCopy,builtIn&&roomy);
    show(panelRemove,widget!=nullptr);
    for(const int i:{fieldX,fieldY})show(fieldFirst+i,numbers);
    for(const int i:{fieldWide,fieldHigh})show(fieldFirst+i,numbers&&!builtIn);
    show(fieldFirst+fieldOpacity,numbers&&builtIn);
    RedrawWindow(widgetUi.panel,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}

// Takes a number that was typed. One that is empty goes back to what it was.
void App::commitWidgetField(int which,int by) {
    const auto edit=widgetUi.panel?GetDlgItem(widgetUi.panel,fieldFirst+which):nullptr;
    auto* widget=selectedWidget();
    const auto* draft=widget?draftOf(*widget):nullptr;
    if(!edit||!draft||!widgetUi.toolbar||(!by&&!SendMessageW(edit,EM_GETMODIFY,0,0)))return;
    const auto text=windowText(edit);
    SendMessageW(edit,EM_SETMODIFY,FALSE,0);
    if(!text.empty()){
        const int value=std::max(0,_wtoi(text.c_str())+by); // Five digits at most.
        const auto run=by?widget->plugin+L'\n'+widget->widget+L"\nfield"+std::to_wstring(which):std::wstring{};
        if(which==fieldOpacity)
            changeWidgetDraft([&](WidgetDraft& changed){changed.opacity=std::clamp(value,35,100);},run);
        else if(which==fieldX||which==fieldY)
            putWidget(*widget,std::wstring(draft->monitor),{which==fieldX?value:draft->x,which==fieldY?value:draft->y},
                {which==fieldX,which==fieldY},run);
        else{
            const RECT size{0,0,which==fieldWide?value:draft->width,which==fieldHigh?value:draft->height};
            for(const auto& each:widgetUi.deskWidgets)draftOf(*each); // So that both states list every widget.
            const auto before=widgetPlaces();
            if(!by)widgetUi.history.endRun();
            arrangeWidgetAt(*widget,std::wstring(draftOf(*widget)->monitor),size,true,true,{which==fieldWide,which==fieldHigh});
            widgetUi.history.record(before,widgetPlaces(),run);
        }
    }
    updateWidgetHistoryButtons();
    if(GetFocus()==edit)SendMessageW(edit,EM_SETSEL,0,-1);
}

void App::commitWidgetFields() {
    if(widgetUi.panel)for(size_t i=0;i<fieldNames.size();++i)commitWidgetField(static_cast<int>(i),0);
}

// Moves the widget as one step, to a place in DIP of the work area of a display.
void App::putWidget(DeskWidget& widget,const std::wstring& path,POINT to,WidgetAxes axes,const std::wstring& run) {
    endWidgetDrags();
    for(const auto& each:widgetUi.deskWidgets)draftOf(*each); // So that both states list every widget.
    const auto before=widgetPlaces();
    if(run.empty())widgetUi.history.endRun();
    // Without its display the widget is shown on the primary one, and moved there it is saved there.
    const auto display=widgetDisplay(path,screen.rcWork);
    arrangeWidgetAt(widget,display.found?path:std::wstring{},{to.x,to.y,to.x,to.y},false,true,axes);
    widgetUi.history.record(before,widgetPlaces(),run);
    hideWidgetGuides();
}

void App::alignWidget(int edge) {
    auto* widget=selectedWidget();
    const auto* draft=widget?draftOf(*widget):nullptr;
    if(!draft)return;
    const auto display=widgetDisplay(draft->monitor,screen.rcWork);
    const UINT scale=std::max(1u,deskScale(display.dpi));
    const SIZE room=widgetRoom(display.work,scale);
    const RECT at=keepWidgetInside(room,{draft->x,draft->y,draft->x+draft->width,draft->y+draft->height});
    // The bar covers the top of the work area unless it reserves it.
    LONG covered=0;
    if(RECT box{},both{};bar&&IsWindowVisible(bar)&&GetWindowRect(bar,&box)&&IntersectRect(&both,&box,&display.work))
        covered=widgetDip(display.work,{box.left,box.bottom},scale).y;
    const auto which=static_cast<WidgetEdge>(edge);
    putWidget(*widget,std::wstring(draft->monitor),
        widgetEdgeSpot(room,{at.right-at.left,at.bottom-at.top},{at.left,at.top},which,covered),
        {which<WidgetEdge::top,which>=WidgetEdge::top});
    updateWidgetHistoryButtons();
}

void App::readWidgetScreens() {
    struct Reading { HMONITOR home; std::vector<std::pair<std::wstring,std::wstring>> found; std::wstring homePath,primary; }
        reading{MonitorFromRect(&screen.rcMonitor,MONITOR_DEFAULTTONEAREST),{{}},{},uiText(L"メイン ディスプレイ")};
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR handle,HDC,LPRECT,LPARAM value)->BOOL{
        auto& read=*reinterpret_cast<Reading*>(value);
        MONITORINFOEXW info{};info.cbSize=sizeof(info);
        if(!GetMonitorInfoW(handle,&info))return TRUE;
        auto path=displayDevicePath(handle);
        DISPLAY_DEVICEW display{sizeof(display)};
        std::wstring label=info.szDevice;
        if(info.dwFlags&MONITORINFOF_PRIMARY)label=read.primary;
        else if(EnumDisplayDevicesW(info.szDevice,0,&display,0)&&*display.DeviceString)
            label=std::wstring(display.DeviceString)+L" ("+label+L")";
        if(handle==read.home){read.found.front().second=std::move(label);read.homePath=std::move(path);}
        else if(!path.empty())read.found.emplace_back(std::move(path),std::move(label));
        return TRUE;
    },reinterpret_cast<LPARAM>(&reading));
    widgetUi.screens=std::move(reading.found);
    widgetUi.home=std::move(reading.homePath);
}

// One whose display is away is shown on that of the bar.
size_t App::widgetScreenOf(const WidgetDraft& draft) const {
    for(size_t i=1;i<widgetUi.screens.size();++i)if(widgetUi.screens[i].first==draft.monitor&&draft.monitor!=widgetUi.home)return i;
    return 0;
}

// To the display after the one it is on.
void App::moveWidgetToNextDisplay() {
    auto* widget=selectedWidget();
    const auto* draft=widget?draftOf(*widget):nullptr;
    readWidgetScreens();
    if(!draft||widgetUi.screens.size()<2)return;
    const auto next=std::wstring(widgetUi.screens[(widgetScreenOf(*draft)+1)%widgetUi.screens.size()].first);
    putWidget(*widget,next,{draft->x,draft->y},{});
    updateWidgetHistoryButtons();
}

// The keys of the panel itself. The arrows go from button to button here; the widget is moved from the bar.
bool App::widgetPanelKey(const MSG& msg) {
    if(!widgetUi.panel||msg.message!=WM_KEYDOWN||(msg.hwnd!=widgetUi.panel&&!IsChild(widgetUi.panel,msg.hwnd)))return false;
    const int field=GetDlgCtrlID(msg.hwnd)-fieldFirst;
    const bool typing=msg.hwnd!=widgetUi.panel&&field>=0&&field<static_cast<int>(fieldNames.size());
    if(msg.wParam==VK_ESCAPE){
        for(size_t i=0;i<fieldNames.size();++i)
            SendMessageW(GetDlgItem(widgetUi.panel,fieldFirst+static_cast<int>(i)),EM_SETMODIFY,FALSE,0); // What was typed goes.
        toggleWidgetPanel(); // Only this closes: the arranging goes on.
        SetForegroundWindow(widgetUi.toolbar);
        SetFocus(GetDlgItem(widgetUi.toolbar,1));
        return true;
    }
    if(typing&&msg.wParam==VK_RETURN){commitWidgetField(field,0);return true;}
    if(typing&&(msg.wParam==VK_UP||msg.wParam==VK_DOWN)){
        commitWidgetField(field,(msg.wParam==VK_UP?1:-1)*(GetKeyState(VK_SHIFT)<0?10:1));
        return true;
    }
    if(typing&&SendMessageW(msg.hwnd,EM_GETMODIFY,0,0)&&msg.wParam!=VK_F6)return false; // Ctrl+Z is of the text.
    if(msg.wParam==VK_RETURN){
        if(!(HIWORD(msg.lParam)&KF_REPEAT)&&msg.hwnd!=widgetUi.panel)SendMessageW(msg.hwnd,BM_CLICK,0,0);
        return true;
    }
    if((msg.wParam=='Z'||msg.wParam=='Y')&&GetKeyState(VK_CONTROL)<0&&GetKeyState(VK_MENU)>=0){
        stepWidgetHistory(msg.wParam=='Y'||GetKeyState(VK_SHIFT)<0);
        return true;
    }
    if(!typing&&widgetArrangeCommand(msg))return true;
    if(msg.wParam==VK_F6&&!widgetUi.deskWidgets.empty()){
        endWidgetDrags();
        widgetUi.history.endRun();
        selectWidget((widgetUi.selected+1)%widgetUi.deskWidgets.size());
        return true;
    }
    return false;
}

// The widget as it would be, small, on a piece of something like a wallpaper.
void App::drawWidgetSample(HDC dc,const RECT& area,const WidgetDraft& draft) {
    const UINT tiny=static_cast<UINT>(std::max(1,MulDiv(static_cast<int>(scaledDpi(dpi,cfg.uiScale)),sampleScale,100)));
    const SIZE size=builtInWidgetSize(draft.kind,draft.sized(),tiny);
    const auto picture=drawWidget(builtInStyle(draft.kind,draft.sized(),draft.look(),tiny),size,
        widgetContent(draft.kind,draft.sized(),builtInContent(draft.kind,draft.sized(),draft.mediaLeftAlign,draft.mediaShowAlbum,draft.mediaCover)));
    if(!picture){log(L"Widget sample could not be drawn");return;}
    const int left=area.left+(static_cast<int>(width(area))-size.cx)/2,top=area.top+(static_cast<int>(height(area))-size.cy)/2;
    if(!AlphaBlend(dc,left,top,size.cx,size.cy,picture->dc,0,0,size.cx,size.cy,{AC_SRC_OVER,0,255,AC_SRC_ALPHA}))
        log(L"Widget sample could not be shown");
}

void App::drawWidgetPanelButton(const DRAWITEMSTRUCT& item) {
    const auto c=palette();
    const auto control=item.hwndItem;
    const int id=static_cast<int>(item.CtlID);
    const bool chosen=GetPropW(control,L"DesktopExtension.SettingSelected")!=nullptr;
    const bool usable=!(item.itemState&ODS_DISABLED);
    const bool hover=usable&&(GetPropW(control,buttonHover)!=nullptr||(item.itemState&ODS_SELECTED));
    const bool focused=(item.itemState&ODS_FOCUS)&&!(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    bufferedPaint(item.hDC,item.rcItem,[&](HDC dc){
        RECT box=item.rcItem;
        ui::fill(dc,box,c.base);
        InflateRect(&box,-p(1),-p(1));
        ui::card(dc,box,p(ui::rowRadius),hover?c.hover:c.card,focused?c.focus:chosen?c.accent:c.line);
        if(focused||chosen){
            InflateRect(&box,-1,-1);
            ui::card(dc,box,p(ui::rowRadius)-1,CLR_INVALID,chosen?c.accent:c.focus);
        }
        RECT text=item.rcItem;
        if(within(id,sizeFirst,sizeNames.size())){
            text.top=text.bottom-p(sampleCaption);
            RECT backdrop{item.rcItem.left+p(5),item.rcItem.top+p(5),item.rcItem.right-p(5),text.top};
            const auto accent=widgetAccent();
            ui::shadedCard(dc,backdrop,p(ui::rowRadius)-p(3),ui::mix(accent,RGB(150,170,200),.6),ui::mix(accent,RGB(60,80,120),.6));
            auto* widget=selectedWidget();
            if(const auto* draft=widget&&widget->builtIn()?draftOf(*widget):nullptr){
                auto shown=*draft;
                shown.size=widgetSizeNames[static_cast<size_t>(id-sizeFirst)];
                drawWidgetSample(dc,backdrop,shown);
            }
        }
        const bool mediaOption=id==panelMediaAlign||id==panelMediaAlbum;
        ui::label(dc,windowText(control),text,mediaOption||within(id,sizeFirst,sizeNames.size())||within(id,edgeFirst,edgeNames.size())||within(id,addFirst,addNames.size())?smallFont:font,
            !usable?ui::readable(c.quiet,c.quiet,c.card):chosen?c.accent:c.text,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    });
}

LRESULT CALLBACK App::widgetPanelProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!self)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_NCDESTROY:
        if(self->widgetUi.panel==hwnd)self->widgetUi.panel=nullptr;
        break;
    case WM_DESTROY:
        for(size_t i=0;i<fieldNames.size();++i)
            if(const auto edit=GetDlgItem(hwnd,fieldFirst+static_cast<int>(i)))nameControl(edit,{});
        break;
    case WM_CTLCOLOREDIT:return self->fieldColors(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    case WM_CLOSE:DestroyWindow(hwnd);return 0;
    case WM_COMMAND:{
        const int id=LOWORD(w);
        if(within(id,fieldFirst,fieldNames.size())){
            if(self->widgetUi.panel!=hwnd||(HIWORD(w)!=EN_SETFOCUS&&HIWORD(w)!=EN_KILLFOCUS))break;
            if(HIWORD(w)==EN_KILLFOCUS)self->commitWidgetField(id-fieldFirst,0);
            InvalidateRect(hwnd,nullptr,FALSE); // Its edge shows the focus.
            return 0;
        }
        if(HIWORD(w)!=BN_CLICKED)break;
        if(within(id,tabFirst,tabNames.size())){
            self->commitWidgetFields();
            self->widgetUi.panelPage=id-tabFirst;
            self->updateWidgetPanel();
            return 0;
        }
        if(within(id,edgeFirst,edgeNames.size())){self->alignWidget(id-edgeFirst);return 0;}
        if(id==panelDisplay){self->moveWidgetToNextDisplay();return 0;}
        if(id==panelSettings){self->openWidgetSettings();return 0;}
        if(id==panelMediaAlign){self->changeWidgetDraft([](WidgetDraft& draft){draft.mediaLeftAlign=!draft.mediaLeftAlign;});return 0;}
        if(id==panelMediaAlbum){self->changeWidgetDraft([](WidgetDraft& draft){draft.mediaShowAlbum=!draft.mediaShowAlbum;});return 0;}
        if(id==panelStack){self->stackOnNearest();return 0;}
        if(within(id,stackFirst,stackNames.size())){
            const auto* widget=self->selectedWidget();
            if(id==stackFirst+2)self->dissolveWidgetStack();
            else if(widget){
                const auto stack=widget->stackId;
                self->commitWidgetFields();
                self->cycleWidgetStack(stack,id==stackFirst?-1:1);
            }
            return 0;
        }
        if(id==panelCopy){self->duplicateWidget();return 0;}
        if(id==panelRemove){self->removeWidget();return 0;}
        if(within(id,addFirst,addNames.size())){self->addBuiltInWidget(static_cast<BuiltInWidget>(id-addFirst));return 0;}
        if(within(id,offerFirst,offerLimit)){
            if(const auto at=static_cast<size_t>(id-offerFirst);at<self->widgetUi.offers.size()){
                const auto offer=self->widgetUi.offers[at]; // The list is made anew while this is under way.
                self->addPluginWidget(offer.plugin,offer.widget);
            }
            return 0;
        }
        const auto* widget=self->selectedWidget();
        if(!widget)return 0;
        if(!widget->builtIn()){
            const auto* offered=self->selectedDeclaration();
            if(!offered)return 0;
            if(const auto at=static_cast<size_t>(id-styleFirst);within(id,styleFirst,offered->styles.size()))
                self->changeWidgetDraft([style=offered->styles[at].id](WidgetDraft& draft){draft.style=style;});
            else if(within(id,givenSizeFirst,offered->sizes.size()))
                self->changeWidgetDraft([size=offered->sizes[static_cast<size_t>(id-givenSizeFirst)]](WidgetDraft& draft){
                    draft.width=size.width;draft.height=size.height;
                });
            return 0;
        }
        if(within(id,designFirst,designNames.size()))self->changeWidgetDraft([&](WidgetDraft& draft){
            draft.mediaCover=(id-designFirst)==1;
        });
        else if(within(id,styleFirst,styleNames.size()))self->changeWidgetDraft([&](WidgetDraft& draft){
            const auto look=static_cast<WidgetLook>(id-styleFirst);
            if(look!=draft.look())draft.style=widgetStyleNames[static_cast<size_t>(look)]; // A name not known here is kept.
        });
        else if(within(id,cornerFirst,cornerNames.size()))
            self->changeWidgetDraft([&](WidgetDraft& draft){draft.automatic=true;draft.corner=id-cornerFirst;});
        else if(within(id,sizeFirst,sizeNames.size()))
            self->changeWidgetDraft([&](WidgetDraft& draft){self->sizeBuiltInDraft(draft,static_cast<WidgetSize>(id-sizeFirst));});
        return 0;
    }
    case WM_NCHITTEST:return HTCAPTION; // Dragged out of the way by its background.
    case WM_DRAWITEM:self->drawWidgetPanelButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            const auto c=self->palette();
            const auto line=[&](std::wstring_view text,int top,int high,HFONT face,COLORREF color,UINT more=DT_SINGLELINE|DT_VCENTER){
                ui::label(out,text,{self->p(panelPad),self->p(top),client.right-self->p(panelPad),self->p(top+high)},face,color,
                    more|DT_NOPREFIX|DT_END_ELLIPSIS);
            };
            ui::fill(out,client,c.base);
            ui::card(out,client,self->p(ui::cardRadius),CLR_INVALID,c.line);
            const auto* widget=self->selectedWidget();
            line(widget?widget->name:self->uiText(L"ウィジェットはまだありません"),14,26,self->bold,c.text);
            const auto caption=[&](const wchar_t* text,int top){line(self->uiText(text),top,captionHigh,self->smallFont,c.quiet);};
            const bool builtIn=widget&&widget->builtIn();
            if(self->widgetUi.panelPage==addPage){
                caption(L"標準のウィジェット",addTop-captionHigh-2);
                caption(L"プラグインのウィジェット",offerTop-captionHigh-2);
                const auto offers=self->widgetUi.offers.size();
                const wchar_t* note=!offers?L"追加できるウィジェットはありません。プラグインは設定で追加できます。":
                    !self->roomForWidget(false)?L"プラグインのウィジェットは 8 個まで置けます。":
                    offers>offerLimit?L"ほかのウィジェットは、設定の「プラグイン」で追加できます。":nullptr;
                if(note)line(self->uiText(note),offerTop+static_cast<int>(std::min(offers,offerLimit))*(rowHigh+panelGap)+4,36,
                    self->smallFont,c.quiet,DT_WORDBREAK);
                return;
            }
            if(!widget)return;
            if(self->widgetUi.panelPage==looksPage){
                if(!builtIn){
                    const auto* offered=self->selectedDeclaration();
                    int top=contentTop;
                    if(offered&&!offered->styles.empty()){caption(L"スタイル",top-2);top=sampleTop-captionHigh;}
                    if(offered&&!offered->sizes.empty()){caption(L"大きさ",top-2);top+=captionHigh+rowHigh+8;}
                    line(self->uiText(L"このウィジェットの大きさは、右下の印をドラッグして変えられます。"),top,60,self->font,c.quiet,DT_WORDBREAK);
                    return;
                }
                const auto* selectedDraft=self->draftOf(*widget);
                if(selectedDraft&&selectedDraft->kind==BuiltInWidget::media){
                    caption(L"デザイン",contentTop-2);
                    caption(L"スタイル",contentTop+styleBlockH-2);
                    caption(L"大きさ",sampleTop+styleBlockH-captionHigh-2);
                }else{
                    caption(L"スタイル",contentTop-2);
                    caption(L"大きさ",sampleTop-captionHigh-2);
                }
                return;
            }
            const auto* selectedDraft=widget?self->draftOf(*widget):nullptr;
            const bool isMedia=builtIn&&selectedDraft&&selectedDraft->kind==BuiltInWidget::media;
            const auto rows=placeRows(builtIn,self->widgetUi.screens.size()>1,self->widgetHasSettings(),isMedia);
            constexpr int above=captionHigh+2;
            caption(L"位置",rows.place-above);
            caption(builtIn?L"隅に並べる":L"大きさ",rows.size-above);
            caption(L"画面にそろえる",rows.edges-above);
            if(rows.opacity)caption(L"不透明度",rows.opacity-above);
            if(rows.display)caption(L"表示する画面（押すと次の画面へ）",rows.display-above);
            // How many there are, and which of them is seen.
            line(self->uiText(L"重ね置き")+(widget->stack.count<2?std::wstring{}:L"（"+std::to_wstring(widget->stack.index+1)+L" / "+
                std::to_wstring(widget->stack.count)+L"）"),rows.stack-above,captionHigh,self->smallFont,c.quiet);
            if(rows.media)caption(L"メディア表示",rows.media-above);
            for(int i=0;i<static_cast<int>(fieldNames.size());++i){
                const auto edit=GetDlgItem(hwnd,fieldFirst+i);
                if(!edit||!(GetWindowLongPtrW(edit,GWL_STYLE)&WS_VISIBLE))continue;
                const RECT face=self->widgetFieldFace(i);
                self->drawFieldFace(out,face,true,GetFocus()==edit);
                const RECT beside=i==fieldOpacity?RECT{face.right+self->p(8),face.top,face.right+self->p(40),face.bottom}:
                    RECT{face.left-self->p(fieldCaption),face.top,face.left,face.bottom};
                ui::label(out,self->uiText(fieldCaptions[static_cast<size_t>(i)]),beside,self->font,c.quiet,
                    DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            }
        });
        EndPaint(hwnd,&ps);return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
