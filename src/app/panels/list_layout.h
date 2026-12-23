#pragma once
// Where the rows of a list page lie and how the list scrolls. No windows here.
#include "graphics/design.h"
#include <algorithm>
#include <string>
#include <vector>

namespace dx {
struct ListRow {
    enum class Kind { heading,item,note };
    Kind kind{Kind::item};
    std::wstring key;       // The same for the same thing in every update.
    std::wstring name;
    std::wstring detail;    // Small, at the right.
    std::wstring action;    // What its button does; without one the row only tells something.
    ui::Glyph glyph{};
    int bars{-1};           // 0 to 3: drawn as the strength of a signal instead of the glyph.
    bool current{};         // In use: marked by the weight, a word and the accent.
    bool quiet{};           // Not within reach.
    bool locked{};
    bool away{};            // Its button leads to Windows instead of doing it here.
    bool below{};           // A note on the row above it.
    bool checked{};         // A small check after the name.
    wchar_t symbol{};       // In the plugin icon font, instead of the glyph.
    bool operator==(const ListRow&) const=default;
};
struct ListSizes { int heading{32},item{42},note{30}; };
struct ListPlace { int top{},height{}; };

inline std::vector<ListPlace> listPlaces(const std::vector<ListRow>& rows,const ListSizes& sizes) {
    std::vector<ListPlace> places;
    int top=0;
    for(const auto& row:rows){
        const int height=row.kind==ListRow::Kind::heading?sizes.heading:row.kind==ListRow::Kind::item?sizes.item:sizes.note;
        places.push_back({top,height});
        top+=height;
    }
    return places;
}
inline bool sameListRows(const std::vector<ListRow>& a,const std::vector<ListRow>& b) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const ListRow& x,const ListRow& y){
        return x.kind==y.kind&&x.key==y.key&&x.action.empty()==y.action.empty();
    });
}
// Whether the page still offers what the button of `pressed` said.
inline bool stillOffered(const std::vector<ListRow>& rows,const ListRow& pressed) {
    return std::any_of(rows.begin(),rows.end(),[&](const ListRow& row){
        return row.key==pressed.key&&row.action==pressed.action&&row.name==pressed.name;
    });
}

constexpr int listScrollClamp(int scroll,int content,int view) {
    const int limit=content>view?content-view:0;
    return scroll<0?0:scroll>limit?limit:scroll;
}
// The smallest scroll that brings top..top+height into the window.
constexpr int listScrollTo(int scroll,int view,int top,int height) {
    return top<scroll?top:top+height>scroll+view?top+height-view:scroll;
}
struct ListThumb { int top{},height{}; };
constexpr ListThumb listThumb(int scroll,int content,int view,int least) {
    if(content<=view||view<=0)return {};
    int height=static_cast<int>(static_cast<long long>(view)*view/content);
    height=height<least?(least<view?least:view):height;
    return {static_cast<int>(static_cast<long long>(view-height)*scroll/(content-view)),height};
}
constexpr int listScrollAtThumb(int thumbTop,int content,int view,int least) {
    const int travel=view-listThumb(0,content,view,least).height;
    return travel>0?listScrollClamp(static_cast<int>(static_cast<long long>(thumbTop)*(content-view)/travel),content,view):0;
}
} // namespace dx
