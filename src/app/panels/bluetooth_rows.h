#pragma once
// What the Bluetooth page lists for a snapshot. No windows here.
#include "app/panels/list_layout.h"
#include "services/bluetooth.h"

namespace dx {
inline constexpr wchar_t samePinRow[]=L"same pin";
struct BluetoothRows { std::vector<ListRow> rows; std::wstring empty; };

constexpr ui::Glyph bluetoothGlyph(BluetoothKind kind) {
    switch(kind){
    case BluetoothKind::audio:return ui::Glyph::headphones;
    case BluetoothKind::keyboard:return ui::Glyph::keyboard;
    case BluetoothKind::mouse:return ui::Glyph::mouse;
    case BluetoothKind::gamepad:return ui::Glyph::gamepad;
    case BluetoothKind::phone:return ui::Glyph::phone;
    case BluetoothKind::computer:return ui::Glyph::monitor;
    case BluetoothKind::watch:return ui::Glyph::clock;
    case BluetoothKind::other:break;
    }
    return ui::Glyph::bluetooth;
}

inline BluetoothRows bluetoothRows(const BluetoothSnapshot& now) {
    BluetoothRows page;
    auto& rows=page.rows;
    switch(now.state){
    case BluetoothState::loading:page.empty=L"Bluetooth の状態を読み込んでいます";return page;
    case BluetoothState::noAdapter:page.empty=L"この PC では Bluetooth を使えません";return page;
    case BluetoothState::off:page.empty=L"Bluetooth はオフです";return page;
    case BluetoothState::failed:page.empty=L"Bluetooth の情報を取得できませんでした";return page;
    case BluetoothState::ready:break;
    }
    const auto heading=[&](const wchar_t* text){
        ListRow row;
        row.kind=ListRow::Kind::heading;row.key=std::wstring(L"heading\n")+text;row.name=text;
        rows.push_back(std::move(row));
    };
    const auto note=[&](std::wstring key,std::wstring text,bool below=false){
        ListRow row;
        row.kind=ListRow::Kind::note;row.key=std::move(key);row.name=std::move(text);row.below=below;
        rows.push_back(std::move(row));
    };
    const auto device=[&](const BluetoothDevice& d){
        ListRow row;
        row.key=d.key;row.name=d.name;row.glyph=bluetoothGlyph(d.kind);
        if(d.paired){
            row.current=d.connected;row.quiet=!d.connected;
            row.detail=!d.connected?L"未接続":d.battery<0?L"接続済み":L"電池 "+std::to_wstring(d.battery)+L"%";
        }else if(d.pairing){row.detail=L"ペアリングしています…";row.action=L"中止";}
        else if(d.pairable)row.action=L"ペアリング";
        else row.detail=L"今はペアリングできません";
        rows.push_back(std::move(row));
        if(d.pairing&&!now.pin.empty()){
            if(now.answer){
                ListRow same;
                same.key=samePinRow;same.name=L"番号 "+now.pin+L" が機器にも出ていますか";same.glyph=ui::Glyph::lock;same.action=L"同じ番号";
                rows.push_back(std::move(same));
            }else note(L"pin",L"機器で "+now.pin+L" を入力してください",true);
        }
        if(!now.failure.empty()&&now.failed==d.key)note(L"failure\n"+d.key,now.failure,true);
    };
    const auto part=[&](const wchar_t* title,auto&& belongs){
        bool first=true;
        for(const auto& d:now.devices)if(belongs(d)){
            if(first)heading(title);
            first=false;
            device(d);
        }
        return !first;
    };
    const bool connected=part(L"接続中",[](const BluetoothDevice& d){return d.paired&&d.connected;});
    const bool resting=part(L"ペアリング済み",[](const BluetoothDevice& d){return d.paired&&!d.connected;});
    // Windows has no call that connects any kind of device, so there is no button for it.
    if(resting)note(L"connecting",L"接続するには、機器の電源を入れるか Windows の設定を開きます");
    if(!connected&&!resting)note(L"none",L"ペアリング済みの機器はありません");
    if(now.looked&&!part(L"見つかった機器",[](const BluetoothDevice& d){return !d.paired;}))
        note(L"found",now.searching?L"機器を探しています…":L"見つかりません。機器をペアリングできる状態にしてください");
    return page;
}
} // namespace dx
