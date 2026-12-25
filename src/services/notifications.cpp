#include "services/services_state.h"
#include "core/storage.h"
#include "services/notice_timing.h"
#include <optional>
#include <utility>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Notifications.h>

namespace dx {
using namespace winrt;
using namespace winrt::Windows::UI::Notifications;
using namespace winrt::Windows::UI::Notifications::Management;

namespace {
using S = Services::State;
// The Win32 headers declare a UserNotification of their own.
using ToastItem = winrt::Windows::UI::Notifications::UserNotification;
// Parsing crosses processes. A notification without the generic toast binding has no text to show.
std::optional<Notice> readNotice(const ToastItem& notification, unsigned id, long long created) {
    auto binding = notification.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric());
    if (!binding) return std::nullopt;
    auto words = binding.GetTextElements();
    Notice notice{id, created, L"不明なアプリ", {}, {}, {}};
    // A removed app has no information left; its notification is still shown.
    try { notice.app=notification.AppInfo().DisplayInfo().DisplayName(); } catch(...) {}
    try { notice.source=notification.AppInfo().AppUserModelId(); } catch(...) {}
    for (uint32_t i = 0; i < words.Size(); ++i) {
        auto text = words.GetAt(i).Text();
        if (!i) notice.title = text;
        else { if (!notice.body.empty()) notice.body += L" "; notice.body += text; }
    }
    notice.title.resize(std::min<size_t>(notice.title.size(),256));
    notice.body.resize(std::min<size_t>(notice.body.size(),2048));
    return notice;
}
bool sameNotice(const Notice& a, const Notice& b) { return a.id == b.id && a.time == b.time; }
// Called with State::lock held. Returns whether history gained an entry.
bool collect(S& state, const Notice& notice) {
    if (!state.history.accept(notice)) return false;
    if (std::any_of(state.history.entries.begin(), state.history.entries.end(),
        [&](const Notice& item) { return sameNotice(item, notice); })) return false;
    state.history.entries.push_back(notice);
    return true;
}
long long sinceMs(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
}
// A poll that meets a running read is dropped; an event asks for one more read after it.
fire_and_forget syncNotices(std::shared_ptr<S> state, bool poll = false) {
    unsigned long long generation{};
    std::vector<Notice> known;
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || !state->listener || !state->values.notificationEnabled) co_return;
        if (state->syncing) { if (!poll) state->noticeDirty = true; co_return; }
        state->syncing = true; generation = state->noticeGeneration;
        known = state->values.notices;
    }
    // Reading and parsing stay off the thread that asked, which is usually the UI thread.
    co_await resume_background();
    const long long startedAt = clock::now().time_since_epoch().count();
    const auto readStart = std::chrono::steady_clock::now();
    const ULONGLONG listTick = ticks();
    auto access = UserNotificationListenerAccessStatus::Unspecified;
    std::vector<Notice> list;
    bool success = false;
    long long windowsMs{};
    try {
        // The listener used for the UI's permission and event calls is apartment-bound.
        // Obtain the listener on this worker before reading Windows notifications.
        const auto listener = UserNotificationListener::Current();
        access = listener.GetAccessStatus();
        if (access == UserNotificationListenerAccessStatus::Allowed) {
            const auto windowsStart = std::chrono::steady_clock::now();
            auto snapshot = co_await listener.GetNotificationsAsync(NotificationKinds::Toast);
            windowsMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - windowsStart).count();
            for (const auto& notification : snapshot) {
                try {
                    const auto id = notification.Id();
                    const long long created = notification.CreationTime().time_since_epoch().count();
                    // Parsing crosses processes, so a notification read before is reused.
                    const auto seen = std::find_if(known.begin(), known.end(),
                        [&](const Notice& item) { return item.id == id && item.time == created; });
                    if (seen != known.end()) { list.push_back(*seen); continue; }
                    if (auto notice = readNotice(notification, id, created)) list.push_back(std::move(*notice));
                } catch (...) {}
            }
            std::sort(list.begin(), list.end(), [](const Notice& a, const Notice& b) { return a.time > b.time; });
            if (list.size() > 500) list.resize(500);
            access = listener.GetAccessStatus();
            success = access == UserNotificationListenerAccessStatus::Allowed;
        }
    } catch (const hresult_error& e) { log(L"Notification sync error " + errorHex(e.code())); }
    const auto fetchMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - readStart).count();
    bool retry = false;
    {
        std::lock_guard guard(state->lock);
        state->syncing = false;
        retry = std::exchange(state->noticeDirty, false);
        if (generation == state->noticeGeneration && state->owner) {
            const int status = success ? static_cast<int>(access) :
                (access == UserNotificationListenerAccessStatus::Allowed ? -2 : static_cast<int>(access));
            if (success) {
                // Found by ID after this read began: the list was taken too early to hold them.
                for(const auto& found:state->probed){
                    if(found.at<listTick)continue;
                    const auto same=[&](const Notice& item){return item.id==found.id&&item.time==found.time;};
                    if(std::any_of(list.begin(),list.end(),same))continue;
                    const auto shown=std::find_if(state->values.notices.begin(),state->values.notices.end(),same);
                    if(shown!=state->values.notices.end())list.push_back(*shown);
                }
                std::erase_if(state->probed,[&](const S::Probed& found){return found.at<listTick;});
                std::sort(list.begin(), list.end(), [](const Notice& a, const Notice& b) { return a.time > b.time; });
                if (list.size() > 500) list.resize(500);
                const auto returned=state->dismissed.reconcile(list,listTick);
                const unsigned probeBefore=state->probeFrom;
                unsigned newestId=0;
                for(const auto& notice:list)newestId=std::max(newestId,notice.id);
                // With nothing in Action Center, collected history still tells roughly where the IDs are.
                if(list.empty()&&!state->probeFrom)
                    for(const auto& entry:state->history.entries)state->probeFrom=std::max(state->probeFrom,entry.id);
                bool kept=false;
                size_t arrival=0;
                long long newest=0;
                unsigned newestArrivalId=0;
                for(const auto& notice:list) {
                    auto exists=[&](const Notice& item){return sameNotice(item,notice);};
                    if(state->synced&&std::none_of(state->values.notices.begin(),state->values.notices.end(),exists)&&
                        std::find(returned.begin(),returned.end(),keyOf(notice))==returned.end()){
                        state->arrived.push_back(keyOf(notice));
                        ++arrival;newest=std::max(newest,notice.time);newestArrivalId=std::max(newestArrivalId,notice.id);
                    }
                    kept=collect(*state,notice)||kept;
                }
                state->probeFrom=probeStartAfterList(state->probeFrom,newestId,newestArrivalId);
                // Numbers only: how often the list still comes first, and how far past the probe the ID was.
                if(arrival&&probeBefore&&!state->values.identity)
                    log(L"Notice list read found "+std::to_wstring(arrival)+L" arrival(s) before the ID read; newest ID is "+
                        std::to_wstring(static_cast<long long>(newestArrivalId)-probeBefore)+L" past the probe start");
                std::sort(state->history.entries.begin(),state->history.entries.end(),[](auto& a,auto& b){return a.time>b.time;});
                state->history.prune(); state->values.recent=state->history.entries;
                // Saving encrypts and flushes the file, so it happens after the UI has been told.
                if(kept)state->writer.changed();
                const bool changed=!state->synced||arrival||!returned.empty()||list.size()!=state->values.notices.size()||state->values.access!=status;
                state->synced=true;state->values.notices=std::move(list);
                state->values.unread=std::min<size_t>(500,state->values.unread+arrival);
                state->values.access=status;
                if(arrival){
                    // A notification can be created while a read is already in progress.
                    const auto posted = std::chrono::steady_clock::now();
                    const auto wallAtPost = clock::now().time_since_epoch().count();
                    state->values.arrival={++state->arrivals,
                        std::max(0LL,(startedAt-newest)/10000),fetchMs,windowsMs,
                        std::max(0LL,(wallAtPost-newest)/10000),posted};
                }
                if(changed){
                    log(L"Notification OS sync allowed; count="+std::to_wstring(state->values.notices.size()));
                    state->changed(arrival?3:2);
                }
            } else {
                // A repeated failure or a standing denial does not repaint the UI again.
                const bool changed=state->synced||!state->values.notices.empty()||!state->values.recent.empty()||state->values.access!=status;
                state->synced = false;
                state->values.notices.clear(); state->values.recent.clear();
                state->values.access=status;
                if(changed)state->changed(2);
            }
        }
    }
    if (retry) syncNotices(state);
}

// Every call crosses processes, so a long list is removed off the UI thread and read again once, at the end.
fire_and_forget removeNotices(std::shared_ptr<S> state, std::vector<NoticeKey> keys) {
    co_await resume_background();
    HRESULT failure{};
    size_t failed{};
    for (const auto& key : keys) {
        try {
            const auto listener = UserNotificationListener::Current();
            if (listener.GetAccessStatus() == UserNotificationListenerAccessStatus::Allowed) listener.RemoveNotification(key.first);
        } catch (const hresult_error& e) { failure = static_cast<HRESULT>(e.code()); ++failed; }
        std::lock_guard guard(state->lock);
        if (!state->owner) co_return;
        state->dismissed.asked(key, ticks());
    }
    if (failed) log(L"Remove notification failed " + errorHex(failure) + L"; count=" + std::to_wstring(failed));
    syncNotices(state);
}

// Reads the few IDs after the newest known notification. It runs beside a list read, never beside itself.
fire_and_forget probeNotices(std::shared_ptr<S> state) {
    unsigned long long generation{};
    unsigned from{};
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || !state->listener || !state->values.notificationEnabled || !state->synced) co_return;
        if (state->probing || !state->probeFrom ||
            state->values.access != static_cast<int>(UserNotificationListenerAccessStatus::Allowed)) co_return;
        state->probing = true; generation = state->noticeGeneration; from = state->probeFrom;
    }
    co_await resume_background();
    const long long startedAt = clock::now().time_since_epoch().count();
    const auto readStart = std::chrono::steady_clock::now();
    IdProbe probe(from);
    std::vector<Notice> found;
    long long windowsMs{};
    HRESULT failure{};
    try {
        const auto listener = UserNotificationListener::Current();
        while (probe.more()) {
            const auto id = probe.next();
            const auto windowsStart = std::chrono::steady_clock::now();
            ToastItem item{nullptr};
            // A missing ID may come back empty or as an error; either way nothing is there yet.
            try { item = listener.GetNotification(id); }
            catch (const hresult_error& e) { failure = static_cast<HRESULT>(e.code()); }
            windowsMs += sinceMs(windowsStart);
            if (!item) { probe.missed(); continue; }
            probe.found();
            try {
                if (auto notice = readNotice(item, id, item.CreationTime().time_since_epoch().count()))
                    found.push_back(std::move(*notice));
            } catch (...) {}
        }
    } catch (const hresult_error& e) { failure = static_cast<HRESULT>(e.code()); }
    const auto fetchMs = sinceMs(readStart);
    {
        std::lock_guard guard(state->lock);
        state->probing = false;
        if (failure && failure != state->probeError) log(L"Notice ID read error " + errorHex(failure));
        state->probeError = failure;
        if (generation != state->noticeGeneration || !state->owner || !state->synced) co_return;
        if (probe.newest() != from) state->probeFrom = std::max(state->probeFrom, probe.newest());
        bool kept = false;
        size_t arrival = 0;
        long long newest = 0;
        const auto now = ticks();
        for (auto& notice : found) {
            const auto same = [&](const Notice& item) { return sameNotice(item, notice); };
            if (std::any_of(state->values.notices.begin(), state->values.notices.end(), same)) continue;
            if (state->dismissed.hides(keyOf(notice))) continue;
            state->arrived.push_back(keyOf(notice));
            ++arrival; newest = std::max(newest, notice.time);
            state->probed.push_back({notice.id, notice.time, now});
            kept = collect(*state, notice) || kept;
            state->values.notices.push_back(std::move(notice));
        }
        if (!arrival) co_return;
        auto& notices = state->values.notices;
        std::sort(notices.begin(), notices.end(), [](const Notice& a, const Notice& b) { return a.time > b.time; });
        if (notices.size() > 500) notices.resize(500);
        std::sort(state->history.entries.begin(), state->history.entries.end(), [](auto& a, auto& b) { return a.time > b.time; });
        state->history.prune(); state->values.recent = state->history.entries;
        if (kept) state->writer.changed();
        state->values.unread = std::min<size_t>(500, state->values.unread + arrival);
        state->values.arrival = {++state->arrivals, std::max(0LL, (startedAt - newest) / 10000), fetchMs, windowsMs,
            std::max(0LL, (clock::now().time_since_epoch().count() - newest) / 10000), std::chrono::steady_clock::now(), true};
        log(L"Notification ID read found " + std::to_wstring(arrival) + L"; reads=" + std::to_wstring(probe.reads()));
        state->changed(3);
    }
}
}

void service_detail::bindNotices(const std::shared_ptr<S>& state) {
    {
        std::lock_guard guard(state->lock);
        if (!state->listener || state->notification.value || !state->values.notificationEnabled) return;
        // Without package identity the subscription failed with 0x80070490 and took the process down at
        // startup, so the portable build does not try it (docs/known-issues.md).
        if (state->values.identity) {
            std::weak_ptr<S> weak = state;
            try {
                state->notification = state->listener.NotificationChanged([weak](auto&&, auto&&) {
                    if (auto active = weak.lock()) syncNotices(active);
                });
            } catch (const hresult_error& e) { log(L"Notification event subscription " + errorHex(e.code())); }
        } else {
            log(L"Portable notification polling enabled");
        }
    }
    syncNotices(state);
}

namespace {
fire_and_forget requestAccess(std::shared_ptr<S> state) {
    try {
        auto listener = UserNotificationListener::Current();
        const auto access = co_await listener.RequestAccessAsync();
        {
            std::lock_guard guard(state->lock);
            if (!state->owner || !state->values.notificationEnabled) co_return;
            state->accessRunning = false;
            state->listener = listener;
            state->values.access = static_cast<int>(access);
            ++state->noticeGeneration;
            state->changed(2);
        }
        log(L"Notification access status=" + std::to_wstring(static_cast<int>(access)));
        if (access == UserNotificationListenerAccessStatus::Allowed) service_detail::bindNotices(state);
        syncNotices(state);
    } catch (const hresult_error& e) {
        std::lock_guard guard(state->lock);
        state->accessRunning = false;
        state->values.access = -2; state->changed(2);
        log(L"Notification access request " + errorHex(e.code()));
    }
}
}

void Services::requestNotifications() {
    {
        std::lock_guard guard(state_->lock);
        if (state_->accessRunning) return;
        state_->accessRunning = true;
        state_->values.notificationEnabled = true;
    }
    try {
        auto listener = UserNotificationListener::Current();
        const auto access = listener.GetAccessStatus();
        if (access == UserNotificationListenerAccessStatus::Allowed || !state_->values.identity) {
            {
                std::lock_guard lock(state_->lock);
                state_->listener = listener;
                state_->accessRunning = false;
                state_->values.access = static_cast<int>(access);
                state_->changed(2);
            }
            if (access == UserNotificationListenerAccessStatus::Allowed) service_detail::bindNotices(state_);
            return;
        }
        requestAccess(state_);
    } catch (const hresult_error& e) {
        std::lock_guard lock(state_->lock);
        state_->accessRunning = false; state_->values.access = -2; state_->changed(2);
        log(L"Notification connection failed " + errorHex(e.code()));
    }
}
void Services::stopNotifications() {
    UserNotificationListener listener{nullptr}; event_token event{};
    {
        std::lock_guard lock(state_->lock);
        listener = state_->listener;
        event = std::exchange(state_->notification, {});
        state_->listener = nullptr;
        state_->values.notificationEnabled = false; state_->values.access = -1;
        state_->values.notices.clear(); state_->values.recent.clear();
        state_->synced = false; state_->accessRunning = false; state_->lastPoll = 0; ++state_->noticeGeneration;
        state_->probed.clear(); state_->dismissed.clear(); state_->arrived.clear();
        state_->changed(2);
    }
    try { if (listener && event.value) listener.NotificationChanged(event); } catch (...) {}
}
void Services::checkPermission() {
    bool refresh = false;
    {
        std::lock_guard lock(state_->lock);
        try {
            if (!state_->listener || !state_->values.notificationEnabled) return;
            const auto access = static_cast<int>(state_->listener.GetAccessStatus());
            // -2 is a failed read while access stays allowed; pollNotifications retries it.
            const bool failed = access == static_cast<int>(UserNotificationListenerAccessStatus::Allowed) && state_->values.access == -2;
            refresh = !state_->syncing && state_->values.access != access && !failed;
        } catch (...) {}
    }
    if (refresh) syncNotices(state_);
}
bool Services::wantsNotificationPolling() const {
    std::lock_guard lock(state_->lock);
    const int access = state_->values.access;
    if (!state_->listener || !state_->values.notificationEnabled) return false;
    if (access == -2) return true;
    return access == static_cast<int>(UserNotificationListenerAccessStatus::Allowed) &&
        (!state_->values.identity || !state_->notification.value);
}
void Services::pollNotifications(bool hidden) {
    LASTINPUTINFO input{sizeof(input)};
    const unsigned long long idle = GetLastInputInfo(&input) ? GetTickCount() - input.dwTime : 0;
    {
        std::lock_guard lock(state_->lock);
        const auto now = ticks();
        const auto interval = noticePollInterval(idle, hidden, state_->values.access == -2);
        // The timer may fire a little early; do not push the read to the next tick for that.
        if (state_->lastPoll && now - state_->lastPoll + noticePollMs / 4 < interval) return;
        state_->lastPoll = now;
    }
    syncNotices(state_, true);
    probeNotices(state_);
}
int Services::probeNotifications() {
    try {
        auto listener = UserNotificationListener::Current();
        auto access = listener.GetAccessStatus();
        log(L"Notification isolated probe access=" + std::to_wstring(static_cast<int>(access)));
        if (access != UserNotificationListenerAccessStatus::Allowed) return 5;
        // This standalone command uses an MTA and logs aggregate counts and timings only.
        const auto listStart = std::chrono::steady_clock::now();
        auto result = listener.GetNotificationsAsync(NotificationKinds::Toast).get();
        const auto listMs = sinceMs(listStart);
        unsigned withText = 0;
        std::vector<unsigned> ids;
        for (const auto& item : result) {
            ids.push_back(item.Id());
            auto binding = item.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric());
            if (binding && binding.GetTextElements().Size()) ++withText;
        }
        log(L"Notification isolated OS probe returned " + std::to_wstring(result.Size()) +
            L" notification(s), text present in " + std::to_wstring(withText) + L"; list ms=" + std::to_wstring(listMs));
        // Whether IDs grow by one, and what reading one ID costs when it is there and when it is not.
        std::sort(ids.begin(), ids.end());
        unsigned stepsOfOne = 0, widest = 0;
        for (size_t i = 1; i < ids.size(); ++i) {
            const unsigned gap = ids[i] - ids[i - 1];
            stepsOfOne += gap == 1; widest = std::max(widest, gap);
        }
        if (ids.size() > 1)
            log(L"Notification ID gaps: " + std::to_wstring(ids.size() - 1) + L" step(s), " + std::to_wstring(stepsOfOne) +
                L" of one, widest " + std::to_wstring(widest));
        const auto timeRead = [&](unsigned id, const wchar_t* what) {
            const auto start = std::chrono::steady_clock::now();
            std::wstring outcome = L"found";
            try { if (!listener.GetNotification(id)) outcome = L"empty"; }
            catch (const hresult_error& e) { outcome = L"error " + errorHex(e.code()); }
            log(std::wstring(L"Notification ID read ") + what + L": " + outcome + L", ms=" + std::to_wstring(sinceMs(start)));
        };
        if (!ids.empty()) {
            timeRead(ids.back(), L"newest");
            timeRead(ids.back() + 1, L"next");
            timeRead(ids.back() + 1000000, L"far");
        }
        return result.Size() ? 0 : 6;
    } catch (const hresult_error& e) {
        log(L"Notification isolated OS probe failed " + errorHex(e.code()));
        return 7;
    }
}
void Services::closeNotifications(const std::vector<NoticeKey>& keys) {
    if (keys.empty()) return;
    {
        std::lock_guard guard(state_->lock);
        for (const auto& key : keys) state_->dismissed.add(key);
        std::erase_if(state_->values.notices, [&](const Notice& notice) { return state_->dismissed.hides(keyOf(notice)); });
        state_->changed(2);
    }
    removeNotices(state_, keys);
}
void Services::persistHistory(bool enabled) {
    std::lock_guard lock(state_->lock);
    state_->writer.enable(enabled);
    if(!enabled){state_->values.recent.clear();state_->changed(2);}
    else if(state_->values.access==1)state_->values.recent=state_->history.entries;
}
bool Services::waitForHistory(std::chrono::milliseconds limit) { return state_->writer.wait(limit); }
void Services::removeFromHistory(const std::vector<NoticeKey>& keys) {
    std::lock_guard lock(state_->lock);
    state_->history.remove(keys);
    state_->values.recent=state_->history.entries;
    state_->writer.changed();
    state_->changed(2);
}
std::vector<NoticeKey> Services::takeArrivals() {
    std::lock_guard lock(state_->lock);
    return std::exchange(state_->arrived, {});
}
void Services::markRead() {
    std::lock_guard lock(state_->lock); state_->values.unread=0; state_->changed(5);
}
}
