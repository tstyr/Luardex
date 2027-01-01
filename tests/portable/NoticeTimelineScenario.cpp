// One synthetic timeline over the notification session: gaps in the IDs, IDs used again, permission taken
// away and given back while a list read, an ID read and a removal are running, and failed reads.
// NoticeSession, DismissedNotices, IdProbe and failedReadStatus are the production code. Inbox repeats the
// order in which src/services/notifications.cpp calls them; that file itself needs WinRT and is not run here.
#include "services/notice_session.h"
#include "services/notice_timing.h"
#include <algorithm>
#include <cstdio>
#include <map>
#include <type_traits>

// The timing that goes to the latency log can hold no notification text.
static_assert(std::is_trivially_copyable_v<dx::NoticeArrival>);

namespace {
using dx::Notice;
using dx::NoticeKey;
using dx::keyOf;
using Generation = dx::NoticeSession::Generation;

int failures{};
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

// The notifications Windows holds. Only IDs and times: the scenario needs no text.
using Windows = std::map<unsigned, long long>;
Notice noticeOf(unsigned id, long long time) { return {id, time, {}, {}, {}, {}}; }
std::vector<Notice> listOf(const Windows& windows) {
    std::vector<Notice> list;
    for (const auto& [id, time] : windows) list.push_back(noticeOf(id, time));
    std::sort(list.begin(), list.end(), [](const Notice& a, const Notice& b) { return a.time > b.time; });
    return list;
}

struct Read { Generation generation; unsigned long long order; };
struct Probe { Generation generation; unsigned from; };

struct Inbox {
    dx::ServiceSnapshot values;
    dx::NoticeSession session;

    bool holds(const NoticeKey& key) const {
        return std::any_of(values.notices.begin(), values.notices.end(),
            [&](const Notice& item) { return keyOf(item) == key; });
    }
    // The list the user sees is what Windows holds, except what is being removed. Nothing twice.
    bool matches(const Windows& windows) const {
        std::size_t expected = 0;
        for (const auto& [id, time] : windows) {
            const NoticeKey key{id, time};
            if (session.dismissed.hides(key)) continue;
            if (!holds(key)) return false;
            ++expected;
        }
        return values.notices.size() == expected;
    }
    // checkPermission(): a revocation.
    void revoke() { session.reset(values, 2); }
    // connectNotices() and requestAccess().
    void grant() {
        values.notificationEnabled = true;
        session.requesting = true;
        check(session.finishRequest(session.generation, values, 1), "the current permission request is applied");
    }
    // syncNotices() before the Windows call.
    Read beginRead() {
        check(!session.syncing, "one list read runs at a time");
        session.syncing = true;
        return {session.generation, ++session.order};
    }
    // syncNotices() after a list arrived.
    bool endRead(const Read& read, std::vector<Notice> list) {
        bool retry = false;
        if (!session.finishRead(read.generation, retry)) return false;
        for (const auto& found : session.probed) {
            if (found.at < read.order) continue;
            const NoticeKey key{found.id, found.time};
            if (holds(key) && std::none_of(list.begin(), list.end(), [&](const Notice& item) { return keyOf(item) == key; }))
                list.push_back(noticeOf(found.id, found.time));
        }
        std::erase_if(session.probed, [&](const dx::NoticeSession::Probed& found) { return found.at < read.order; });
        const auto returned = session.dismissed.reconcile(list, read.order);
        unsigned newestId = 0, newestArrivalId = 0;
        std::size_t arrivals = 0;
        for (const auto& notice : list) {
            newestId = std::max(newestId, notice.id);
            if (!session.synced || holds(keyOf(notice)) ||
                std::find(returned.begin(), returned.end(), keyOf(notice)) != returned.end()) continue;
            session.arrived.push_back(keyOf(notice));
            ++arrivals;
            newestArrivalId = std::max(newestArrivalId, notice.id);
        }
        session.probeFrom = dx::probeStartAfterList(session.probeFrom, newestId, newestArrivalId);
        session.synced = true;
        values.notices = std::move(list);
        values.unread += arrivals;
        values.access = 1;
        return true;
    }
    // syncNotices() after a read that brought no list.
    bool failRead(const Read& read, std::optional<int> answered) {
        bool retry = false;
        if (!session.finishRead(read.generation, retry)) return false;
        const int status = dx::failedReadStatus(answered);
        if (status == -2) session.readFailed(values);
        else session.reset(values, status);
        return true;
    }
    // probeNotices() before the reads.
    Probe beginProbe() {
        check(session.synced && !session.probing && session.probeFrom, "an ID read needs a synced session");
        session.probing = true;
        return {session.generation, session.probeFrom};
    }
    // probeNotices() for the reads and after them. Returns the arrivals. `tiles` are IDs that hold no toast.
    std::size_t endProbe(const Probe& started, const Windows& windows, const std::vector<unsigned>& tiles = {}) {
        dx::IdProbe probe(started.from);
        std::vector<Notice> found;
        while (probe.more()) {
            const auto id = probe.next();
            const auto item = windows.find(id);
            const bool tile = std::find(tiles.begin(), tiles.end(), id) != tiles.end();
            if (item == windows.end() && !tile) {
                probe.missed();
                continue;
            }
            probe.found();
            if (item != windows.end()) found.push_back(noticeOf(id, item->second));
        }
        if (started.generation != session.generation) return 0;
        session.probing = false;
        if (!session.synced) return 0;
        if (probe.newest() != started.from) session.probeFrom = std::max(session.probeFrom, probe.newest());
        const auto now = ++session.order;
        std::size_t arrivals = 0;
        for (const auto& notice : found) {
            if (holds(keyOf(notice)) || session.dismissed.hides(keyOf(notice))) continue;
            session.arrived.push_back(keyOf(notice));
            session.probed.push_back({notice.id, notice.time, now});
            values.notices.push_back(notice);
            ++arrivals;
        }
        values.unread += arrivals;
        return arrivals;
    }
    // closeNotifications().
    Generation dismiss(const NoticeKey& key) {
        check(session.dismissed.add(key), "a notice is taken for removal once");
        std::erase_if(values.notices, [&](const Notice& item) { return session.dismissed.hides(keyOf(item)); });
        return session.generation;
    }
    // removeNotices() for one key. False: the worker stopped without touching Windows.
    bool remove(Generation generation, const NoticeKey& key, Windows& windows, bool declined = false) {
        if (!session.canDismiss(generation, key)) return false;
        if (!declined) windows.erase(key.first);
        session.dismissed.asked(key, ++session.order);
        return true;
    }
};

void timeline() {
    Windows windows{{10, 100}, {11, 110}};
    Inbox inbox;
    inbox.grant();
    check(inbox.endRead(inbox.beginRead(), listOf(windows)) && inbox.matches(windows), "the first read lists all");
    check(!inbox.values.unread && inbox.session.arrived.empty() && inbox.session.probeFrom == 11,
        "what was there before the session is not an arrival");

    // One missing ID is skipped by the ID read, and an ID that holds a tile is passed over.
    windows[13] = 130;
    check(inbox.endProbe(inbox.beginProbe(), windows) == 1 && inbox.matches(windows), "one gap is skipped");
    windows[16] = 160;
    check(inbox.endProbe(inbox.beginProbe(), windows, {14}) == 1 && inbox.matches(windows) &&
        inbox.session.probeFrom == 16, "the ID read goes on past a tile and one gap");

    // Two missing IDs end the ID read; the list brings the notice and both agree on the count.
    windows[19] = 190;
    check(inbox.endProbe(inbox.beginProbe(), windows) == 0 && !inbox.holds({19, 190}), "two gaps end the ID read");
    check(inbox.endRead(inbox.beginRead(), listOf(windows)) && inbox.matches(windows) &&
        inbox.values.unread == 3 && inbox.session.probeFrom == 19, "the list reconciles what the ID read missed");

    // A list taken before an ID read found a notice does not take it away again.
    const auto early = listOf(windows);
    const auto slow = inbox.beginRead();
    windows[20] = 200;
    check(inbox.endProbe(inbox.beginProbe(), windows) == 1, "the ID read overtakes a slow list read");
    check(inbox.endRead(slow, early) && inbox.matches(windows) && inbox.values.unread == 4,
        "a slower list keeps what the ID read found and counts it once");

    // A low ID used again is a new notice.
    windows[5] = 210;
    check(inbox.endRead(inbox.beginRead(), listOf(windows)) && inbox.matches(windows) &&
        inbox.values.unread == 5 && inbox.session.probeFrom == 5, "a reused low ID counts and moves the start");
    windows[11] = 220;
    check(inbox.endRead(inbox.beginRead(), listOf(windows)) && inbox.matches(windows) && inbox.values.unread == 6 &&
        !inbox.holds({11, 110}), "the same ID with a new time replaces the old notice");

    // Permission is taken away and given back during a list read and an ID read.
    const auto oldList = listOf(windows);
    const auto oldRead = inbox.beginRead();
    windows[12] = 230;
    const auto oldProbe = inbox.beginProbe();
    inbox.revoke();
    check(inbox.values.notices.empty() && inbox.session.arrived.empty() && !inbox.values.unread,
        "revocation hides everything at once");
    inbox.grant();
    const auto freshRead = inbox.beginRead();
    check(!inbox.endRead(oldRead, oldList) && inbox.values.notices.empty() && inbox.session.syncing,
        "a list of the old session is dropped and leaves the new read running");
    check(inbox.endProbe(oldProbe, windows) == 0 && inbox.values.notices.empty() && inbox.session.arrived.empty() &&
        !inbox.session.probeFrom, "an ID read of the old session shows and announces nothing");
    check(inbox.endRead(freshRead, listOf(windows)) && inbox.matches(windows) && !inbox.values.unread &&
        inbox.session.arrived.empty(), "the new session starts without arrivals");

    // Permission is taken away and given back while a removal waits.
    const NoticeKey closed{10, 100};
    const auto oldRemoval = inbox.dismiss(closed);
    inbox.revoke();
    inbox.grant();
    check(!inbox.remove(oldRemoval, closed, windows) && windows.count(10), "the old removal does not touch Windows");
    check(inbox.endRead(inbox.beginRead(), listOf(windows)) && inbox.matches(windows) && inbox.holds(closed),
        "the notice Windows still holds is shown in the new session");
    const auto removal = inbox.dismiss(closed);
    check(!inbox.session.canDismiss(oldRemoval, closed), "closing it again does not revive the old removal");

    // Reads fail while that removal waits: before Windows answered, then after it said allowed.
    inbox.values.unread = 2;
    check(inbox.failRead(inbox.beginRead(), std::nullopt), "the failed read is the current one");
    check(inbox.session.generation == removal && inbox.values.access == -2 && inbox.values.notificationEnabled &&
        inbox.values.unread == 2 && inbox.session.canDismiss(removal, closed),
        "a query that threw keeps the permission, the unread count and the pending removal");
    check(inbox.failRead(inbox.beginRead(), 1) && inbox.session.canDismiss(removal, closed),
        "a failed list read keeps the pending removal");
    check(inbox.remove(removal, closed, windows), "the removal goes on after failed reads");
    windows[14] = 300;
    check(inbox.endRead(inbox.beginRead(), listOf(windows)) && inbox.matches(windows) &&
        !inbox.session.dismissed.size(), "the next read confirms the removal and the counts agree");
    check(inbox.values.unread == 2 && inbox.session.arrived.empty(), "what came during the outage is not announced");

    // Windows keeps a notice it was asked to remove.
    const NoticeKey kept{13, 130};
    check(inbox.remove(inbox.dismiss(kept), kept, windows, true), "Windows is asked");
    check(inbox.endRead(inbox.beginRead(), listOf(windows)) && inbox.matches(windows) && inbox.holds(kept) &&
        inbox.values.unread == 2 && inbox.session.arrived.empty(), "a declined removal returns, not as an arrival");

    // An answer that is not "allowed" is a revocation also when it comes from a list read.
    const auto before = inbox.session.generation;
    check(inbox.failRead(inbox.beginRead(), 2) && inbox.session.generation != before && inbox.values.access == 2 &&
        inbox.values.notices.empty(), "a denial ends the session");
}
}

int main() {
    check(dx::failedReadStatus(std::nullopt) == -2, "no answer is a failed read");
    check(dx::failedReadStatus(1) == -2, "an allowed read that failed is a failed read");
    check(dx::failedReadStatus(0) == 0 && dx::failedReadStatus(2) == 2, "an answer that is not allowed is kept");
    check(dx::subscribeAfterRead(false, true, false), "the first list after a failed start subscribes to the event");
    check(!dx::subscribeAfterRead(true, true, false), "a refused subscription is not asked for with every poll");
    check(!dx::subscribeAfterRead(false, true, true), "an event that is there is kept");
    check(!dx::subscribeAfterRead(false, false, false), "the portable build has no event");
    timeline();
    return failures ? 1 : 0;
}
