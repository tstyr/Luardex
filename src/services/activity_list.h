#pragma once
// The tasks that the pill of the top bar and its list tell about: what a task is called, how far it is, which one
// the pill shows, and when one is forgotten. Standard library only: tests/portable builds it. Nothing here is
// saved or logged; the names come from other programs and can be private.
#include "app/bar/activity_pill.h"
#include "plugins/plugin_text.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
enum class ActivityState : std::uint8_t { running, waiting, done, failed };
constexpr bool activityOver(ActivityState state) { return state==ActivityState::done||state==ActivityState::failed; }

struct ActivityItem {
    std::wstring source; // Who told of it: empty for Luardex itself. The name is its own only within one source.
    std::wstring name;
    std::optional<int> percent;
    ActivityState state{};
    std::uint64_t changed{}; // When it was last told of, in milliseconds.
    bool operator==(const ActivityItem&) const=default;
};

inline constexpr std::size_t activityNameMost=40; // UTF-16 code units.
inline constexpr std::size_t activityMost=12;     // Of all sources together.
inline constexpr std::uint64_t activityDoneShown=8000, activityFailedShown=60000; // On the pill, after the end.
inline constexpr std::uint64_t activityKept=12*60*60*1000ull; // A program that died says nothing any more.

// A name as it can be shown in one line; empty when nothing of it is left. Never half of a surrogate pair.
inline std::wstring activityName(std::wstring_view written) {
    std::wstring spaced(written.substr(0,1024));
    for(auto& c:spaced)if(c==L'\t'||c==L'\r'||c==L'\n')c=L' ';
    auto name=pluginShownText(spaced).text;
    const auto first=name.find_first_not_of(L' ');
    if(first==std::wstring::npos)return {};
    name=name.substr(first,name.find_last_not_of(L' ')-first+1);
    if(name.size()>activityNameMost){
        name.resize(activityNameMost-1);
        if(name.back()>=0xd800&&name.back()<=0xdbff)name.pop_back();
        name+=L'\u2026';
    }
    return name;
}

// What one call of the command line asks for.
struct ActivityUpdate {
    std::wstring name;
    std::optional<int> percent;
    ActivityState state{};
    bool clear{};
    bool operator==(const ActivityUpdate&) const=default;
};
// The words after --activity: a name, and then nothing, a number from 0 to 100, wait, done, fail or clear.
inline std::optional<ActivityUpdate> parseActivity(const std::vector<std::wstring>& words) {
    if(words.empty()||words.size()>2)return std::nullopt;
    ActivityUpdate update;
    update.name=activityName(words[0]);
    if(update.name.empty())return std::nullopt;
    if(words.size()==1)return update;
    const auto& value=words[1];
    if(value==L"wait")update.state=ActivityState::waiting;
    else if(value==L"done")update.state=ActivityState::done;
    else if(value==L"fail")update.state=ActivityState::failed;
    else if(value==L"clear")update.clear=true;
    else{
        if(value.empty()||value.size()>3)return std::nullopt;
        int number=0;
        for(const auto c:value){
            if(c<L'0'||c>L'9')return std::nullopt;
            number=number*10+(c-L'0');
        }
        if(number>100)return std::nullopt;
        update.percent=number;
    }
    return update;
}

// The same as a message to the instance that runs: a word for the kind, one for the progress, then the name.
inline constexpr std::uint32_t activityMessage=0x4c584131; // "LXA1"
inline std::wstring packActivity(const ActivityUpdate& update) {
    std::wstring packed;
    packed+=static_cast<wchar_t>(update.clear?L'c':L'0'+static_cast<int>(update.state));
    packed+=static_cast<wchar_t>(update.percent?*update.percent+1:0);
    return packed+update.name;
}
// Any program can send it, so everything in it is looked at again.
inline std::optional<ActivityUpdate> unpackActivity(std::wstring_view packed) {
    if(packed.size()<3||packed.size()>activityNameMost+2)return std::nullopt;
    ActivityUpdate update;
    const wchar_t kind=packed[0];
    if(kind==L'c')update.clear=true;
    else if(kind>=L'0'&&kind<=L'3')update.state=static_cast<ActivityState>(kind-L'0');
    else return std::nullopt;
    const auto progress=static_cast<unsigned>(packed[1]);
    if(progress>101)return std::nullopt;
    if(progress)update.percent=static_cast<int>(progress)-1;
    update.name=activityName(packed.substr(2));
    return update.name.empty()?std::nullopt:std::optional(std::move(update));
}

class ActivityList {
public:
    // In the order in which they began.
    const std::vector<ActivityItem>& items() const { return items_; }

    // False when there is no room: what is under way is not pushed out by more of it.
    bool set(std::wstring_view source,const ActivityUpdate& update,std::uint64_t now) {
        if(update.clear){ remove(source,update.name); return true; }
        auto found=find(source,update.name);
        if(found==items_.end()){
            if(items_.size()>=activityMost){
                const auto over=std::min_element(items_.begin(),items_.end(),[](const auto& a,const auto& b){
                    const bool first=activityOver(a.state),second=activityOver(b.state);
                    return first!=second?first:a.changed<b.changed;
                });
                if(!activityOver(over->state))return false;
                items_.erase(over);
            }
            items_.push_back({std::wstring(source),update.name});
            found=items_.end()-1;
        }else if(activityOver(found->state)&&!activityOver(update.state)){
            // It begins anew, behind those that go on.
            std::rotate(found,found+1,items_.end());
            found=items_.end()-1;
        }
        found->percent=update.percent;
        found->state=update.state;
        found->changed=now;
        return true;
    }
    void remove(std::wstring_view source,std::wstring_view name) {
        if(const auto found=find(source,name);found!=items_.end())items_.erase(found);
    }
    void removeSource(std::wstring_view source) {
        std::erase_if(items_,[&](const auto& item){return item.source==source;});
    }
    void removeOver() { std::erase_if(items_,[](const auto& item){return activityOver(item.state);}); }

    // Takes out what nobody has told of for long. True if something went.
    bool expire(std::uint64_t now) {
        return std::erase_if(items_,[&](const auto& item){return now-item.changed>=activityKept;})>0;
    }

    // The one that the pill is for: what waits for the user, then a failure, a success just now, and what runs.
    const ActivityItem* shown(std::uint64_t now) const {
        const ActivityItem* best=nullptr;
        int rank=0;
        for(const auto& item:items_){
            const auto age=now-item.changed;
            const int of=item.state==ActivityState::waiting?4:
                item.state==ActivityState::failed?(age<activityFailedShown?3:0):
                item.state==ActivityState::done?(age<activityDoneShown?2:0):1;
            if(of&&(of>rank||(of==rank&&item.changed>=best->changed))){ best=&item; rank=of; }
        }
        return best;
    }
    // Milliseconds until the pill or the list changes by itself; nothing while there is nothing to wait for.
    std::optional<std::uint64_t> next(std::uint64_t now) const {
        std::optional<std::uint64_t> soonest;
        for(const auto& item:items_){
            const auto age=now-item.changed;
            const auto shownFor=item.state==ActivityState::done?activityDoneShown:
                item.state==ActivityState::failed?activityFailedShown:0;
            const auto left=age<shownFor?shownFor-age:age<activityKept?activityKept-age:0;
            if(!soonest||left<*soonest)soonest=left;
        }
        return soonest;
    }
    // How many go on or wait beside the one that is shown.
    std::size_t others(const ActivityItem* one) const {
        return static_cast<std::size_t>(std::count_if(items_.begin(),items_.end(),[&](const auto& item){
            return &item!=one&&!activityOver(item.state);
        }));
    }
private:
    std::vector<ActivityItem>::iterator find(std::wstring_view source,std::wstring_view name) {
        return std::find_if(items_.begin(),items_.end(),[&](const auto& item){return item.source==source&&item.name==name;});
    }
    std::vector<ActivityItem> items_;
};

// What stands beside the name in the list and on the pill.
inline std::wstring_view activityWord(ActivityState state) {
    switch(state){
    case ActivityState::waiting:return L"返事待ち";
    case ActivityState::done:return L"完了";
    case ActivityState::failed:return L"失敗";
    default:return L"進行中";
    }
}
} // namespace dx
