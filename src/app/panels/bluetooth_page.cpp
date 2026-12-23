#include "app/app.h"
#include "app/panels/bluetooth_rows.h"

namespace dx {
void App::bluetoothWidgets() {
    listWidgets(L"Bluetooth の機器");
    if(!bluetooth.isOpen())bluetooth.open(bar,bluetoothReady);
}

void App::bluetoothChanged() {
    if(!bluetoothPage()||!listPane.window)return;
    const auto now=bluetooth.snapshot();
    auto shown=bluetoothRows(*now);
    if(const auto add=GetDlgItem(dropdown,detail+listRefresh)){
        const auto* caption=now->searching?L"探すのをやめる":now->looked?L"もう一度探す":L"機器を追加";
        if(windowText(add)!=caption){SetWindowTextW(add,caption);InvalidateRect(add,nullptr,FALSE);}
        const bool usable=now->state==BluetoothState::ready;
        if(!usable&&GetFocus()==add)SetFocus(dropdown);
        ShowWindow(add,usable?SW_SHOWNA:SW_HIDE);
    }
    showList(std::move(shown.rows),std::move(shown.empty));
}

void App::bluetoothAction(const ListRow& pressed) {
    const auto now=bluetooth.snapshot();
    // Only what the row said when it was pressed: another number must not be confirmed unseen.
    if(!stillOffered(bluetoothRows(*now).rows,pressed))return;
    if(pressed.key==samePinRow){bluetooth.answer(true);return;}
    for(const auto& device:now->devices)if(device.key==pressed.key){
        if(device.pairing)bluetooth.stopPairing();
        else if(!device.paired)bluetooth.pair(pressed.key);
        return;
    }
}
} // namespace dx
