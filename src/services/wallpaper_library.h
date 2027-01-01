#pragma once
// What the wallpaper page remembers: the pictures used lately and the ones put into the gallery. Lists of paths
// only; nothing here touches a file.
#include <algorithm>
#include <optional>
#include <string>
#include <vector>
#include <windows.h>

namespace dx {
inline constexpr size_t wallpaperHistoryMost=24,wallpaperGalleryMost=80;

inline bool samePath(const std::wstring& a,const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(),static_cast<int>(a.size()),b.c_str(),static_cast<int>(b.size()),TRUE)==CSTR_EQUAL;
}
inline bool holdsPath(const std::vector<std::wstring>& list,const std::wstring& path) {
    return std::any_of(list.begin(),list.end(),[&](const auto& item){return samePath(item,path);});
}
inline bool dropPath(std::vector<std::wstring>& list,const std::wstring& path) {
    return std::erase_if(list,[&](const auto& item){return samePath(item,path);})!=0;
}
// Lists written by earlier versions can hold the same file in two spellings.
inline void dropRepeats(std::vector<std::wstring>& list) {
    std::vector<std::wstring> once;
    for(auto& path:list)if(!holdsPath(once,path))once.push_back(std::move(path));
    list=std::move(once);
}
inline void rememberWallpaper(std::vector<std::wstring>& history,const std::wstring& path) {
    const std::wstring kept=path; // path may be an element of the list.
    dropPath(history,kept);
    history.insert(history.begin(),kept);
    if(history.size()>wallpaperHistoryMost)history.resize(wallpaperHistoryMost);
}
// first: to the front even when it is there already. A full gallery lets go of the last one that is no favorite.
inline void keepInGallery(std::vector<std::wstring>& gallery,const std::vector<std::wstring>& favorites,
    const std::wstring& path,bool first) {
    if(!first&&holdsPath(gallery,path))return;
    const std::wstring kept=path;
    dropPath(gallery,kept);
    gallery.insert(gallery.begin(),kept);
    while(gallery.size()>wallpaperGalleryMost){
        auto last=gallery.end()-1;
        for(auto at=gallery.end()-1;at!=gallery.begin();--at)if(!holdsPath(favorites,*at)){last=at;break;}
        gallery.erase(last);
    }
}
// The wallpaper in use. now: the picture Windows shows. told: Windows has answered, so that no picture means a plain
// colour; before that, the one chosen here last stands in for the answer.
inline const std::wstring& wallpaperInUse(const std::wstring& video,const std::wstring& now,bool told,const std::wstring& chosen) {
    return !video.empty()?video:told||!now.empty()?now:chosen;
}
// Whether choosing it again would change nothing. A video that could not be played is worth another try.
inline bool wallpaperSettled(const std::wstring& path,const std::wstring& shown,bool video,bool playing) {
    return samePath(path,shown)&&(!video||playing);
}
// A video is accepted before its file is read, and may turn out not to be one that can be played.
class VideoTrial {
public:
    // before: the video that was chosen until now, or nothing. While that one is on trial itself, the one before it
    // is what is known to play.
    void begin(const std::wstring& path,const std::wstring& before) {
        if(!open_)before_=before;
        path_=path;
        open_=true;
    }
    void end() {open_=false;before_.clear();path_.clear();}
    bool open() const {return open_;}
    // It could not be played: what to go back to, empty for none. Nothing when it was not on trial.
    std::optional<std::wstring> refused() {
        if(samePath(path_,before_))before_.clear(); // Not again in its own place.
        return interrupted();
    }
    // It ends before anything is known of it: what was known to play. Nothing when it was not on trial.
    std::optional<std::wstring> interrupted() {
        if(!open_)return std::nullopt;
        auto before=std::move(before_);
        end();
        return before;
    }
private:
    std::wstring before_,path_;
    bool open_{};
};
// The one after shown, going round. One that could not be played is passed over, or the way would end before it each
// time: choosing it leads back to shown. Nothing when there is no other.
inline const std::wstring* wallpaperAfter(const std::vector<std::wstring>& offered,const std::wstring& shown,
    const std::vector<std::wstring>& unplayable) {
    const auto at=std::find_if(offered.begin(),offered.end(),[&](const auto& item){return samePath(item,shown);});
    const size_t from=at==offered.end()?0:static_cast<size_t>(at-offered.begin())+1;
    for(size_t step=0;step<offered.size();++step){
        const auto& item=offered[(from+step)%offered.size()];
        if(!samePath(item,shown)&&!holdsPath(unplayable,item))return &item;
    }
    return nullptr;
}
// Adds a picture to the favorites or takes it out. False, and nothing changes, when there is no room for it: the
// settings are read back with no more than that.
inline bool switchFavorite(std::vector<std::wstring>& favorites,const std::wstring& path) {
    const std::wstring kept=path;
    if(dropPath(favorites,kept))return true;
    if(favorites.size()>=wallpaperGalleryMost)return false;
    favorites.push_back(kept);
    return true;
}
inline std::wstring favoritesFull() { return L"お気に入りは "+std::to_wstring(wallpaperGalleryMost)+L" 件までです"; }
// The order on screen stays while the page is open: what is gone leaves, what is new comes first.
inline std::vector<std::wstring> settledOrder(const std::vector<std::wstring>& shown,const std::vector<std::wstring>& now) {
    std::vector<std::wstring> order;
    for(const auto& path:now)if(!holdsPath(shown,path))order.push_back(path);
    for(const auto& path:shown)if(holdsPath(now,path))order.push_back(path);
    return order;
}

// Tiles in columns. All in pixels.
struct TileGrid {
    int width{},columns{3},gap{};
    int tileWidth() const {return std::max(1,(width-gap*(columns-1))/columns);}
    int tileHeight() const {return tileWidth()*9/16;}
    int rows(int count) const {return (count+columns-1)/columns;}
    int content(int count) const {const int n=rows(count);return n?n*tileHeight()+(n-1)*gap:0;}
    RECT tile(int at) const {
        const int x=at%columns*(tileWidth()+gap),y=at/columns*(tileHeight()+gap);
        return {x,y,x+tileWidth(),y+tileHeight()};
    }
};
constexpr int tileStep(int at,int count,WPARAM key,int columns) {
    int next=at;
    switch(key){
    case VK_LEFT:next=at-1;break;
    case VK_RIGHT:next=at+1;break;
    case VK_UP:next=at-columns;break;
    case VK_DOWN:next=at+columns<count||at/columns==(count-1)/columns?at+columns:count-1;break;
    case VK_HOME:next=0;break;
    case VK_END:next=count-1;break;
    }
    return next<0||next>=count?at:next;
}
} // namespace dx
