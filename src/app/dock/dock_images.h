#pragma once
#include <algorithm>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>

namespace dx {
// Only the UI owns these references. A grid eviction must not evict a visible Dock icon.
// The caller holds the index lock during sync() and prioritize(), never during drawing.
template<class Image> class DockPictures {
    using Picture=std::shared_ptr<const Image>;
    std::unordered_map<std::wstring,Picture> visible_;
public:
    void clear(){visible_.clear();}
    const Image* find(const std::wstring& path) const {
        const auto at=visible_.find(path);
        return at==visible_.end()?nullptr:at->second.get();
    }
    void prioritize(auto& pending,const auto& items) const {
        for(auto it=items.rbegin();it!=items.rend();++it){
            if(find(it->exe))continue;
            std::erase(pending,it->exe);
            pending.push_front(it->exe);
        }
        // At most 96 grid requests and 14 Dock slots. Drop obsolete work on repeated rebuilds.
        while(pending.size()>110)pending.pop_back();
    }
    void sync(const auto& items,const auto& images,auto&& repaint){
        std::erase_if(visible_,[&](const auto& entry){
            return std::none_of(items.begin(),items.end(),[&](const auto& item){return item.exe==entry.first;});
        });
        for(size_t i=0;i<items.size();++i){
            const auto& path=items[i].exe;
            if(visible_.contains(path))continue;
            if(const auto at=images.find(path);at!=images.end()){
                visible_.emplace(path,at->second);
                repaint(i);
            }
        }
    }
};
}
