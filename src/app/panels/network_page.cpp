#include "app/app.h"
#include "app/panels/network_rows.h"

namespace dx {
void App::networkWidgets() {
    listWidgets(L"ネットワーク");
    if(!wifi.isOpen())wifi.open(bar,wifiReady);
}

void App::networkChanged() {
    if(!networkPage()||!listPane.window)return;
    const auto now=wifi.snapshot();
    auto shown=networkRows(*now);
    // A desktop computer on a cable has no wireless networks to show.
    if(radio.usesEthernet()&&(now->state==WifiState::noAdapter||now->state==WifiState::noService)){
        ListRow row;
        row.key=L"ethernet";row.name=L"イーサネット";row.detail=radio.ethernet;row.glyph=Glyph::ethernet;
        row.current=radio.ethernet==L"接続済み";
        shown.rows.push_back(std::move(row));
    }
    if(const auto again=GetDlgItem(dropdown,detail+listRefresh)){
        const bool usable=now->state==WifiState::ready;
        const auto* caption=now->scanning?L"検索しています…":L"再検索";
        if(windowText(again)!=caption){SetWindowTextW(again,caption);InvalidateRect(again,nullptr,FALSE);}
        if(!IsWindowEnabled(again)!=now->scanning){
            if(now->scanning&&GetFocus()==again)SetFocus(dropdown);
            EnableWindow(again,!now->scanning);
        }
        ShowWindow(again,usable?SW_SHOWNA:SW_HIDE);
    }
    showList(std::move(shown.rows),std::move(shown.empty));
}

void App::listAction(const ListRow& pressed) {
    if(outputPage()){outputAction(pressed);return;}
    if(bluetoothPage()){bluetoothAction(pressed);return;}
    if(quickActionPage()){quickActionPressed(pressed);return;}
    if(activityPage()){activityPressed(pressed);return;}
    if(!networkPage())return;
    if(pressed.key==locationRow){launchTarget(L"ms-settings:privacy-location");return;}
    const auto now=wifi.snapshot();
    // Windows may have joined it at the moment of the press: "接続" must not cut that off.
    if(!stillOffered(networkRows(*now).rows,pressed))return; // What changed is on its way to the page.
    for(const auto& network:now->networks)if(network.key==pressed.key){
        if(network.connected||network.connecting)wifi.disconnect(pressed.key);
        else if(network.saved())wifi.connect(pressed.key);
        else launchTarget(L"ms-settings:network-wifi"); // A new network needs its password, which Windows asks for.
        return;
    }
}
} // namespace dx
