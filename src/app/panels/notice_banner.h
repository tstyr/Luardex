#pragma once
// What the bar shows when notifications arrive, and the apps that are left out of it. No windows here.
#include "app/panels/notice_view.h"

namespace dx {
struct NoticeBanner {
    Notice notice;  // The newest.
    size_t more{};  // Others of the same app that came while it was shown.
};
// An entry of Config::quietNotices: the ID of the app, a line break and its name. Either can be missing. The ID
// decides; the name is for the settings page, and stands in for an app without an ID.
inline std::wstring quietEntry(const Notice& notice) {return notice.source+L"\n"+noticeText(notice.app);}
inline std::wstring quietName(const std::wstring& entry) {
    const auto end=entry.find(L'\n');
    if(end==std::wstring::npos||end+1==entry.size())return entry.substr(0,end);
    return entry.substr(end+1);
}
inline bool sameQuietApp(const std::wstring& a,const std::wstring& b) {
    const auto source=[](const std::wstring& entry){return entry.substr(0,entry.find(L'\n'));};
    const auto first=source(a);
    return first==source(b)&&(!first.empty()||a==b);
}
inline bool noticeQuiet(const std::vector<std::wstring>& quiet,const Notice& notice) {
    const auto entry=quietEntry(notice);
    return std::any_of(quiet.begin(),quiet.end(),[&](const std::wstring& other){return sameQuietApp(entry,other);});
}
// shown: the banner that is still on screen. rows are the notices, newest first, and arrived those that just came.
// Nothing when only quiet apps had something: what is shown then stays.
inline std::optional<NoticeBanner> nextBanner(const std::optional<NoticeBanner>& shown,const std::vector<Notice>& rows,
    const std::vector<NoticeKey>& arrived,const std::vector<std::wstring>& quiet) {
    std::optional<NoticeBanner> next;
    for(const auto& notice:rows){
        if(std::find(arrived.begin(),arrived.end(),keyOf(notice))==arrived.end()||noticeQuiet(quiet,notice))continue;
        if(!next)next=NoticeBanner{notice};
        else if(noticeGroup(notice)==noticeGroup(next->notice))++next->more;
    }
    if(next&&shown&&noticeGroup(shown->notice)==noticeGroup(next->notice))next->more+=shown->more+1;
    return next;
}
}
