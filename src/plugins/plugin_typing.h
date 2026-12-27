#pragma once
// The order in which a plugin is told what the user does on one surface. The text of a live field waits until typing
// pauses; whatever else the user does there meanwhile must not reach the plugin before it.
#include "plugins/plugin_host.h"

namespace dx {
// Takes out of the queue of a surface what input makes pointless: the values a slider went through, and the text of a
// field before it was finished. A finished text always goes, and so does one after which something else was done: the
// plugin is not to be told of that without the text.
template<class Queue,class OnSurface>
void dropOvertaken(Queue& queue,const PluginPanelInput& input,OnSurface onSurface) {
    bool followed=false;
    for(size_t at=queue.size();at-->0;){
        if(!onSurface(queue[at]))continue;
        const PluginPanelInput& waiting=queue[at].input;
        if(waiting.id!=input.id){followed=true;continue;}
        if((input.number&&waiting.number)||(input.text&&waiting.text&&!waiting.committed&&!followed))
            queue.erase(queue.begin()+static_cast<std::ptrdiff_t>(at));
    }
}

class LiveTyping {
public:
    const std::wstring& field() const { return waiting_.id; } // Empty while nothing waits.
    // What a live field holds now. Returns what another one still held back, to be sent at once.
    std::optional<PluginPanelInput> typed(const std::wstring& id,std::wstring text) {
        auto other=waiting_.id==id?std::nullopt:take();
        waiting_.id=id;
        waiting_.text=std::move(text);
        return other;
    }
    // Typing has paused, or the field closes.
    std::optional<PluginPanelInput> take() {
        confirmed_={}; // What was kept of a composition goes with what it was kept of.
        if(waiting_.id.empty())return std::nullopt;
        return std::exchange(waiting_,{});
    }
    // The user took the text back or the field is gone.
    void drop() { waiting_={};confirmed_={}; }
    bool holdsText() const { return waiting_.text||confirmed_.text; } // Something typed is still kept here.
    // An input method begins to write into a field: what waits for it now is all that is confirmed there.
    void composes() { confirmed_=waiting_; }
    // The view goes away. While an input method is composing, only what was confirmed before is still told.
    std::optional<PluginPanelInput> leave(bool composing) {
        if(composing)waiting_=confirmed_.id==waiting_.id?confirmed_:PluginPanelInput{};
        return take();
    }
    // What to send for next, in order. Its own field's older text would only repeat it.
    std::vector<PluginPanelInput> before(PluginPanelInput next) {
        std::vector<PluginPanelInput> inputs;
        if(waiting_.id==next.id)drop();
        if(auto text=take())inputs.push_back(std::move(*text));
        inputs.push_back(std::move(next));
        return inputs;
    }
private:
    PluginPanelInput waiting_,confirmed_;
};
}
