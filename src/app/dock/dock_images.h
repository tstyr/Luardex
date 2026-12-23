#pragma once
#include "core/common.h"
#include <deque>
#include <memory>
#include <utility>

namespace dx {
// Only the UI owns these references. A grid eviction must not evict a visible Dock icon.
// The caller holds the index lock during sync() and prioritize(), never during drawing.
template<class Image> class DockPictures {
    using Picture=std::shared_ptr<const Image>;
    // At most 14. A pin can be rewritten in another case and stay in its slot, so paths are compared with equal().
    std::vector<std::pair<std::wstring,Picture>> visible_;
    const Picture* shown(const std::wstring& path) const {
        for(const auto& entry:visible_)if(equal(entry.first,path))return &entry.second;
        return nullptr;
    }
public:
    void clear(){visible_.clear();}
    const Image* find(const std::wstring& path) const {
        const auto* picture=shown(path);
        return picture?picture->get():nullptr;
    }
    void prioritize(auto& pending,const auto& items) const {
        for(auto it=items.rbegin();it!=items.rend();++it){
            if(find(it->exe))continue;
            std::erase_if(pending,[&](const auto& target){return equal(target,it->exe);});
            pending.push_front(it->exe);
        }
        // At most 96 grid requests and 14 Dock slots. Drop obsolete work on repeated rebuilds.
        while(pending.size()>110)pending.pop_back();
    }
    void sync(const auto& items,const auto& images,auto&& repaint){
        std::erase_if(visible_,[&](const auto& entry){
            return std::none_of(items.begin(),items.end(),[&](const auto& item){return equal(item.exe,entry.first);});
        });
        for(size_t i=0;i<items.size();++i){
            const auto& path=items[i].exe;
            if(shown(path))continue;
            auto at=images.find(path);
            // It may have been asked for before the path was rewritten.
            if(at==images.end())at=std::find_if(images.begin(),images.end(),
                [&](const auto& entry){return equal(entry.first,path);});
            if(at!=images.end()){
                visible_.emplace_back(path,at->second);
                repaint(i);
            }
        }
    }
};
}
