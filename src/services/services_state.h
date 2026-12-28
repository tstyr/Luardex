#pragma once
#include "services/services.h"
#include "services/history.h"
#include "services/notice_session.h"
#include <mutex>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.UI.Notifications.Management.h>

namespace dx {
struct SeekRequest {
    unsigned long long item;
    long long position;
};
struct Services::State {
    explicit State(HWND target);
    mutable std::mutex lock;
    HWND owner{};
    ServiceSnapshot values;
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession session{nullptr};
    winrt::event_token current{}, sessions{}, media{}, playback{}, timeline{}, notification{};
    std::wstring selectedMedia;
    long long reportedPosition{}, timelineUpdated{};
    std::optional<SeekRequest> queuedSeek;
    bool seeking{};
    NoticeHistory history;
    HistoryWriter writer{lock,history,[this]{
        if(values.access==1){values.recent=history.entries;changed(2);}
    }};
    winrt::Windows::UI::Notifications::Management::UserNotificationListener listener{nullptr};
    unsigned long long mediaGeneration{};
    unsigned long long arrivals{};
    NoticeSession inbox;
    void changed(WPARAM reason) const { if (owner) PostMessageW(owner, WM_SERVICE, reason, 0); }
};

namespace service_detail {
winrt::fire_and_forget initMedia(std::shared_ptr<Services::State> state);
// Called with State::lock held.
void unbind(Services::State& state);
void connectNotices(const std::shared_ptr<Services::State>& state, bool ask);
}
}
