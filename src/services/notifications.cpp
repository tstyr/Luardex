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
void bindNotices(const std::shared_ptr<S>& state, NoticeSession::Generation generation);
fire_and_forget syncNotices(std::shared_ptr<S> state, bool poll = false) {
    unsigned long long generation{};
    unsigned long long readOrder{};
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || !state->listener || !state->values.notificationEnabled || state->inbox.requesting) co_return;
        if (state->inbox.syncing) { if (!poll) state->inbox.dirty = true; co_return; }
        state->inbox.syncing = true; generation = state->inbox.generation;
        readOrder = ++state->inbox.order;
    }
    // Reading and parsing stay off the thread that asked, which is usually the UI thread.
    co_await resume_background();
    const long long startedAt = clock::now().time_since_epoch().count();
    const auto readStart = std::chrono::steady_clock::now();
    auto access = UserNotificationListenerAccessStatus::Unspecified;
    std::vector<Notice> list;
    bool success = false, answered = false;
    long long windowsMs{};
    try {
        // The listener used for the UI's permission and event calls is apartment-bound.
        // Obtain the listener on this worker before reading Windows notifications.
        const auto listener = UserNotificationListener::Current();
        access = listener.GetAccessStatus();
        answered = true;
        if (access == UserNotificationListenerAccessStatus::Allowed) {
            const auto windowsStart = std::chrono::steady_clock::now();
            auto snapshot = co_await listener.GetNotificationsAsync(NotificationKinds::Toast);
            windowsMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - windowsStart).count();
            std::vector<Notice> known;
            {
                std::lock_guard guard(state->lock);
                if (!state->owner || generation != state->inbox.generation) co_return;
                known = state->values.notices;
            }
            std::sort(known.begin(), known.end(), [](const Notice& a, const Notice& b) { return keyOf(a) < keyOf(b); });
            for (const auto& notification : snapshot) {
                try {
                    const auto id = notification.Id();
                    const long long created = notification.CreationTime().time_since_epoch().count();
                    // Parsing crosses processes, so a notification read before is reused.
                    const NoticeKey key{id, created};
                    const auto seen = std::lower_bound(known.begin(), known.end(), key,
                        [](const Notice& item, const NoticeKey& value) { return keyOf(item) < value; });
                    if (seen != known.end() && keyOf(*seen) == key) { list.push_back(*seen); continue; }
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
        if (!state->owner || !state->inbox.finishRead(generation, retry)) co_return;
        // The permission check at the start may have failed for a moment, and only its success subscribes. The listener
        // for that belongs to the UI thread, which does it at its next tick.
        if (success && subscribeAfterRead(state->inbox.synced, state->values.identity, state->notification.value != 0))
            state->inbox.subscribe = true;
        {
            const int status = success ? static_cast<int>(access) :
                failedReadStatus(answered ? std::optional(static_cast<int>(access)) : std::nullopt);
            if (success) {
                // Found by ID after this read began: the list was taken too early to hold them.
                for(const auto& found:state->inbox.probed){
                    if(found.at<readOrder)continue;
                    const auto same=[&](const Notice& item){return item.id==found.id&&item.time==found.time;};
                    if(std::any_of(list.begin(),list.end(),same))continue;
                    const auto shown=std::find_if(state->values.notices.begin(),state->values.notices.end(),same);
                    if(shown!=state->values.notices.end())list.push_back(*shown);
                }
                std::erase_if(state->inbox.probed,[&](const NoticeSession::Probed& found){return found.at<readOrder;});
                if(!state->inbox.probed.empty())
                    std::sort(list.begin(), list.end(), [](const Notice& a, const Notice& b) { return a.time > b.time; });
                if (list.size() > 500) list.resize(500);
                const auto returned=state->inbox.dismissed.reconcile(list,readOrder);
                const unsigned probeBefore=state->inbox.probeFrom;
                unsigned newestId=0;
                for(const auto& notice:list)newestId=std::max(newestId,notice.id);
                // With nothing in Action Center, collected history still tells roughly where the IDs are.
                if(list.empty()&&!state->inbox.probeFrom)
                    for(const auto& entry:state->history.entries)state->inbox.probeFrom=std::max(state->inbox.probeFrom,entry.id);
                bool kept=false;
                size_t arrival=0;
                long long newest=0;
                unsigned newestArrivalId=0;
                for(const auto& notice:list) {
                    auto exists=[&](const Notice& item){return sameNotice(item,notice);};
                    if(state->inbox.synced&&std::none_of(state->values.notices.begin(),state->values.notices.end(),exists)&&
                        std::find(returned.begin(),returned.end(),keyOf(notice))==returned.end()){
                        state->inbox.arrived.push_back(keyOf(notice));
                        ++arrival;newest=std::max(newest,notice.time);newestArrivalId=std::max(newestArrivalId,notice.id);
                    }
                    kept=collect(*state,notice)||kept;
                }
                state->inbox.probeFrom=probeStartAfterList(state->inbox.probeFrom,newestId,newestArrivalId);
                // Numbers only: how often the list still comes first, and how far past the probe the ID was.
                if(arrival&&probeBefore&&!state->values.identity)
                    log(L"Notice list read found "+std::to_wstring(arrival)+L" arrival(s) before the ID read; newest ID is "+
                        std::to_wstring(static_cast<long long>(newestArrivalId)-probeBefore)+L" past the probe start");
                std::sort(state->history.entries.begin(),state->history.entries.end(),[](auto& a,auto& b){return a.time>b.time;});
                state->history.prune(); state->values.recent=state->history.entries;
                // Saving encrypts and flushes the file, so it happens after the UI has been told.
                if(kept)state->writer.changed();
                const bool changed=!state->inbox.synced||arrival||!returned.empty()||list.size()!=state->values.notices.size()||state->values.access!=status;
                state->inbox.synced=true;state->values.notices=std::move(list);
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
                const bool changed=state->inbox.synced||!state->values.notices.empty()||!state->values.recent.empty()||state->values.access!=status;
                if (status == -2) state->inbox.readFailed(state->values);
                else state->inbox.reset(state->values, status);
                if(changed)state->changed(2);
            }
        }
    }
    if (retry) syncNotices(state);
}

// Every call crosses processes, so a long list is removed off the UI thread and read again once, at the end.
fire_and_forget removeNotices(std::shared_ptr<S> state, std::vector<NoticeKey> keys, NoticeSession::Generation generation) {
    co_await resume_background();
    HRESULT failure{};
    size_t failed{};
    for (const auto& key : keys) {
        {
            std::lock_guard guard(state->lock);
            if (!state->owner || !state->inbox.canDismiss(generation, key)) co_return;
        }
        try {
            const auto listener = UserNotificationListener::Current();
            if (listener.GetAccessStatus() == UserNotificationListenerAccessStatus::Allowed) {
                {
                    std::lock_guard guard(state->lock);
                    if (!state->owner || !state->inbox.canDismiss(generation, key)) co_return;
                }
                listener.RemoveNotification(key.first);
            }
        } catch (const hresult_error& e) { failure = static_cast<HRESULT>(e.code()); ++failed; }
        std::lock_guard guard(state->lock);
        if (!state->owner || generation != state->inbox.generation) co_return;
        state->inbox.dismissed.asked(key, ++state->inbox.order);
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
        if (!state->owner || !state->listener || !state->values.notificationEnabled || !state->inbox.synced) co_return;
        if (state->inbox.probing || !state->inbox.probeFrom ||
            state->values.access != static_cast<int>(UserNotificationListenerAccessStatus::Allowed)) co_return;
        state->inbox.probing = true; generation = state->inbox.generation; from = state->inbox.probeFrom;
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
        if (generation != state->inbox.generation || !state->owner) co_return;
        state->inbox.probing = false;
        if (!state->inbox.synced) co_return;
        if (failure && failure != state->inbox.probeError) log(L"Notice ID read error " + errorHex(failure));
        state->inbox.probeError = failure;
        if (probe.newest() != from) state->inbox.probeFrom = std::max(state->inbox.probeFrom, probe.newest());
        bool kept = false;
        size_t arrival = 0;
        long long newest = 0;
        const auto now = ++state->inbox.order;
        for (auto& notice : found) {
            const auto same = [&](const Notice& item) { return sameNotice(item, notice); };
            if (std::any_of(state->values.notices.begin(), state->values.notices.end(), same)) continue;
            if (state->inbox.dismissed.hides(keyOf(notice))) continue;
            state->inbox.arrived.push_back(keyOf(notice));
            ++arrival; newest = std::max(newest, notice.time);
            state->inbox.probed.push_back({notice.id, notice.time, now});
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

namespace {
void bindNotices(const std::shared_ptr<S>& state, NoticeSession::Generation generation) {
    UserNotificationListener listener{nullptr};
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || generation != state->inbox.generation || !state->listener) return;
        // The portable build cannot subscribe (docs/known-issues.md).
        if (state->values.identity && !state->notification.value) listener = state->listener;
    }
    if (listener) {
        // Do not hold the lock across calls that may themselves dispatch a notification.
        std::weak_ptr<S> weak = state;
        try {
            const auto event = listener.NotificationChanged([weak](auto&&, auto&&) {
                if (auto active = weak.lock()) syncNotices(active);
            });
            {
                std::lock_guard guard(state->lock);
                if (state->owner && generation == state->inbox.generation && !state->notification.value) {
                    state->notification = event;
                    return;
                }
            }
            listener.NotificationChanged(event);
        } catch (const hresult_error& e) { log(L"Notification event subscription " + errorHex(e.code())); }
    }
}

// Only an explicit request on a packaged build may show the Windows permission dialog.
fire_and_forget requestAccess(std::shared_ptr<S> state, NoticeSession::Generation generation, bool ask) {
    UserNotificationListener listener{nullptr};
    int status = -2;
    try {
        listener = UserNotificationListener::Current();
        auto access = listener.GetAccessStatus();
        if (ask && access != UserNotificationListenerAccessStatus::Allowed)
            access = co_await listener.RequestAccessAsync();
        status = static_cast<int>(access);
    } catch (const hresult_error& e) {
        log(L"Notification access request " + errorHex(e.code()));
    }
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || !state->inbox.finishRequest(generation, state->values, status)) co_return;
        if (!state->listener) state->listener = listener;
        state->changed(2);
    }
    log(L"Notification access status=" + std::to_wstring(status));
    if (status == static_cast<int>(UserNotificationListenerAccessStatus::Allowed)) {
        bindNotices(state, generation);
        syncNotices(state);
    }
}
}

void service_detail::connectNotices(const std::shared_ptr<S>& state, bool ask) {
    NoticeSession::Generation generation;
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || state->inbox.requesting) return;
        state->values.notificationEnabled = true;
        state->inbox.requesting = true;
        generation = state->inbox.generation;
        ask = ask && state->values.identity;
    }
    requestAccess(state, generation, ask);
}

void Services::requestNotifications() { service_detail::connectNotices(state_, true); }

void Services::stopNotifications() {
    UserNotificationListener listener{nullptr};
    event_token event{};
    {
        std::lock_guard lock(state_->lock);
        listener = std::exchange(state_->listener, nullptr);
        event = std::exchange(state_->notification, {});
        state_->values.notificationEnabled = false;
        state_->inbox.reset(state_->values, -1);
        state_->changed(2);
    }
    try { if (listener && event.value) listener.NotificationChanged(event); }
    catch (const hresult_error& e) { log(L"Notification unsubscribe " + errorHex(e.code())); }
}

void Services::checkPermission() {
    UserNotificationListener listener{nullptr};
    NoticeSession::Generation generation;
    {
        std::lock_guard lock(state_->lock);
        if (!state_->values.notificationEnabled || state_->inbox.requesting) return;
        listener = state_->listener;
        generation = state_->inbox.generation;
    }
    if (!listener) {
        service_detail::connectNotices(state_, false);
        return;
    }
    int access;
    try { access = static_cast<int>(listener.GetAccessStatus()); }
    catch (const hresult_error&) { return; } // A temporary error is not a revocation.
    {
        std::lock_guard lock(state_->lock);
        if (generation != state_->inbox.generation || state_->inbox.requesting || state_->values.access == access) return;
        if (access != static_cast<int>(UserNotificationListenerAccessStatus::Allowed)) {
            // A slow list read must not keep old content visible or publish it after revocation.
            state_->inbox.reset(state_->values, access);
            state_->changed(2);
            return;
        }
        if (state_->inbox.syncing || state_->values.access == -2) return; // Timer retries failed reads.
    }
    bindNotices(state_, generation);
    syncNotices(state_);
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
    std::optional<NoticeSession::Generation> subscribing;
    {
        std::lock_guard lock(state_->lock);
        if (std::exchange(state_->inbox.subscribe, false)) subscribing = state_->inbox.generation;
    }
    if (subscribing) {
        bindNotices(state_, *subscribing);
        bool bound{};
        {
            std::lock_guard lock(state_->lock);
            bound = state_->notification.value != 0;
            if (bound) state_->changed(2); // The application asks again whether it has to poll.
        }
        if (bound) { // Once more for what came before the event was there.
            log(L"Notification event subscribed after a failed start");
            syncNotices(state_);
            return;
        }
    }
    {
        std::lock_guard lock(state_->lock);
        const auto now = ticks();
        const auto interval = noticePollInterval(idle, hidden, state_->values.access == -2);
        // The timer may fire a little early; do not push the read to the next tick for that.
        if (state_->inbox.lastPoll && now - state_->inbox.lastPoll + noticePollMs / 4 < interval) return;
        state_->inbox.lastPoll = now;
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
    NoticeSession::Generation generation;
    std::vector<NoticeKey> pending;
    {
        std::lock_guard guard(state_->lock);
        if (!state_->values.notificationEnabled || state_->values.access != 1) return;
        generation = state_->inbox.generation;
        for (const auto& key : keys) if (state_->inbox.dismissed.add(key)) pending.push_back(key);
        if (pending.empty()) return;
        std::erase_if(state_->values.notices, [&](const Notice& notice) { return state_->inbox.dismissed.hides(keyOf(notice)); });
        state_->changed(2);
    }
    removeNotices(state_, std::move(pending), generation);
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
    if(state_->values.access==1)state_->values.recent=state_->history.entries;
    state_->writer.changed();
    state_->changed(2);
}
std::vector<NoticeKey> Services::takeArrivals() {
    std::lock_guard lock(state_->lock);
    return std::exchange(state_->inbox.arrived, {});
}
void Services::markRead() {
    std::lock_guard lock(state_->lock); state_->values.unread=0; state_->changed(5);
}
}
