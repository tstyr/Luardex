#pragma once
#include "services/services.h"
#include "services/history.h"
#include "services/notice_dismissal.h"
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
    unsigned long long mediaGeneration{}, noticeGeneration{};
    ULONGLONG lastPoll{};
    unsigned long long arrivals{};
    std::vector<NoticeKey> arrived; // Until takeArrivals().
    bool synced{}, syncing{}, noticeDirty{}, accessRunning{};
    // Reading by ID between list reads. probeFrom is the newest ID known; 0 until one is seen.
    struct Probed { unsigned id{}; long long time{}; ULONGLONG at{}; };
    std::vector<Probed> probed; // found by ID, kept until a list read that started later has seen them
    unsigned probeFrom{};
    DismissedNotices dismissed;
    bool probing{};
    long probeError{};          // the last error logged, so a repeated one is logged once
    void changed(WPARAM reason) const { if (owner) PostMessageW(owner, WM_SERVICE, reason, 0); }
};

namespace service_detail {
winrt::fire_and_forget initMedia(std::shared_ptr<Services::State> state);
// Called with State::lock held.
void unbind(Services::State& state);
void bindNotices(const std::shared_ptr<Services::State>& state);
}
}
