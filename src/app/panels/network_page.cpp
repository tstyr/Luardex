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

void App::listAction(const std::wstring& key) {
    if(!networkPage())return;
    if(key==locationRow){launchTarget(L"ms-settings:privacy-location");return;}
    const auto now=wifi.snapshot();
    for(const auto& network:now->networks)if(network.key==key){
        if(network.connected||network.connecting)wifi.disconnect(key);
        else if(network.saved())wifi.connect(key);
        else launchTarget(L"ms-settings:network-wifi"); // A new network needs its password, which Windows asks for.
        return;
    }
}
} // namespace dx
