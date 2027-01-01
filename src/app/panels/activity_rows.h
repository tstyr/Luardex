#pragma once
// What the page of the tasks lists: first what goes on or waits, then what is over. No windows here.
#include "app/panels/list_layout.h"
#include "services/activity_list.h"

namespace dx {
inline std::wstring activityRowKey(const ActivityItem& item) { return item.source+L"\n"+item.name; }
// In whole minutes, so that the line changes once a minute.
inline std::wstring activityAge(std::uint64_t ms) {
    const auto minutes=ms/60000;
    return minutes<1?L"たった今":minutes<60?std::to_wstring(minutes)+L" 分前":std::to_wstring(minutes/60)+L" 時間前";
}
// Names are left out while the privacy shield is on: the panel may be seen by others.
inline std::vector<ListRow> activityRows(const ActivityList& list,std::uint64_t now,bool shielded) {
    std::vector<ListRow> rows;
    const auto part=[&](const wchar_t* title,bool over){
        bool first=true;
        for(const auto& item:list.items()){
            if(activityOver(item.state)!=over)continue;
            if(std::exchange(first,false)){
                ListRow heading;
                heading.kind=ListRow::Kind::heading;heading.key=std::wstring(L"heading\n")+title;heading.name=title;
                rows.push_back(std::move(heading));
            }
            ListRow row;
            row.key=activityRowKey(item);
            row.name=shielded?std::wstring(L"名前を隠しています"):item.name;
            row.detail=over?std::wstring(activityWord(item.state))+L" · "+activityAge(now-item.changed):
                item.percent&&item.state==ActivityState::running?std::to_wstring(*item.percent)+L"%":std::wstring(activityWord(item.state));
            row.glyph=item.state==ActivityState::failed?ui::Glyph::info:item.state==ActivityState::done?ui::Glyph::check:
                item.state==ActivityState::waiting?ui::Glyph::bell:ui::Glyph::play;
            row.current=item.state==ActivityState::waiting;
            row.quiet=over;
            // What Luardex does itself ends by itself.
            if(over||!item.source.empty())row.action=L"消す";
            rows.push_back(std::move(row));
        }
    };
    part(L"進行中",false);
    part(L"終わった作業",true);
    return rows;
}
} // namespace dx
