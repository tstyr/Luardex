#include "app/panels/notice_view.h"
#include "services/notice_dismissal.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkSelection() {
    const dx::Notice first{1, 100, L"a", L"first", L"", L""}, picked{2, 200, L"b", L"picked", L"", L""},
        last{3, 300, L"c", L"last", L"", L""}, arrived{4, 400, L"a", L"arrived", L"", L""};
    const dx::NoticeKey key{picked.id, picked.time};

    require(dx::noticeSelection({first, picked, last}, false, false, {}) == 0, "a newly opened list must select its first row");
    require(dx::noticeSelection({}, false, false, {}) == -1, "an empty list cannot have a selection");
    require(dx::noticeSelection({first, arrived, picked, last}, true, true, key) == 2, "an insert above moved the selection");
    require(dx::noticeSelection({first, last}, true, true, key) == -1, "a vanished notice must not hand its selection to another");
    require(dx::noticeSelection({}, true, true, key) == -1, "a refresh into an empty list kept a selection");
    require(dx::noticeSelection({first, picked, last}, true, true, {}) == -1, "a refresh must not create a selection");
    require(dx::noticeSelection({first, {picked.id, 201, L"b"}}, true, true, key) == -1, "a reused id is a different notice");
    require(dx::noticeSelection({first, {5, picked.time, L"b"}}, true, true, key) == -1, "an equal time is a different notice");
}

void checkRemoval() {
    const std::vector<dx::Notice> rows{{1, 100, L"a"}, {2, 200, L"b"}, {3, 300, L"c"}};
    for (int at = 0; at < 3; ++at) {
        // The neighbour is picked while the row is still listed; the refresh without it then keeps that notice.
        const auto& next = rows[dx::noticeNeighbour(at, 3)];
        auto left = rows;
        left.erase(left.begin() + at);
        require(dx::noticeSelection(left, true, true, dx::NoticeKey{next.id, next.time}) == std::min(at, 1),
            "removing a row must select its neighbour at the same position, clamped to the end");
    }
    require(dx::noticeNeighbour(0, 1) == 0, "the only row has no neighbour");
    require(dx::noticeNeighbour(-1, 3) == -1, "removal without a selection must not create one");
}

void checkDoublePress() {
    require(!dx::noticeDismissRepeated({}, 1000, 500), "the first press must act");
    require(dx::noticeDismissRepeated(1000, 1000, 500), "a press in the same tick acted on the neighbour");
    require(dx::noticeDismissRepeated(1000, 1499, 500), "the second press of a double-click closed the neighbour");
    require(!dx::noticeDismissRepeated(1000, 1500, 500), "a later press must act");
}

void checkRebuild() {
    dx::ServiceSnapshot snapshot;
    require(dx::noticeMode(snapshot) == dx::NoticeMode::off, "notifications start switched off");
    snapshot.notificationEnabled = true;
    require(dx::noticeMode(snapshot) == dx::NoticeMode::blocked, "missing access must show the access buttons");
    snapshot.notices = {{1, 100, L"b", L"one", L"body", L"source"}, {2, 200, L"a", L"two", L"", L""},
        {3, 300, L"a", L"three", L"", L""}};
    snapshot.recent = {{4, 400, L"z", L"old", L"", L""}};
    require(dx::noticeRows(snapshot, false).empty(), "rows must be empty without access");
    snapshot.access = 1;
    require(dx::noticeMode(snapshot) == dx::NoticeMode::list, "allowed access must show the list");

    const auto shown = dx::noticeRows(snapshot, false);
    require(shown.size() == 3 && shown[0].id == 2 && shown[1].id == 3 && shown[2].id == 1,
        "rows must be grouped by app and keep their order within an app");
    require(dx::noticeSelection(shown, true, false, {}) == -1, "a refresh from the permission buttons must not select a row");
    require(dx::noticeSelection(shown, true, false, dx::NoticeKey{shown[0].id, shown[0].time}) == -1,
        "without a list shown before there is no selection to keep");
    const auto history = dx::noticeRows(snapshot, true);
    require(history.size() == 1 && history[0].id == 4, "history mode must list the history");

    snapshot.unread = 7;
    require(dx::sameNotices(shown, dx::noticeRows(snapshot, false)), "marking read must not rebuild the list");
    const auto changed = [&](auto edit) {
        auto next = shown;
        edit(next);
        return !dx::sameNotices(shown, next);
    };
    require(changed([](auto& rows) { rows.pop_back(); }), "a removed row was ignored");
    require(changed([](auto& rows) { rows.push_back({9, 900, L"z", L"", L"", L""}); }), "an added row was ignored");
    require(changed([](auto& rows) { rows[0].id = 9; }), "a changed id was ignored");
    require(changed([](auto& rows) { rows[0].time = 9; }), "a changed time was ignored");
    require(changed([](auto& rows) { rows[0].app = L"x"; }), "a changed app name was ignored");
    require(changed([](auto& rows) { rows[0].title = L"x"; }), "a changed title was ignored");
    require(changed([](auto& rows) { rows[0].body = L"x"; }), "a changed body was ignored");
    require(changed([](auto& rows) { rows[0].source = L"x"; }), "a changed source was ignored");
}

void checkDismissal() {
    const dx::Notice a{1, 100, L"a"}, b{2, 200, L"b"}, c{3, 300, L"c"};
    dx::DismissedNotices closed;
    closed.add(dx::keyOf(a));
    closed.add(dx::keyOf(a));
    require(closed.size() == 1, "closing twice counts once");
    require(closed.hides(dx::keyOf(a)) && !closed.hides(dx::keyOf(b)), "only the closed notice is hidden");
    require(!closed.hides({a.id, a.time + 1}), "a reused id is a different notice");

    // Windows was not asked yet: every read still holds it.
    std::vector<dx::Notice> list{a, b, c};
    require(closed.reconcile(list, 1000).empty() && list.size() == 2, "a notice waiting for its removal came back");
    closed.asked(dx::keyOf(a), 1500);
    list = {a, b, c};
    require(closed.reconcile(list, 1400).empty() && list.size() == 2, "a read that began before the removal brought it back");
    list = {b, c};
    require(closed.reconcile(list, 1600).empty() && list.size() == 2 && closed.size() == 0, "a confirmed removal must be forgotten");

    closed.add(dx::keyOf(b));
    closed.asked(dx::keyOf(b), 2000);
    list = {b, c};
    const auto kept = closed.reconcile(list, 2100);
    require(kept.size() == 1 && kept[0] == dx::keyOf(b) && list.size() == 2 && !closed.hides(dx::keyOf(b)),
        "a notice that Windows kept must come back, told apart from an arrival");
}
}

int main() {
    try {
        checkSelection();
        checkRemoval();
        checkDoublePress();
        checkRebuild();
        checkDismissal();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "NoticeViewScenario: %s\n", error.what());
        return 1;
    }
    return 0;
}
