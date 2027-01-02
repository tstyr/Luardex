#include "app/app.h"
#include "app/accessibility.h"
#include <oleacc.h>

namespace dx {
namespace {
// The state is told apart from the name, so that a name stays the same while its state changes.
std::wstring withoutState(std::wstring name) {
    for(const std::wstring_view state:{L" オン",L" オフ",L" on",L" off"}) // As App::uiText() has them.
        if(name.ends_with(state)){name.resize(name.size()-state.size());break;}
    return name;
}
}

AccessibleTraits App::accessibleTraits(HWND control) const {
    const auto parent=GetParent(control);
    const int id=GetDlgCtrlID(control);
    if(parent==settingsNav.window&&parent)
        return {{},ROLE_SYSTEM_PAGETAB,STATE_SYSTEM_SELECTABLE|(id==nav+page?STATE_SYSTEM_SELECTED:0)};
    const bool inStore=parent&&parent==storeBody.window; // Its page is made of the same rows.
    if(parent&&(parent==settingsBody.window||inStore)){
        const auto& rows=inStore?storeRows:settingsRows;
        // The rows of the built-in widgets are alike, so each control says which widget it is for.
        std::wstring name;
        if(const int look=id-setting-widgetLookFirst;!inStore&&page==5&&look>=0&&look<widgetLookCount*widgetLookStride){
            constexpr const wchar_t* widgetNames[widgetLookCount]{L"日付・時計",L"天気",L"システム情報",L"メディア"};
            const int what=look%widgetLookStride;
            name=uiText(widgetNames[look/widgetLookStride])+L"、";
            if(what==widgetLookFainter||what==widgetLookStronger)
                for(const auto& row:rows)
                    if(row.controls.size()==3&&(row.controls[1]==control||row.controls[2]==control))
                        name+=windowText(row.controls[0])+L"、";
            name+=withoutState(windowText(control));
        }
        if(GetPropW(control,L"DesktopExtension.SettingToggle"))
            return {name.empty()?withoutState(windowText(control)):name,ROLE_SYSTEM_CHECKBUTTON,
                GetPropW(control,L"DesktopExtension.SettingOn")?STATE_SYSTEM_CHECKED:0};
        const bool material=!inStore&&(page==1||setupStep>=0)&&(id==setting+6||id==setting+7);
        if(material||GetPropW(control,segmentRow)||GetPropW(control,settingPill))
            return {name,ROLE_SYSTEM_RADIOBUTTON,GetPropW(control,L"DesktopExtension.SettingSelected")?STATE_SYSTEM_CHECKED:0};
        const auto tile=std::find(galleryButtons.begin(),galleryButtons.end(),control);
        if(tile!=galleryButtons.end())
            return {{},ROLE_SYSTEM_RADIOBUTTON,tile-galleryButtons.begin()==galleryChoice?STATE_SYSTEM_CHECKED:0};
        // "開く" and "100%" say little without the text in front of them.
        for(const auto& row:rows){
            // Among the plugins, one name may stand in front of two buttons.
            const bool behindName=row.controls.size()==2?row.controls[1]==control
                :(inStore||page==pluginsPage)&&(row.columns==SettingsColumns::named||row.columns==SettingsColumns::store||
                    row.columns==SettingsColumns::hero)&&row.controls.size()>2&&
                    std::find(row.controls.begin()+1,row.controls.end(),control)!=row.controls.end();
            if(behindName&&(GetPropW(control,L"DesktopExtension.SettingCommand")||GetPropW(control,settingChoice)))
                return {windowText(row.controls[0])+L"、"+windowText(control)};
        }
        return {name};
    }
    // Some clients read no more than the name and the role of what is on a panel, so the state stays in the name there.
    if(parent==dropdown){
        const int choice=id-detail;
        // nameControls() has already put the state into the names of the tiles.
        if(panel==Panel::wallpaper&&choice>=wallpaperTabFirst&&choice<wallpaperTabFirst+3)
            return {{},ROLE_SYSTEM_PAGETAB,STATE_SYSTEM_SELECTABLE|
                (choice-wallpaperTabFirst==static_cast<int>(wallTab)?STATE_SYSTEM_SELECTED:0)};
        if(noticePane.window&&(choice==noticeNow||choice==noticePast))
            return {{},ROLE_SYSTEM_PAGETAB,STATE_SYSTEM_SELECTABLE|(history==(choice==noticePast)?STATE_SYSTEM_SELECTED:0)};
        return {};
    }
    // The dots of the launcher on the whole screen: one page each, and the one on screen is selected.
    if(parent==tool&&launcherScreen()&&id>=gridDotId&&id<gridDotId+launcher::dotLimit)
        return {{},ROLE_SYSTEM_PAGETAB,STATE_SYSTEM_SELECTABLE|(launcherUi.screenDots.text||id-gridDotId==launcherUi.gridOffset?STATE_SYSTEM_SELECTED:0)};
    if(widgetUi.panel&&parent==widgetUi.panel){
        const bool chosen=GetPropW(control,L"DesktopExtension.SettingSelected")!=nullptr;
        if(id<20)return {{},ROLE_SYSTEM_PAGETAB,STATE_SYSTEM_SELECTABLE|(chosen?STATE_SYSTEM_SELECTED:0)};
        if(id>=40&&id<50)return {}; // A field, which has a name of its own.
        if(id<60)return {{},ROLE_SYSTEM_RADIOBUTTON,chosen?STATE_SYSTEM_CHECKED:0};
        if(id==70)return {uiText(L"表示する画面")+L"、"+windowText(control)};
        if(id>=80)return {uiText(L"追加")+L"、"+windowText(control)};
        return {id<70?uiText(L"画面にそろえる")+L"、"+windowText(control):std::wstring{}};
    }
    if(auto slider=viewSliderTraits(control))return std::move(*slider);
    if(const auto on=viewToggleState(control))return {{},ROLE_SYSTEM_CHECKBUTTON,*on?STATE_SYSTEM_CHECKED:0};
    return {};
}

// Has the window draw itself into nothing and takes down the text.
std::vector<AccessibleText> App::paintedTexts(HWND window) {
    RECT area{};
    if(!IsWindowVisible(window)||!GetClientRect(window,&area)||IsRectEmpty(&area))return {};
    const auto screenDc=GetDC(nullptr);
    const auto memory=CreateCompatibleDC(screenDc);
    ReleaseDC(nullptr,screenDc);
    if(!memory)return {};
    ui::LabelLog log;
    if(window==dropdown)drawDropdown(memory,area,0);
    else if(window==listPane.window)paintList(memory);
    else if(window==mixerPane.window)paintMixer(memory);
    else if(window==noticePane.window)paintNotices(memory);
    else if(window==pluginPage.sampleWindow)paintPluginSample(memory,area);
    else if(window==storeWindow)drawStoreWindow(memory,area);
    else if(const auto* pane=viewPaneOf(window))paintViewPane(*pane,memory,area);
    else drawTool(memory,area);
    DeleteDC(memory);
    std::vector<AccessibleText> texts;
    for(auto& entry:log.entries){
        RECT shown{};
        if(IntersectRect(&shown,&entry.area,&area))texts.push_back({std::move(entry.text),shown});
    }
    return texts;
}

std::optional<LRESULT> App::answerAutomation(HWND window,WPARAM w,LPARAM l) {
    if(exiting)return std::nullopt;
    if(window&&(window==settingsBody.window||window==settingsNav.window||window==storeBody.window))
        return answerScroll(window,w,l,{
            [this](HWND hwnd)->AccessibleScroll{
                const auto& pane=hwnd==settingsNav.window?settingsNav:hwnd==storeBody.window?storeBody:settingsBody;
                RECT area{};GetClientRect(hwnd,&area);
                return {pane.scroll,height(area),pane.extent,p(78)};
            },
            [this](HWND hwnd,int position){
                auto& pane=hwnd==settingsNav.window?settingsNav:hwnd==storeBody.window?storeBody:settingsBody;
                pane.motion={};
                scrollSettings(pane,position);
            }});
    if(window==launcherUi.gridViewport)
        return answerScroll(window,w,l,{
            [this](HWND)->AccessibleScroll{
                // The pages lie side by side for the eye; to a reader they are one list, a page high each.
                if(launcherScreen()){
                    const int page=std::max(1,static_cast<int>(height(launcherUi.gridPages.grid)));
                    return {launcherUi.gridOffset*page,page,launcherUi.gridPages.pages()*page,page};
                }
                return {launcherUi.gridOffset,launcherUi.gridLayout.height,launcherUi.gridLayout.height+launcherUi.gridLayout.maximum(),std::max(1,launcherUi.gridLayout.height/4)};
            },
            [this](HWND,int position){
                if(launcherScreen()){
                    const int page=std::max(1,static_cast<int>(height(launcherUi.gridPages.grid)));
                    position=(position+page/2)/page;
                }
                scrollGrid(position,false);
            }});
    // The scroll bars of the lists on a panel are trackbars without a range of their own.
    if(window==listPane.bar&&window)
        return answerScroll(window,w,l,{
            [this](HWND)->AccessibleScroll{
                RECT area{};GetClientRect(listPane.window,&area);
                return {listPane.scroll,height(area),listPane.content,p(63)};
            },
            [this](HWND,int position){scrollList(position);}});
    if(window==mixerPane.bar&&window)
        return answerScroll(window,w,l,{
            [this](HWND)->AccessibleScroll{
                RECT area{};GetClientRect(mixerPane.window,&area);
                return {mixerPane.scroll,height(area),mixerPane.content,p(60)};
            },
            [this](HWND,int position){scrollMixer(position);}});
    if(window==noticePane.bar&&window)
        return answerScroll(window,w,l,{
            [this](HWND)->AccessibleScroll{
                RECT area{};GetClientRect(noticePane.window,&area);
                return {noticePane.scroll,height(area),noticePane.content,p(63)};
            },
            [this](HWND,int position){scrollNotices(position);}});
    if(const auto* item=mixerItemOf(window);item&&item->slider==window)return answerSlider(window,w,l);
    AccessibleReaders readers{[this](HWND hwnd){return accessibleTraits(hwnd);},nullptr};
    if(window==dropdown||window==tool||(window&&window==storeWindow)||window==listPane.window||window==mixerPane.window||window==noticePane.window||
        (window&&window==pluginPage.sampleWindow)||viewPaneOf(window))readers.texts=[this](HWND hwnd){return paintedTexts(hwnd);};
    return answerAccessible(window,w,l,readers);
}
} // namespace dx
