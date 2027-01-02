#pragma once
#include <string>
#include <vector>

// What was arranged while the widgets are edited, for undo and redo. Nothing here knows about windows.
namespace dx {
inline constexpr size_t widgetHistorySteps=50;
// Where one widget is, as the settings keep it. A built-in one has no plugin, and its id for the widget.
struct WidgetPlace {
    std::wstring plugin,widget,monitor;
    int x{},y{},width{},height{};
    bool automatic{}; // A built-in one that stands in its corner.
    std::wstring size{},style{}; // And the names of its size and look.
    int opacity{};
    bool visible{true}; // Off for one that was taken away, which undoing brings back.
    std::wstring stackId{}; // The stack it is in, and whether it is the one in front there.
    int stackOrder{};
    bool stackActive{true};
    bool mediaLeftAlign{};
    bool mediaShowAlbum{};
    bool mediaCover{};
    bool operator==(const WidgetPlace&) const=default;
};
using WidgetPlaces=std::vector<WidgetPlace>; // Every widget, at one moment.

class WidgetHistory {
public:
    // One operation that took the places from before to after. Operations that follow each other with the
    // same, non-empty run are one step. Nothing is kept of an operation, or a run, that ends where it began.
    void record(const WidgetPlaces& before,const WidgetPlaces& after,const std::wstring& run={}) {
        if(before==after)return;
        undone_.clear();
        if(!run.empty()&&run==run_&&!done_.empty()){
            if(done_.back()==after){done_.pop_back();run_.clear();}
            return;
        }
        endRun();
        run_=run;
        done_.push_back(before);
        // Keep the oldest step while the new run can still return to where it began.
        if(run_.empty())trim();
    }
    // Both take the places as they are and give back those to show. False, and nothing changed, at the end.
    bool undo(WidgetPlaces& places) { return step(done_,undone_,places); }
    bool redo(WidgetPlaces& places) { return step(undone_,done_,places); }
    bool canUndo() const { return !done_.empty(); }
    bool canRedo() const { return !undone_.empty(); }
    void endRun() { run_.clear();trim(); } // Something came between: the next operation is a step of its own.
    void clear() { done_.clear();undone_.clear();run_.clear(); }
private:
    void trim() {
        if(done_.size()>widgetHistorySteps)done_.erase(done_.begin());
    }
    bool step(std::vector<WidgetPlaces>& from,std::vector<WidgetPlaces>& to,WidgetPlaces& places) {
        if(from.empty())return false;
        endRun();
        to.push_back(std::move(places));
        places=std::move(from.back());
        from.pop_back();
        return true;
    }
    std::vector<WidgetPlaces> done_,undone_;
    std::wstring run_;
};
}
