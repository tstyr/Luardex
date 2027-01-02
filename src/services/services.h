#pragma once
#include "services/app_catalog.h"
#include "services/config.h"
#include "services/metrics.h"
#include <chrono>
#include <deque>
#include <memory>
#include <optional>

namespace dx {
struct Notice {
    unsigned id{};
    long long time{};
    std::wstring app, title, body, source;
};
using NoticeKey=std::pair<unsigned,long long>; // id and creation time
inline NoticeKey keyOf(const Notice& notice) {return {notice.id,notice.time};}
struct NowPlaying {
    std::wstring title, artist, album, app;
    bool playing{}, toggle{}, next{}, previous{}, seek{};
    long long position{}, length{}, start{};
    long long minSeek{}, maxSeek{};
    ULONGLONG positionAt{};
    double rate{1.0};
    unsigned long long item{};
    std::optional<long long> pendingPosition;
    std::vector<BYTE> artwork;

    bool canSeek() const { return seek&&length>0&&maxSeek>minSeek; }
    long long positionNow(ULONGLONG now) const {
        const auto elapsed=playing&&positionAt&&now>positionAt?(now-positionAt)*10000.0*rate:0.0;
        return elapsed>=length-position?length:position+static_cast<long long>(elapsed);
    }
};
// Timing of the newest arrival, for the latency log. It holds no notification content.
struct NoticeArrival {
    unsigned long long sequence{};
    long long waitMs{}, fetchMs{}, windowsMs{}, beforePaintMs{};
    std::chrono::steady_clock::time_point posted{};
    bool byId{}; // found by reading the next IDs, not by the list read
};
struct ServiceSnapshot {
    NoticeArrival arrival;
    NowPlaying media;
    std::vector<std::wstring> mediaSources;
    std::vector<Notice> notices;
    size_t unread{};
    std::deque<Notice> recent;
    bool identity{}, mediaReady{}, notificationEnabled{};
    int access{-1};
};
class Services {
public:
    explicit Services(HWND owner);
    ~Services();
    void start(bool notifications);
    void requestNotifications();
    void stopNotifications();
    void checkPermission();
    // Polling is needed without package identity, and to retry a failed read.
    bool wantsNotificationPolling() const;
    void pollNotifications(bool hidden);
    static int probeNotifications();
    // Out of the list at once, and out of Windows in the background. One that Windows keeps comes back.
    void closeNotifications(const std::vector<NoticeKey>& keys);
    void removeFromHistory(const std::vector<NoticeKey>& keys);
    void persistHistory(bool enabled);
    // For an end of the process without this object's destructor. False: history may not be on disk.
    bool waitForHistory(std::chrono::milliseconds limit);
    // The notices that came since the last call. Several arrivals can wait in one message.
    std::vector<NoticeKey> takeArrivals();
    void markRead();
    void selectMedia(const std::wstring& source);
    void transport(int command);
    void seekMedia(unsigned long long item, long long position);
    ServiceSnapshot snapshot() const;
    struct State;
private:
    std::shared_ptr<State> state_;
};
}
