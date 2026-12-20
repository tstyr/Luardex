#pragma once
#include <windows.h>
#include <string>
#include <unordered_map>

namespace dx {
// Owns the icons it hands out. A handle stays valid until get() is called for a path that is not cached,
// so draw it at once and do not keep it.
class IconCache {
public:
    explicit IconCache(size_t limit=160):limit_(limit){}
    ~IconCache(){clear();}
    IconCache(const IconCache&)=delete;
    IconCache& operator=(const IconCache&)=delete;

    // load(path) returns an icon the cache then owns, or null, which is remembered as well.
    template<class Load> HICON get(const std::wstring& path,Load&& load){
        if(const auto found=icons_.find(path);found!=icons_.end())return found->second;
        if(path.empty())return nullptr;
        if(icons_.size()>=limit_)clear(); // Start again instead of refusing every later target.
        return icons_.emplace(path,load(path)).first->second;
    }
    void clear(){
        for(auto& [path,icon]:icons_)if(icon)DestroyIcon(icon);
        icons_.clear();
    }
    size_t size() const {return icons_.size();}

private:
    size_t limit_;
    std::unordered_map<std::wstring,HICON> icons_;
};
}
