#pragma once
// Which rows the mixer shows for a snapshot, where they are and how the list scrolls. No windows here.
#include "services/audio_mixer.h"
#include <algorithm>
#include <map>
#include <set>

namespace dx {
struct MixerRow {
    enum class Kind { output,master,app,none }; // none: an output on which no app plays.
    Kind kind{};
    size_t device{},app{};  // Places in the snapshot.
    int top{},height{};
    std::wstring key;       // The same for the same thing in every snapshot.
};
struct MixerSizes { int output{36},row{40},none{32},gap{10}; };
struct MixerRows { std::vector<MixerRow> rows; int height{}; };

inline MixerRows mixerRows(const AudioSnapshot& audio,const std::set<std::wstring>& collapsed,const MixerSizes& sizes) {
    MixerRows result;
    const auto add=[&](MixerRow::Kind kind,size_t device,size_t app,int height,std::wstring key){
        result.rows.push_back({kind,device,app,result.height,height,std::move(key)});
        result.height+=height;
    };
    for(size_t d=0;d<audio.devices.size();++d){
        const auto& id=audio.devices[d].id;
        if(d)result.height+=sizes.gap;
        add(MixerRow::Kind::output,d,0,sizes.output,L"output\n"+id);
        add(MixerRow::Kind::master,d,0,sizes.row,L"master\n"+id);
        if(collapsed.contains(id))continue;
        bool any=false;
        for(size_t a=0;a<audio.apps.size();++a)if(audio.apps[a].device==id){
            add(MixerRow::Kind::app,d,a,sizes.row,L"app\n"+audio.apps[a].key());
            any=true;
        }
        if(!any)add(MixerRow::Kind::none,d,0,sizes.none,L"none\n"+id);
    }
    return result;
}
inline bool sameMixerRows(const std::vector<MixerRow>& a,const std::vector<MixerRow>& b) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const MixerRow& x,const MixerRow& y){
        return x.key==y.key&&x.top==y.top&&x.height==y.height;
    });
}

// What each app is called in the list: the second and later ones of a name on one output get a number.
inline std::vector<std::wstring> mixerNames(const AudioSnapshot& audio) {
    std::map<std::pair<std::wstring,std::wstring>,int> seen;
    std::vector<std::wstring> names;
    for(const auto& app:audio.apps){
        const int count=++seen[{app.device,app.name}];
        names.push_back(count==1?app.name:app.name+L" ("+std::to_wstring(count)+L")");
    }
    return names;
}
inline size_t mixerAppCount(const AudioSnapshot& audio,const std::wstring& device) {
    return static_cast<size_t>(std::count_if(audio.apps.begin(),audio.apps.end(),[&](const AudioApp& a){return a.device==device;}));
}
inline int mixerPercent(float volume) { return std::clamp(static_cast<int>(volume*100+.5f),0,100); }

// The list seen through a window of view pixels.
constexpr int mixerScrollLimit(int content,int view) { return content>view?content-view:0; }
constexpr int mixerScrollClamp(int scroll,int content,int view) {
    const int limit=mixerScrollLimit(content,view);
    return scroll<0?0:scroll>limit?limit:scroll;
}
// The smallest scroll that brings top..top+height into the window.
constexpr int mixerScrollTo(int scroll,int view,int top,int height) {
    return top<scroll?top:top+height>scroll+view?top+height-view:scroll;
}
struct MixerThumb { int top{},height{}; };
constexpr MixerThumb mixerThumb(int scroll,int content,int view,int least) {
    if(content<=view||view<=0)return {};
    int height=static_cast<int>(static_cast<long long>(view)*view/content);
    height=height<least?(least<view?least:view):height;
    const int travel=view-height,limit=content-view;
    return {static_cast<int>(static_cast<long long>(travel)*scroll/limit),height};
}
constexpr int mixerScrollAtThumb(int thumbTop,int content,int view,int least) {
    const int travel=view-mixerThumb(0,content,view,least).height;
    return travel>0?mixerScrollClamp(static_cast<int>(static_cast<long long>(thumbTop)*(content-view)/travel),content,view):0;
}

// A turn of the wheel that began on the list goes on scrolling it when a slider comes under the pointer, and one
// that began on a slider stays with it. Only a pause lets the wheel choose again.
struct MixerWheel {
    static constexpr ULONGLONG pauseMs=350;
    std::wstring slider; // The row whose volume it moves; empty while it scrolls.
    ULONGLONG at{};
    int remainder{};
    void turn(const std::wstring& under,ULONGLONG now) {
        if(!at||now-at>pauseMs){slider=under;remainder=0;}
        at=now;
    }
};
} // namespace dx
