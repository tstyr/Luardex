#pragma once
#include "services/notice_dismissal.h"
#include <optional>

namespace dx {
// What a list read that brought no list says about the permission. `answered` is what Windows replied, if the
// question got that far; 1 is allowed. -2: only the read failed. A call that threw is not a revocation.
inline int failedReadStatus(std::optional<int> answered) {
    return !answered || *answered == 1 ? -2 : *answered;
}

// Whether a list read that worked also has to subscribe to the change event: only the first one after a time without
// a list, so that a subscription Windows refuses is not asked for again with every poll. Without a package identity
// there is no event.
inline bool subscribeAfterRead(bool synced, bool identity, bool subscribed) {
    return !synced && identity && !subscribed;
}

// Protected by Services::State::lock. A Windows call can finish after notifications have been
// switched off and on again. Its result and its in-flight flags belong to the old session.
struct NoticeSession {
    using Generation = unsigned long long;
    Generation generation{};
    // Order list reads, removals and ID probes even if they all happen in one GetTickCount64 tick.
    unsigned long long order{};
    bool requesting{}, synced{}, syncing{}, dirty{}, probing{};
    bool subscribe{}; // Asked of the UI thread: see subscribeAfterRead().
    ULONGLONG lastPoll{};
    unsigned probeFrom{};
    long probeError{};
    struct Probed { unsigned id{}; long long time{}; ULONGLONG at{}; };
    std::vector<Probed> probed;
    DismissedNotices dismissed;
    std::vector<NoticeKey> arrived;

    bool finishRead(Generation read, bool& retry) {
        if (read != generation) return false;
        syncing = false;
        retry = dirty;
        dirty = false;
        return !requesting;
    }

    // Failure to fetch the list does not revoke permission or cancel pending removals.
    void readFailed(ServiceSnapshot& values) {
        synced = false;
        probed.clear();
        arrived.clear();
        values.access = -2;
        values.notices.clear();
        values.recent.clear();
        values.arrival = {};
    }

    // Forget the presentation and in-flight work, not the separately managed history on disk.
    void reset(ServiceSnapshot& values, int access) {
        const auto next = generation + 1;
        *this = {};
        generation = next;
        values.access = access;
        values.notices.clear();
        values.recent.clear();
        values.unread = 0;
        values.arrival = {};
    }

    bool finishRequest(Generation request, ServiceSnapshot& values, int access) {
        if (!requesting || generation != request) return false;
        requesting = false;
        if (access == 1) values.access = access;
        else reset(values, access);
        return true;
    }

    bool canDismiss(Generation request, const NoticeKey& key) const {
        return generation == request && dismissed.hides(key);
    }
};
}
