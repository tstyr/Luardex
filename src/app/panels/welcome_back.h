#pragma once
// What the card says when the user unlocks Windows: how much came while they were away. Numbers and the names of apps
// and tasks only, never the text of a notification. No windows here, and nothing of it is saved or logged.
#include "app/panels/notice_banner.h"
#include "services/activity_list.h"

namespace dx {
inline constexpr std::uint64_t welcomeAfter=60*1000;  // A shorter absence needs no summary.
inline constexpr std::uint64_t welcomeLate=10*1000;   // Notices of the absence can still be read this long after it.
inline constexpr std::uint64_t welcomeShown=15*1000;
inline constexpr std::size_t welcomeNamesMost=3;

struct WelcomeLine {
    enum class Kind { notices,waiting,failed,done };
    Kind kind{};
    std::size_t count{};
    std::vector<std::wstring> names; // The first few.
    std::size_t others{};            // Apps or tasks that are not named.
    bool operator==(const WelcomeLine&) const=default;
};
struct WelcomeCard {
    std::uint64_t away{}; // In milliseconds.
    std::vector<WelcomeLine> lines;
    bool has(WelcomeLine::Kind kind) const {
        return std::any_of(lines.begin(),lines.end(),[&](const auto& line){return line.kind==kind;});
    }
    bool tasks() const { return has(WelcomeLine::Kind::waiting)||has(WelcomeLine::Kind::failed)||has(WelcomeLine::Kind::done); }
};

struct Absence {
    long long since{};          // By the clock, in the unit of FILETIME, as the notices have it.
    std::uint64_t sinceTicks{}; // The same moment for the tasks.
    std::uint64_t away{};       // How long it was.
};

// notices: newest first. Those of quiet apps do not count. A task that waits counts since whenever it waits; one that
// is over only when it ended during the absence. No line: there is nothing to say.
inline WelcomeCard welcomeCard(const Absence& absence,const std::vector<Notice>& notices,const std::vector<std::wstring>& quiet,
    const std::vector<ActivityItem>& tasks) {
    WelcomeCard card{absence.away,{}};
    struct App { std::wstring group,name; std::size_t count{}; };
    std::vector<App> apps;
    WelcomeLine came{WelcomeLine::Kind::notices};
    for(const auto& notice:notices){
        if(notice.time<absence.since||noticeQuiet(quiet,notice))continue;
        ++came.count;
        const auto group=noticeGroup(notice);
        const auto known=std::find_if(apps.begin(),apps.end(),[&](const App& app){return app.group==group;});
        if(known!=apps.end())++known->count;
        else apps.push_back({group,noticeText(notice.app),1});
    }
    std::stable_sort(apps.begin(),apps.end(),[](const App& a,const App& b){return a.count>b.count;});
    for(const auto& app:apps){
        if(app.name.empty()||came.names.size()==welcomeNamesMost)++came.others;
        else came.names.push_back(app.count>1?app.name+L" "+std::to_wstring(app.count):app.name);
    }
    if(came.count)card.lines.push_back(std::move(came));
    const auto add=[&](WelcomeLine::Kind kind,ActivityState state){
        WelcomeLine line{kind};
        for(const auto& task:tasks){
            if(task.state!=state||(activityOver(state)&&task.changed<absence.sinceTicks))continue;
            ++line.count;
            if(line.names.size()==welcomeNamesMost)++line.others;
            else line.names.push_back(task.name);
        }
        if(line.count)card.lines.push_back(std::move(line));
    };
    add(WelcomeLine::Kind::waiting,ActivityState::waiting);
    add(WelcomeLine::Kind::failed,ActivityState::failed);
    add(WelcomeLine::Kind::done,ActivityState::done);
    return card;
}

// The head of a line, and what stands below it.
inline std::wstring welcomeTitle(const WelcomeLine& line,bool english) {
    const auto number=std::to_wstring(line.count);
    if(english){
        const auto some=[&](const wchar_t* one,const wchar_t* many){return number+(line.count==1?one:many);};
        switch(line.kind){
        case WelcomeLine::Kind::notices:return some(L" notification",L" notifications");
        case WelcomeLine::Kind::waiting:return some(L" task waiting for you",L" tasks waiting for you");
        case WelcomeLine::Kind::failed:return some(L" task failed",L" tasks failed");
        case WelcomeLine::Kind::done:return some(L" task finished",L" tasks finished");
        }
    }
    switch(line.kind){
    case WelcomeLine::Kind::notices:return L"通知 "+number+L" 件";
    case WelcomeLine::Kind::waiting:return L"返事を待つ作業 "+number+L" 件";
    case WelcomeLine::Kind::failed:return L"失敗した作業 "+number+L" 件";
    case WelcomeLine::Kind::done:return L"終わった作業 "+number+L" 件";
    }
    return {};
}
inline std::wstring welcomeDetail(const WelcomeLine& line,bool english) {
    std::wstring text;
    for(const auto& name:line.names)text+=(text.empty()?L"":english?L", ":L"、")+name;
    if(line.others&&!text.empty())text+=english?L" and "+std::to_wstring(line.others)+L" more":L" ほか "+std::to_wstring(line.others);
    return text;
}
inline std::wstring welcomeAway(std::uint64_t ms,bool english) {
    const auto minutes=ms/60000,hours=minutes/60;
    const auto h=std::to_wstring(hours),m=std::to_wstring(minutes%60);
    if(hours>=24)return english?L"Away for over a day":L"1 日以上の離席";
    if(!hours)return english?L"Away "+m+L" min":m+L" 分の離席";
    if(minutes%60==0)return english?L"Away "+h+L" h":h+L" 時間の離席";
    return english?L"Away "+h+L" h "+m+L" min":h+L" 時間 "+m+L" 分の離席";
}
} // namespace dx
