#pragma once
// Runs the rounds of a Monitor on a thread of their own while the panel or the widget is on screen. Nothing wakes
// while neither is. The thread is never waited for: a request may take far longer than the host allows a plugin for
// closing, so the Refresher is not destroyed, and the end of the process is what stops a request under way.
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include "monitor.h"
#include <algorithm>
#include <memory>

namespace gh {
class Watch {
public:
    explicit Watch(std::shared_ptr<Monitor> monitor)
        : monitor_(std::move(monitor)), ticking_(new luardex::Refresher) {} // Never deleted, on purpose.

    void panel(bool open) {
        panel_ = open;
        schedule();
    }
    void widget(bool shown) {
        widget_ = shown;
        schedule();
    }
    // Another repository was chosen: the time of the next round is another one.
    void repoChanged() {
        ticking_->stop();
        schedule();
    }
    bool running() const { return ticking_->running(); }

private:
    void schedule() {
        if (!(panel_ || widget_) || !monitor_->wait()) {
            ticking_->stop();
            return;
        }
        if (ticking_->running()) return;
        ticking_->start(
            [monitor = monitor_] {
                // One wake at the next round; an hour at most, should the clock of Windows be changed.
                const auto wait = monitor->wait().value_or(std::chrono::hours(1));
                return luardex::Refresher::Delay(std::clamp(wait, std::chrono::seconds(1), std::chrono::seconds(3600)));
            },
            [monitor = monitor_] { monitor->refresh(); }, true);
    }

    const std::shared_ptr<Monitor> monitor_;
    luardex::Refresher* const ticking_;
    bool panel_ = false, widget_ = false;
};

// The panel and the widget tell the watch when they come onto the screen and when they leave it.
inline void follow(luardex::Plugin& plugin, Watch& watch) {
    plugin.panelState = [&watch](std::wstring_view, bool open) { watch.panel(open); };
    plugin.widgetState = [&watch](std::wstring_view, bool shown) { watch.widget(shown); };
}
}
