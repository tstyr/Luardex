#include "services/services_state.h"
#include "core/storage.h"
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
// An event or a due foreground poll can queue one read behind the current one.
fire_and_forget syncNotices(std::shared_ptr<S> state, unsigned pollInterval = 0) {
    unsigned long long generation{};
    std::vector<Notice> known;
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || !state->listener || !state->values.notificationEnabled) co_return;
        const auto now = ticks();
        if (pollInterval && !state->noticePoll.due(now, pollInterval, state->syncing)) co_return;
        if (state->syncing) { state->noticeDirty = true; co_return; }
        state->noticePoll.started(now);
        state->syncing = true; generation = state->noticeGeneration;
        known = state->values.notices;
    }
    // Reading and parsing stay off the thread that asked, which is usually the UI thread.
    co_await resume_background();
    const long long startedAt = clock::now().time_since_epoch().count();
    const auto readStart = std::chrono::steady_clock::now();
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
                    auto binding = notification.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric());
                    if (!binding) continue;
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
                    list.push_back(std::move(notice));
                } catch (...) {}
            }
            std::sort(list.begin(), list.end(), [](const Notice& a, const Notice& b) { return a.time > b.time; });
            if (list.size() > 500) list.resize(500);
            access = listener.GetAccessStatus();
            success = access == UserNotificationListenerAccessStatus::Allowed;
        }
    } catch (const hresult_error& e) { log(L"Notification sync error " + errorHex(e.code())); }
    const auto fetchMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - readStart).count();
    bool retry = false, retryPoll = false;
    {
        std::lock_guard guard(state->lock);
        state->syncing = false;
        retry = std::exchange(state->noticeDirty, false);
        const bool current = generation == state->noticeGeneration && state->owner;
        retryPoll = state->noticePoll.finish(current && success);
        if (current) {
            // After an API failure, back off from completion even if the read itself was slow.
            if (!success) state->noticePoll.started(ticks());
            const int status = success ? static_cast<int>(access) :
                (access == UserNotificationListenerAccessStatus::Allowed ? -2 : static_cast<int>(access));
            if (success) {
                bool kept=false;
                size_t arrival=0;
                long long newest=0;
                for(const auto& notice:list) {
                    auto exists=[&](const Notice& item){return item.id==notice.id&&item.time==notice.time;};
                    if(state->synced&&std::none_of(state->values.notices.begin(),state->values.notices.end(),exists)){
                        ++arrival;newest=std::max(newest,notice.time);
                    }
                    if(state->history.accept(notice)&&std::none_of(state->history.entries.begin(),state->history.entries.end(),exists)){
                        state->history.entries.push_back(notice);kept=true;
                    }
                }
                std::sort(state->history.entries.begin(),state->history.entries.end(),[](auto& a,auto& b){return a.time>b.time;});
                state->history.prune(); state->values.recent=state->history.entries;
                // Saving encrypts and flushes the file, so it happens after the UI has been told.
                if(kept&&state->persist)state->historyDirty=true;
                const bool changed=!state->synced||arrival||list.size()!=state->values.notices.size()||state->values.access!=status;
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
    // Start the pending read without making it wait for history encryption and disk I/O.
    if (retry) syncNotices(state);
    else if (retryPoll) syncNotices(state, noticePollMs);
    service_detail::flushHistory(*state);
}
}

void service_detail::flushHistory(S& state) {
    std::lock_guard saving(state.saveLock);
    NoticeHistory copy;
    {
        std::lock_guard guard(state.lock);
        if (!std::exchange(state.historyDirty, false) || !state.persist) return;
        copy = state.history;
    }
    const bool saved = copy.save();
    std::lock_guard guard(state.lock);
    state.history.unreadable = copy.unreadable;
    // Not retried on every poll: the next collected notice saves again.
    if (!saved) log(L"Notification history save failed");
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
        state_->synced = false; state_->accessRunning = false; state_->noticePoll = {}; ++state_->noticeGeneration;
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
    unsigned interval{};
    {
        std::lock_guard lock(state_->lock);
        interval = noticePollInterval(idle, hidden, state_->values.access == -2);
    }
    syncNotices(state_, interval);
}
int Services::probeNotifications() {
    try {
        auto listener = UserNotificationListener::Current();
        auto access = listener.GetAccessStatus();
        log(L"Notification isolated probe access=" + std::to_wstring(static_cast<int>(access)));
        if (access != UserNotificationListenerAccessStatus::Allowed) return 5;
        // This standalone command uses an MTA and logs aggregate counts only.
        auto result = listener.GetNotificationsAsync(NotificationKinds::Toast).get();
        unsigned withText = 0;
        for (const auto& item : result) {
            auto binding = item.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric());
            if (binding && binding.GetTextElements().Size()) ++withText;
        }
        log(L"Notification isolated OS probe returned " + std::to_wstring(result.Size()) +
            L" notification(s), text present in " + std::to_wstring(withText));
        return result.Size() ? 0 : 6;
    } catch (const hresult_error& e) {
        log(L"Notification isolated OS probe failed " + errorHex(e.code()));
        return 7;
    }
}
void Services::removeNotification(unsigned id) {
    try {
        UserNotificationListener listener{nullptr};
        { std::lock_guard guard(state_->lock); listener = state_->listener; }
        if (listener && listener.GetAccessStatus() == UserNotificationListenerAccessStatus::Allowed)
            listener.RemoveNotification(id);
    } catch (const hresult_error& e) { log(L"Remove notification failed " + errorHex(e.code())); }
    // Also after a failure: the notification may already be gone, and the list still shows it.
    syncNotices(state_);
}
void Services::persistHistory(bool enabled) {
    std::lock_guard saving(state_->saveLock);
    std::lock_guard lock(state_->lock);
    if(state_->persist==enabled)return;
    state_->persist=enabled;
    if(enabled){
        if(!state_->history.entries.empty())state_->history.save();
        else if(!state_->history.load()&&state_->history.unreadable)log(L"Notification history could not be read");
        if(state_->values.access==1)state_->values.recent=state_->history.entries;
    }else{
        NoticeHistory::eraseFile();
        // Also what was loaded or collected so far, or turning this on again would write it back.
        state_->history.entries.clear();state_->values.recent.clear();
        state_->changed(2);
    }
}
// One call per user action: saving encrypts and flushes the whole file on the caller's thread.
void Services::removeFromHistory(const std::vector<NoticeKey>& keys) {
    std::lock_guard saving(state_->saveLock);
    std::lock_guard lock(state_->lock);
    state_->history.remove(keys); state_->values.recent=state_->history.entries;
    if(state_->persist&&!state_->history.save())log(L"Notification history save failed");
    else state_->historyDirty=false;
    state_->changed(2);
}
void Services::markRead() {
    std::lock_guard lock(state_->lock); state_->values.unread=0; state_->changed(5);
}
}
