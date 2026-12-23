#pragma once
// What the network page lists for a snapshot. No windows here.
#include "app/panels/list_layout.h"
#include "services/wifi.h"

namespace dx {
inline constexpr wchar_t locationRow[]=L"location";
struct NetworkRows { std::vector<ListRow> rows; std::wstring empty; };

inline NetworkRows networkRows(const WifiSnapshot& wifi) {
    NetworkRows page;
    auto& rows=page.rows;
    switch(wifi.state){
    case WifiState::loading:page.empty=L"Wi-Fi の状態を読み込んでいます";return page;
    case WifiState::noService:page.empty=L"Windows の Wi-Fi サービスが動いていません";return page;
    case WifiState::noAdapter:page.empty=L"この PC には Wi-Fi アダプターがありません";return page;
    case WifiState::off:page.empty=L"Wi-Fi はオフです";return page;
    case WifiState::failed:page.empty=L"Wi-Fi の情報を取得できませんでした";return page;
    case WifiState::ready:break;
    }
    const auto heading=[&](const wchar_t* text){
        ListRow row;
        row.kind=ListRow::Kind::heading;row.key=std::wstring(L"heading\n")+text;row.name=text;
        rows.push_back(std::move(row));
    };
    const auto note=[&](std::wstring key,std::wstring text,bool below){
        ListRow row;
        row.kind=ListRow::Kind::note;row.key=std::move(key);row.name=std::move(text);row.below=below;
        rows.push_back(std::move(row));
    };
    const auto network=[&](const WifiNetwork& n){
        ListRow row;
        row.key=n.key;row.name=n.name;row.glyph=ui::Glyph::wifi;
        row.bars=n.inRange?wifiBars(n.signal):wifi.denied?-1:0;
        row.current=n.connected;row.locked=n.secured;
        if(n.connected){row.detail=L"接続済み";row.action=L"切断";}
        else if(n.connecting){row.detail=L"接続しています…";row.action=L"中止";}
        else if(!n.inRange&&!wifi.denied){row.detail=L"範囲外";row.quiet=true;}
        else if(n.saved()){row.detail=n.inRange?L"保存済み":L"";row.action=L"接続";}
        else {row.detail=n.secured?L"":L"保護なし";row.action=L"設定で接続";row.away=true;}
        rows.push_back(std::move(row));
        if(!wifi.failure.empty()&&wifi.failed==n.key)note(L"failure\n"+n.key,wifi.failure,true);
    };
    const auto part=[&](const wchar_t* title,auto&& belongs){
        bool first=true;
        for(const auto& n:wifi.networks)if(belongs(n)){
            if(first)heading(title);
            first=false;
            network(n);
        }
        return !first;
    };
    const auto joined=[](const WifiNetwork& n){return n.connected||n.connecting;};
    part(L"接続中",joined);
    // Not being allowed to see the networks is something else than there being none.
    if(wifi.denied){
        ListRow row;
        row.key=locationRow;row.name=L"近くのネットワークを表示できません";row.glyph=ui::Glyph::info;row.action=L"設定を開く";row.away=true;
        rows.push_back(std::move(row));
        note(L"location note",L"Windows で位置情報を許可すると表示できます",true);
    }else if(!part(L"利用できるネットワーク",[&](const WifiNetwork& n){return n.inRange&&!joined(n);})){
        note(L"none",wifi.scanning||wifi.unsearched?L"ネットワークを探しています…":L"近くに、ほかのネットワークは見つかりません",false);
    }
    part(L"保存済み",[&](const WifiNetwork& n){return !n.inRange&&!joined(n);});
    return page;
}
} // namespace dx
