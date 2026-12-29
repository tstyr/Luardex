#include "app/panels/notice_view.h"
#include <map>

namespace dx {
std::vector<int> noticeStackOffsets(const std::vector<NoticeCell>& before,const std::vector<NoticeCell>& next,
    const NoticeCell& toggled,int beforeScroll,int scroll,int step) {
    std::map<std::wstring_view,int> old;
    for(const auto& cell:before)old.emplace(cell.key,cell.top-beforeScroll);
    std::vector<int> offsets;
    offsets.reserve(next.size());
    int depth=0;
    for(const auto& cell:next){
        const int target=cell.top-scroll;
        if(const auto found=old.find(cell.key);found!=old.end())offsets.push_back(found->second-target);
        else if(cell.group==toggled.group){
            const int source=toggled.top-beforeScroll+step*std::min(depth++,3);
            offsets.push_back(std::min(0,source-target));
        }else offsets.push_back(0);
    }
    return offsets;
}
NoticeMode noticeMode(const ServiceSnapshot& snapshot) {
    return !snapshot.notificationEnabled?NoticeMode::off:snapshot.access!=1?NoticeMode::blocked:NoticeMode::list;
}
std::vector<Notice> noticeRows(const ServiceSnapshot& snapshot,bool history) {
    if(noticeMode(snapshot)!=NoticeMode::list)return {};
    auto rows=history?std::vector<Notice>(snapshot.recent.begin(),snapshot.recent.end()):snapshot.notices;
    std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.time>b.time;});
    return rows;
}
bool sameNotices(const std::vector<Notice>& a,const std::vector<Notice>& b) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const Notice& x,const Notice& y){
        return x.id==y.id&&x.time==y.time&&x.app==y.app&&x.title==y.title&&x.body==y.body&&x.source==y.source;});
}
std::wstring noticeGroup(const Notice& notice) {
    return notice.source.empty()?L"name\n"+notice.app:L"app\n"+notice.source;
}
std::vector<NoticeCell> noticeCells(const std::vector<Notice>& rows,const std::set<std::wstring>& expanded,bool sections,
    long long freshAfter,const NoticeSizes& sizes,const std::function<int(const Notice&)>& lines) {
    struct Group {std::wstring key;std::vector<size_t> members;};
    std::vector<Group> groups; // In the order of their newest notice.
    std::map<std::wstring,size_t> places;
    for(size_t i=0;i<rows.size();++i){
        auto key=noticeGroup(rows[i]);
        const auto [at,added]=places.try_emplace(key,groups.size());
        if(added)groups.push_back({std::move(key),{}});
        groups[at->second].members.push_back(i);
    }
    std::vector<NoticeCell> cells;
    int bottom=0;
    const auto add=[&](NoticeCell cell,int gap){
        cell.top=cells.empty()?0:bottom+gap;
        bottom=cell.top+cell.height;
        cells.push_back(std::move(cell));
    };
    const auto card=[&](NoticeCell::Kind kind,const Group& group,std::vector<size_t> members){
        const auto& notice=rows[members.front()];
        NoticeCell cell;
        cell.kind=kind;cell.group=group.key;
        cell.lines=notice.body.empty()?0:std::clamp(lines(notice),1,2);
        cell.height=2*sizes.pad+sizes.meta+(notice.title.empty()?0:sizes.title)+cell.lines*sizes.line;
        if(kind==NoticeCell::Kind::stack){
            cell.key=L"stack\n"+group.key;
            cell.height+=sizes.more+sizes.peek;
        }else cell.key=L"card\n"+std::to_wstring(notice.id)+L"\n"+std::to_wstring(notice.time);
        cell.members=std::move(members);
        return cell;
    };
    // The groups are in order, so the new ones come first.
    const bool anyFresh=sections&&!groups.empty()&&rows[groups.front().members.front()].time>freshAfter;
    int section=0;
    for(const auto& group:groups){
        if(anyFresh){
            const int belongs=rows[group.members.front()].time>freshAfter?1:2;
            if(belongs!=section){
                section=belongs;
                NoticeCell heading;
                heading.key=section==1?L"section\nfresh":L"section\nearlier";
                heading.height=sizes.section;
                add(std::move(heading),0);
            }
        }
        // A heading brings its own distance.
        const int gap=!cells.empty()&&cells.back().kind==NoticeCell::Kind::section?0:sizes.gap;
        if(group.members.size()==1)add(card(NoticeCell::Kind::card,group,group.members),gap);
        else if(!expanded.contains(group.key))add(card(NoticeCell::Kind::stack,group,group.members),gap);
        else{
            NoticeCell head;
            head.kind=NoticeCell::Kind::head;head.key=L"head\n"+group.key;head.group=group.key;
            head.members=group.members;head.height=sizes.head;
            add(std::move(head),gap);
            for(size_t i=0;i<group.members.size();++i)
                add(card(NoticeCell::Kind::card,group,{group.members[i]}),i?sizes.gap:0);
        }
    }
    return cells;
}
int noticeStep(const std::vector<NoticeCell>& cells,int from,int step) {
    for(int i=from+step;i>=0&&i<static_cast<int>(cells.size());i+=step)
        if(cells[static_cast<size_t>(i)].kind!=NoticeCell::Kind::section)return i;
    return from;
}
int noticeFocus(const std::vector<NoticeCell>& cells,const std::wstring& key,int before) {
    for(size_t i=0;i<cells.size();++i)if(cells[i].key==key)return static_cast<int>(i);
    if(cells.empty()||before<0)return -1;
    const int at=std::min(before,static_cast<int>(cells.size())-1);
    // A section is never the last cell.
    return cells[static_cast<size_t>(at)].kind==NoticeCell::Kind::section?noticeStep(cells,at,1):at;
}
int noticeScrollKept(const std::vector<NoticeCell>& before,const std::vector<NoticeCell>& after,const std::wstring& key,int scroll) {
    const auto find=[&](const std::vector<NoticeCell>& cells){
        return std::find_if(cells.begin(),cells.end(),[&](const NoticeCell& cell){return cell.key==key;});
    };
    const auto was=find(before),is=find(after);
    return was==before.end()||is==after.end()?scroll:std::max(0,scroll+is->top-was->top);
}
std::pair<size_t,size_t> noticeWindow(const std::vector<NoticeCell>& cells,int scroll,int view) {
    const auto first=std::partition_point(cells.begin(),cells.end(),[&](const NoticeCell& cell){return cell.top+cell.height<=scroll;});
    const auto last=std::partition_point(first,cells.end(),[&](const NoticeCell& cell){return cell.top<scroll+view;});
    if(cells.empty())return {};
    // One more on both sides that can be used: a section heading takes no focus.
    int from=static_cast<int>(first-cells.begin()),to=static_cast<int>(last-cells.begin())-1;
    from=noticeStep(cells,from,-1);to=noticeStep(cells,to,1);
    return {static_cast<size_t>(std::max(0,from)),static_cast<size_t>(std::min(to+1,static_cast<int>(cells.size())))};
}
bool noticeDismissRepeated(std::optional<std::uint64_t> previous,std::uint64_t now,std::uint32_t doubleClickTime) {
    return previous&&now-*previous<doubleClickTime;
}
std::wstring noticeTime(long long created,long long now) {
    constexpr long long second=10'000'000,day=86400*second;
    const auto age=now-created;
    if(age<60*second)return L"今";
    if(age<3600*second)return std::to_wstring(age/(60*second))+L" 分前";
    const auto days=now/day-created/day;
    if(days==1)return L"昨日";
    SYSTEMTIME at{};
    const FILETIME value{static_cast<DWORD>(created),static_cast<DWORD>(static_cast<unsigned long long>(created)>>32)};
    if(created<0||!FileTimeToSystemTime(&value,&at))return {};
    if(days)return std::to_wstring(at.wMonth)+L"/"+std::to_wstring(at.wDay);
    wchar_t text[8]{};
    swprintf_s(text,L"%u:%02u",at.wHour,at.wMinute);
    return text;
}
std::wstring noticeText(const std::wstring& text) {
    std::wstring line;
    for(const auto c:text){
        const bool space=c==L' '||c==L'\t'||c==L'\r'||c==L'\n';
        if(!space)line+=c;
        else if(!line.empty()&&line.back()!=L' ')line+=L' ';
    }
    if(!line.empty()&&line.back()==L' ')line.pop_back();
    return line;
}
}
