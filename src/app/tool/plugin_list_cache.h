#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

// The installed plugins as the plugin page last read them, so that making the page again, as after typing, a switch
// or turning a page of the gallery, reads no file. For showing only: turning a plugin on, saving its settings,
// placing its widget and starting it read the files as they are then, and never decide from what is kept here.
namespace dx {
// What is handed out does not change. Each reading has a generation: one begun before the kept list was dropped, or
// for another folder, is not kept. An empty list is not kept either, as discoverPlugins also answers with one when
// it could not read the folder. Used by one thread.
template<class List>
class PluginListCache {
public:
    using Snapshot=std::shared_ptr<const List>;
    // Null when the folder has to be read.
    Snapshot kept(const std::filesystem::path& folder) const { return folder==folder_?kept_:Snapshot{}; }
    // Before a reading; what it returns is given to keep().
    uint64_t begin(const std::filesystem::path& folder) {
        if(folder!=folder_){folder_=folder;invalidate();}
        return generation_;
    }
    // False for a reading that came too late.
    bool keep(uint64_t generation,Snapshot read) {
        if(generation!=generation_)return false;
        kept_=read&&!read->empty()?std::move(read):Snapshot{};
        return true;
    }
    // The files may have changed, or the page was left.
    void invalidate() { ++generation_;kept_.reset(); }
    // Reads the files as they are now. What was kept is dropped first, so it does not stay where the reading fails.
    template<class Read>
    Snapshot reread(const std::filesystem::path& folder,Read&& read) {
        invalidate();
        const auto generation=begin(folder);
        Snapshot list=std::make_shared<const List>(read(folder));
        keep(generation,list);
        return list;
    }
    template<class Read>
    Snapshot get(const std::filesystem::path& folder,Read&& read) {
        if(auto have=kept(folder))return have;
        return reread(folder,std::forward<Read>(read));
    }
private:
    std::filesystem::path folder_;
    uint64_t generation_{};
    Snapshot kept_;
};

// That of the plugin page, in plugin_settings.cpp; for the thread of the windows. Hold what is returned for as long
// as something points into it: the page can drop it meanwhile.
struct PluginManifestResult;
using PluginPageList=std::shared_ptr<const std::vector<PluginManifestResult>>;
PluginPageList shownPluginList(); // What was last read, or the files where nothing is kept.
PluginPageList readPluginList();  // The files as they are now, which the page then shows as well.
void forgetPluginList();
}
