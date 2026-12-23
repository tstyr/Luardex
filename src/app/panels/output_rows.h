#pragma once
// What the audio output page lists for a snapshot. No windows here.
#include "app/panels/list_layout.h"
#include "services/audio_mixer.h"
#include <cmath>

namespace dx {
struct OutputRows { std::vector<ListRow> rows; std::wstring empty; };

constexpr ui::Glyph outputGlyph(AudioDeviceKind kind) {
    switch(kind){
    case AudioDeviceKind::display:return ui::Glyph::monitor;
    case AudioDeviceKind::headphones:case AudioDeviceKind::headset:return ui::Glyph::headphones;
    case AudioDeviceKind::speakers:case AudioDeviceKind::digital:case AudioDeviceKind::other:break;
    }
    return ui::Glyph::sound;
}

inline OutputRows outputRows(const AudioSnapshot& now) {
    OutputRows page;
    auto& rows=page.rows;
    if(!now.ready){page.empty=L"出力デバイスを読み込んでいます";return page;}
    if(FAILED(now.status)){page.empty=L"出力デバイスを取得できませんでした";return page;}
    if(now.devices.empty()&&now.unplugged.empty()){page.empty=L"使える音声出力がありません";return page;}
    const auto heading=[&](const wchar_t* text){
        ListRow row;
        row.kind=ListRow::Kind::heading;row.key=std::wstring(L"heading\n")+text;row.name=text;
        rows.push_back(std::move(row));
    };
    const auto note=[&](const wchar_t* key,const wchar_t* text){
        ListRow row;
        row.kind=ListRow::Kind::note;row.key=key;row.name=text;
        rows.push_back(std::move(row));
    };
    // Two monitors of one model have the same name: the later one gets a number.
    std::vector<std::wstring> taken;
    const auto named=[&](const std::wstring& name){
        const auto same=std::count(taken.begin(),taken.end(),name);
        taken.push_back(name);
        return same?name+L" ("+std::to_wstring(same+1)+L")":name;
    };
    heading(L"使用できる出力");
    // The order is that of the snapshot, which does not follow the default: no row moves away from the pointer.
    for(const auto& device:now.devices){
        ListRow row;
        row.key=device.id;row.name=named(device.name);row.glyph=outputGlyph(device.kind);
        row.current=row.checked=device.isDefault;
        if(device.isDefault)row.detail=L"既定";
        if(device.adjustable){
            if(!row.detail.empty())row.detail+=L" ・ ";
            row.detail+=device.muted?L"消音中":std::to_wstring(std::lround(device.volume*100))+L"%";
            row.action=device.muted?L"消音解除":L"消音";
        }
        rows.push_back(std::move(row));
    }
    if(now.devices.empty())note(L"none",L"使える音声出力がありません");
    // No published call of Windows chooses the default output, so no row pretends to.
    else if(now.devices.size()>1)note(L"choosing",L"既定の出力は、下の Windows の設定で切り替えます");
    if(!now.unplugged.empty())heading(L"接続されていない出力");
    for(const auto& device:now.unplugged){
        ListRow row;
        row.key=device.id;row.name=named(device.name);row.glyph=outputGlyph(device.kind);
        row.quiet=true;row.detail=L"未接続";
        rows.push_back(std::move(row));
    }
    return page;
}
} // namespace dx
