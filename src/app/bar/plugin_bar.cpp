#include "app/app.h"

namespace dx {
namespace {
std::wstring pluginCaption(const PluginItem& item) {
    if(item.type!=PluginItemType::number)return item.text;
    wchar_t number[32]{};
    swprintf_s(number,L"%.10g",item.value);
    return item.text.empty()?std::wstring(number):std::wstring(number)+L" "+item.text;
}
// Between the glyph of a button and its label, in DIP.
constexpr int pluginGlyphGap=6;
}

void App::updatePluginItems() {
    decltype(pluginSlots) next{};
    size_t used=0;
    for(const auto& plugin:pluginSeen)
        for(const auto& item:plugin.items){
            if(used==next.size())break;
            next[used++]={plugin.id,item,plugin.generation};
        }
    if(next==pluginSlots)return;
    // A pressed button must not take another item's action when the items are replaced under it.
    if(const auto capture=GetCapture()){
        const auto target=barSurface.isInputWindow(capture)?barSurface.pressedControl():capture;
        const int slot=GetDlgCtrlID(target)-pluginButtonBase;
        if(GetParent(target)==bar&&slot>=0&&slot<pluginBarSlots&&
            (pluginSlots[slot].plugin!=next[slot].plugin||pluginSlots[slot].item.id!=next[slot].item.id||pluginSlots[slot].generation!=next[slot].generation)){
            SendMessageW(capture,WM_CANCELMODE,0,0);
            if(GetCapture()==capture)ReleaseCapture();
        }
    }
    pluginSlots=std::move(next);
    pluginSpans.fill(0);
    if(used&&!pluginButtons.front().button){
        HWND previous=barItems.back().button; // Tab reaches them after the built-in items, before the tray.
        for(int slot=0;slot<pluginBarSlots;++slot){
            const auto handle=button(bar,L"",pluginButtonBase+slot,0,0,0);
            pluginButtons[slot].button=handle;
            if(!handle)continue;
            SetWindowPos(handle,previous,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_HIDEWINDOW);
            previous=handle;
        }
    }
    for(int slot=0;slot<pluginBarSlots;++slot){
        const auto handle=pluginButtons[slot].button;
        if(!handle)continue;
        const auto& item=pluginSlots[slot].item;
        // Only buttons are reached with the keyboard.
        const auto style=GetWindowLongPtrW(handle,GWL_STYLE);
        SetWindowLongPtrW(handle,GWL_STYLE,item.type==PluginItemType::button?style|WS_TABSTOP:style&~WS_TABSTOP);
        auto caption=item.type==PluginItemType::icon?std::wstring(L"プラグインのアイコン"):pluginCaption(item);
        if(item.type==PluginItemType::button&&item.glyph){
            // The glyph tells whose button it is only to the eye: a screen reader is told the name of the plugin.
            const auto owner=std::find_if(pluginSeen.begin(),pluginSeen.end(),
                [&](const PluginStatus& status){return status.id==pluginSlots[slot].plugin;});
            if(owner!=pluginSeen.end()&&!owner->name.empty())caption=owner->name+L" "+caption;
        }
        if(windowText(handle)!=caption)SetWindowTextW(handle,caption.c_str());
    }
    measureBar();
    for(const auto& item:pluginButtons)if(item.button&&item.size)InvalidateRect(item.button,nullptr,FALSE);
}

// Plugin items follow the built-in ones, take only what is left and leave the tray its room.
int App::measurePluginButtons(int total,int maximum) {
    for(auto& item:pluginButtons)item.size=0;
    int trayRoom=0;
    if(trayUi.started){
        const auto trayCount=trayUi.snapshot?std::count_if(trayUi.snapshot->items.begin(),trayUi.snapshot->items.end(),
            [](const TrayItem& item){return item.icon!=nullptr;}):0;
        trayRoom=p(38)+p(32)*static_cast<int>(std::min<ptrdiff_t>(trayCount,trayIconSlots));
    }
    for(int slot=0;slot<pluginBarSlots;++slot){
        auto& control=pluginButtons[slot];
        const auto& shown=pluginSlots[slot];
        if(!control.button||shown.plugin.empty())continue;
        auto& span=pluginSpans[slot];
        if(!span){
            span=32;
            if(shown.item.type!=PluginItemType::icon){
                int measured=MulDiv(ui::textWidth(pluginCaption(shown.item),font),96,std::max(1,p(96)));
                // A button with a glyph has it and a gap before the label.
                if(shown.item.type==PluginItemType::button&&shown.item.glyph)
                    measured+=MulDiv(ui::textWidth(std::wstring_view(&shown.item.glyph,1),pluginIconFont),96,std::max(1,p(96)))+pluginGlyphGap;
                // Steps of 8, so that a changing number seldom changes the width of the bar.
                span=std::clamp((measured+(shown.item.type==PluginItemType::button?24:12)+7)/8*8,32,168);
            }
        }
        if(total+p(span)+trayRoom>maximum)break;
        control.pos=total-p(barSpacing());control.size=p(span);total+=control.size;
    }
    return total;
}

void App::pressPlugin(int slot) {
    const auto& shown=pluginSlots[static_cast<size_t>(slot)];
    if(plugins&&!shown.plugin.empty()&&shown.item.type==PluginItemType::button){
        if(!shown.item.panel.empty()){openPluginPanel(slot);return;}
        plugins->press(shown.plugin,shown.item.id,shown.generation);
    }
}

void App::drawPluginButton(const ButtonPaint& paint) {
    const auto& shown=pluginSlots[static_cast<size_t>(paint.id-pluginButtonBase)];
    if(shown.plugin.empty())return;
    const auto& c=paint.colors;
    auto box=paint.cardBox;
    box.top+=p(3);box.bottom-=p(3);
    const UINT centered=DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS;
    if(shown.item.type==PluginItemType::button){
        const bool expanded=pluginPanel.open&&shown.plugin==pluginPanel.plugin&&shown.item.panel==pluginPanel.panel;
        const COLORREF fill=paint.pressed||expanded?c.hover:c.raised;
        ui::card(paint.dc,box,p(ui::groupRadius),fill,paint.focused?c.focus:CLR_INVALID);
        // A colour of the plugin's choosing is moved towards the text colour as far as reading it on the button needs.
        const COLORREF ink=!contrast&&shown.item.color?ui::readable(*shown.item.color,c.text,fill):c.text;
        if(!shown.item.glyph){ui::label(paint.dc,shown.item.text,box,font,ink,centered);return;}
        // The glyph and the label side by side, the two together in the middle. A label too long for the button is cut.
        const std::wstring_view mark(&shown.item.glyph,1);
        const int markWidth=ui::textWidth(mark,pluginIconFont),gap=p(pluginGlyphGap);
        const int room=std::max(0,static_cast<int>(box.right-box.left)-p(16)-markWidth-gap);
        const int wanted=ui::textWidth(shown.item.text,font),textWidth=std::min(wanted,room);
        const int left=box.left+(static_cast<int>(box.right-box.left)-markWidth-gap-textWidth)/2;
        ui::label(paint.dc,mark,{left,box.top,left+markWidth,box.bottom},pluginIconFont,ink,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
        ui::label(paint.dc,shown.item.text,{left+markWidth+gap,box.top,left+markWidth+gap+textWidth,box.bottom},font,ink,
            DT_SINGLELINE|DT_VCENTER|DT_LEFT|(wanted>room?DT_END_ELLIPSIS:DT_NOCLIP));
        return;
    }
    const auto color=!contrast&&shown.item.color?*shown.item.color:c.text;
    if(shown.item.type==PluginItemType::icon){
        ui::label(paint.dc,shown.item.text,paint.rect,pluginIconFont,color,centered);
    }else ui::label(paint.dc,pluginCaption(shown.item),paint.rect,font,color,centered);
}
} // namespace dx
