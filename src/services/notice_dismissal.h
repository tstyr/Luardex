#pragma once
#include "services/services.h"
#include <algorithm>
#include <vector>

namespace dx {
// Notices the user closed. They leave the list at once, while Windows takes its time: removing one crosses
// processes, and the list read that confirms it took 5-6 s on Windows 11 Build 26300. Until a read that began
// after the removal, older reads may still hold them. If such a later read does too, Windows kept the notice.
class DismissedNotices {
public:
    bool add(const NoticeKey& key) {
        if(hides(key))return false;
        entries_.push_back({key});
        return true;
    }
    // Windows was asked to remove it at this point in the session. Only the next list read tells: an error
    // can also mean that the notice was gone already.
    void asked(const NoticeKey& key,unsigned long long at) {
        for(auto& entry:entries_)if(entry.key==key){entry.asked=true;entry.at=at;}
    }
    bool hides(const NoticeKey& key) const {
        return std::any_of(entries_.begin(),entries_.end(),[&](const Entry& entry){return entry.key==key;});
    }
    // Takes the closed notices out of a list whose read began at that point. Returns the ones Windows kept: they
    // stay in the list and are shown again, but they did not just arrive.
    std::vector<NoticeKey> reconcile(std::vector<Notice>& list,unsigned long long readBegan) {
        std::vector<NoticeKey> kept;
        std::erase_if(entries_,[&](const Entry& entry){
            if(!entry.asked||entry.at>=readBegan)return false;
            if(std::any_of(list.begin(),list.end(),[&](const Notice& notice){return keyOf(notice)==entry.key;}))
                kept.push_back(entry.key);
            return true;
        });
        std::erase_if(list,[&](const Notice& notice){return hides(keyOf(notice));});
        return kept;
    }
    void clear() {entries_.clear();}
    size_t size() const {return entries_.size();}
private:
    struct Entry {NoticeKey key;bool asked{};unsigned long long at{};};
    std::vector<Entry> entries_;
};
}
