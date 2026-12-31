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
    struct Entry {
        std::wstring path;
        Picture picture;
        bool refresh{};
    };
    // At most 14. A pin can be rewritten in another case and stay in its slot, so paths are compared with equal().
    std::vector<Entry> visible_;
    static bool usable(const Picture& picture) {
        if(!picture)return false;
        if constexpr(requires{picture->pixels;})return picture->pixels!=nullptr;
        else return true;
    }
    const Entry* shown(const std::wstring& path) const {
        for(const auto& entry:visible_)if(equal(entry.path,path))return &entry;
        return nullptr;
    }
    Entry* shown(const std::wstring& path) {
        for(auto& entry:visible_)if(equal(entry.path,path))return &entry;
        return nullptr;
    }
public:
    void clear(){visible_.clear();}
    const Image* find(const std::wstring& path) const {
        const auto* entry=shown(path);
        return entry?entry->picture.get():nullptr;
    }
    bool needsLoad(const std::wstring& path) const {
        const auto* entry=shown(path);
        return !entry||entry->refresh;
    }
    void markRefresh(const std::wstring& path) {
        if(auto* entry=shown(path))entry->refresh=true;
    }
    void migrate(const std::wstring& oldPath,const std::wstring& newPath) {
        if(equal(oldPath,newPath)){markRefresh(oldPath);return;}
        if(shown(newPath)){markRefresh(newPath);return;}
        if(auto* old=shown(oldPath)){
            old->path=newPath;
            old->refresh=true;
        }
    }
    void prioritize(auto& pending,const auto& items) const {
        for(auto it=items.rbegin();it!=items.rend();++it){
            if(!needsLoad(it->exe))continue;
            std::erase_if(pending,[&](const auto& target){return equal(target,it->exe);});
            pending.push_front(it->exe);
        }
        // At most 96 grid requests and 14 Dock slots. Drop obsolete work on repeated rebuilds.
        while(pending.size()>110)pending.pop_back();
    }
    void sync(const auto& items,const auto& images,auto&& repaint){
        std::erase_if(visible_,[&](const auto& entry){
            return std::none_of(items.begin(),items.end(),[&](const auto& item){return equal(item.exe,entry.path);});
        });
        for(size_t i=0;i<items.size();++i){
            const auto& path=items[i].exe;
            auto* entry=shown(path);
            if(entry&&!entry->refresh)continue;
            auto at=images.find(path);
            // It may have been asked for before the path was rewritten.
            if(at==images.end())at=std::find_if(images.begin(),images.end(),
                [&](const auto& pair){return equal(pair.first,path);});
            if(at==images.end()||!usable(at->second))continue;
            if(entry){
                if(entry->picture==at->second)continue;
                entry->picture=at->second;
                entry->refresh=false;
            }else{
                visible_.push_back({path,at->second,false});
            }
            repaint(i);
        }
    }
};
}
