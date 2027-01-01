#include "app/panels/notice_banner.h"
#include "app/panels/welcome_back.h"
#include "services/notice_session.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <tuple>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<dx::NoticeCell> cellsOf(const std::vector<dx::Notice>& rows, const std::set<std::wstring>& expanded = {},
    bool sections = false, long long freshAfter = 0) {
    return dx::noticeCells(rows, expanded, sections, freshAfter, {}, [](const dx::Notice& notice) { return static_cast<int>(notice.body.size()); });
}
std::wstring keyAt(const std::vector<dx::NoticeCell>& cells, int at) { return at < 0 ? L"" : cells[static_cast<size_t>(at)].key; }

// Newest first, as noticeRows gives them.
const dx::Notice chat3{3, 900, L"Chat", L"t", L"bb", L"chat"}, mail{2, 800, L"Mail", L"t", L"b", L"mail"},
    chat1{1, 700, L"Chat", L"t", L"bbbbb", L"chat"}, bare{4, 600, L"Tool", L"", L"", L""};
const std::vector<dx::Notice> mixed{chat3, mail, chat1, bare};

void checkCells() {
    using Kind = dx::NoticeCell::Kind;
    require(cellsOf({}).empty() && dx::noticeContent({}) == 0, "no notices make no cells");
    const dx::NoticeSizes s;
    const auto closed = cellsOf(mixed);
    require(closed.size() == 3 && closed[0].kind == Kind::stack && closed[1].kind == Kind::card && closed[2].kind == Kind::card,
        "the notices of one app must lie in one stack, placed by the newest");
    require(closed[0].members == std::vector<size_t>{0, 2}, "a stack must hold every notice of its app, newest first");
    require(closed[0].lines == 2 && closed[1].lines == 1 && closed[2].lines == 0, "the text takes no line, one or two");
    const int card = 2 * s.pad + s.meta;
    require(closed[0].height == card + s.title + 2 * s.line + s.more + s.peek && closed[1].height == card + s.title + s.line &&
        closed[2].height == card, "a card must be as high as what it shows");
    require(closed[0].top == 0 && closed[1].top == closed[0].height + s.gap &&
        dx::noticeContent(closed) == closed[2].top + closed[2].height, "cards must follow one another with a gap");

    const auto open = cellsOf(mixed, {dx::noticeGroup(chat3)});
    require(open.size() == 5 && open[0].kind == Kind::head && open[1].kind == Kind::card && open[2].kind == Kind::card,
        "an opened stack must show a head and a card for each notice");
    require(open[0].members.size() == 2 && open[1].members == std::vector<size_t>{0} && open[2].members == std::vector<size_t>{2},
        "the head closes all of them, a card only its own");
    require(open[2].lines == 2, "a long text must stop at two lines");
    require(cellsOf({chat3, mail}, {dx::noticeGroup(chat3)})[0].kind == Kind::card, "a single notice needs no head");

    const auto opening=dx::noticeStackOffsets(closed,open,closed.front(),0,0,4);
    require(opening.size()==open.size() && opening[0]==0 &&
        open[1].top+opening[1]==4 && open[2].top+opening[2]==8 &&
        open[3].top+opening[3]==closed[1].top,
        "the revealed cards should start under the stack and push its neighbor down");
    const auto closing=dx::noticeStackOffsets(open,closed,open.front(),10,0,4);
    require(closing.size()==closed.size() && closing[0]==-10 && closed[1].top+closing[1]==open[3].top-10,
        "a closing stack should account for the previous scroll and lift the next card");

    require(dx::noticeGroup({1, 1, L"A"}) != dx::noticeGroup({1, 1, L"B"}), "apps without an ID are told apart by name");
    require(dx::noticeGroup({1, 1, L"A", L"", L"", L"x"}) == dx::noticeGroup({1, 1, L"B", L"", L"", L"x"}), "an ID goes before the name");
}

void checkSections() {
    using Kind = dx::NoticeCell::Kind;
    const auto cells = cellsOf(mixed, {}, true, 750);
    require(cells.size() == 5 && cells[0].key == L"section\nfresh" && cells[3].key == L"section\nearlier" && cells[4].kind == Kind::card,
        "new groups must come under their own heading");
    require(cells[1].members.size() == 2, "a stack with a new notice keeps its earlier ones");
    require(cellsOf(mixed, {}, true, 900)[0].kind == Kind::stack, "without anything new there must be no headings");
    require(cellsOf(mixed, {}, true, 100).size() == 4, "with only new ones there must be no second heading");
    require(cellsOf(mixed, {}, false, 750).size() == 3, "the history has no headings");
}

void checkFocus() {
    const auto before = cellsOf({chat3, mail, bare});
    const auto key = [&](int at) { return keyAt(before, at); };
    const dx::Notice arrived{9, 999, L"New", L"t", L"b", L"new"};
    require(dx::noticeFocus(cellsOf({arrived, chat3, mail, bare}), key(1), 1) == 2, "an insert above moved the focus to another notice");
    // Closing a card takes the focus to the one that follows it, and at the end to the one before.
    for (int at = 0; at < 3; ++at) {
        std::vector<dx::Notice> left{chat3, mail, bare};
        left.erase(left.begin() + at);
        const auto after = cellsOf(left);
        require(keyAt(after, dx::noticeFocus(after, key(at), at)) == key(at == 2 ? 1 : at + 1),
            "closing a card must pass the focus to its neighbour");
    }
    require(dx::noticeFocus({}, key(0), 0) == -1, "an empty list cannot have the focus");
    require(dx::noticeFocus(before, L"gone", -1) == -1, "an update must not create a focus");
    auto reused = mail;
    reused.time = 801;
    require(cellsOf({chat3, reused, bare})[1].key != key(1), "a reused id is a different notice");

    const auto cells = cellsOf(mixed, {}, true, 750);
    require(dx::noticeFocus(cells, L"gone", 3) == 4, "the focus must not rest on a heading");
    require(dx::noticeStep(cells, 2, 1) == 4 && dx::noticeStep(cells, 4, -1) == 2, "the arrow keys must pass over a heading");
    require(dx::noticeStep(cells, 1, -1) == 1 && dx::noticeStep(cells, 4, 1) == 4, "the arrow keys must stop at the ends");
    require(dx::noticeStep(cells, -1, 1) == 1, "the first key must reach the first card");
}

void checkScroll() {
    const auto before = cellsOf({mail, bare});
    const dx::Notice arrived{9, 999, L"New", L"t", L"b", L"new"};
    const auto after = cellsOf({arrived, mail, bare});
    require(dx::noticeScrollKept(before, after, before[0].key, 5) == 5 + after[1].top, "an arrival moved the card under the pointer");
    require(dx::noticeScrollKept(after, before, before[0].key, 5) == 0, "the scroll must not go past the top");
    require(dx::noticeScrollKept(before, after, L"gone", 5) == 5, "without its card the scroll must stay");

    std::vector<dx::Notice> many;
    for (unsigned i = 0; i < 500; ++i) many.push_back({500 - i, 5000 - static_cast<long long>(i), L"a", L"t", L"b", std::to_wstring(i)});
    const auto cells = cellsOf(many);
    require(cells.size() == 500, "each app must have its card");
    const int step = cells[1].top;
    auto [first, last] = dx::noticeWindow(cells, 0, 3 * step);
    require(first == 0 && last == 4, "controls are needed for what is in sight and one more");
    std::tie(first, last) = dx::noticeWindow(cells, 100 * step, 3 * step);
    require(first == 99 && last == 104, "controls must follow the scroll");
    std::tie(first, last) = dx::noticeWindow(cells, dx::noticeContent(cells) - 3 * step, 3 * step);
    require(last == 500 && last - first <= 5, "the window must end with the list");
    std::tie(first, last) = dx::noticeWindow({}, 0, 100);
    require(first == last, "an empty list needs no controls");
}

void checkTexts() {
    constexpr long long second = 10'000'000, minute = 60 * second, hour = 60 * minute, day = 24 * hour;
    const long long now = 155'000 * day + 15 * hour; // 15:00
    require(dx::noticeTime(now + minute, now) == L"今" && dx::noticeTime(now - 59 * second, now) == L"今", "a notice of this minute");
    require(dx::noticeTime(now - 2 * minute, now) == L"2 分前" && dx::noticeTime(now - 59 * minute, now) == L"59 分前", "minutes ago");
    require(dx::noticeTime(now - 5 * hour - 18 * minute, now) == L"9:42", "a notice of today shows its time");
    require(dx::noticeTime(now - 16 * hour, now) == L"昨日", "a notice of yesterday");
    require(dx::noticeTime(now - 3 * day, now).find(L'/') != std::wstring::npos, "an older notice shows its date");
    require(dx::noticeText(L"  a \r\n\n b\tc ") == L"a b c" && dx::noticeText(L"\n").empty(), "line breaks must become single spaces");
}

void checkBanner() {
    const dx::Notice a1{1, 10, L"Chat", L"", L"", L"chat"}, a2{2, 20, L"Chat", L"", L"", L"chat"}, b{3, 30, L"Mail", L"", L"", L"mail"},
        bare{4, 40, L"Tool"}, old{9, 5, L"Chat", L"", L"", L"chat"};
    const auto keys = [](std::initializer_list<dx::Notice> list) {
        std::vector<dx::NoticeKey> result;
        for (const auto& notice : list) result.push_back(dx::keyOf(notice));
        return result;
    };
    auto next = dx::nextBanner({}, {a2, a1, old}, keys({a1, a2}), {});
    require(next && next->notice.id == 2 && next->more == 1, "arrivals of one app must share a banner; earlier notices do not count");
    next = dx::nextBanner(dx::NoticeBanner{a1, 2}, {a2, a1}, keys({a2}), {});
    require(next && next->notice.id == 2 && next->more == 3, "a further arrival must be added to the banner on screen");
    next = dx::nextBanner(dx::NoticeBanner{a1, 2}, {b, a1}, keys({b}), {});
    require(next && next->notice.id == 3 && next->more == 0, "another app must start its own banner");
    require(!dx::nextBanner({}, {a1}, {}, {}) && !dx::nextBanner({}, {a1}, keys({b}), {}), "without an arrival in the list there is no banner");

    const std::vector<std::wstring> quiet{dx::quietEntry(b), dx::quietEntry(bare)};
    require(!dx::nextBanner(dx::NoticeBanner{a1}, {bare, b, a1}, keys({b, bare}), quiet), "a quiet app must not change what is shown");
    next = dx::nextBanner({}, {b, a1}, keys({b, a1}), quiet);
    require(next && next->notice.id == 1, "a quiet app must not hide the arrival of another");
    auto renamed = b;
    renamed.app = L"Mail 2";
    require(dx::noticeQuiet(quiet, renamed), "an app must stay quiet when its name changes");
    require(!dx::noticeQuiet(quiet, {5, 1, L"Other"}) && !dx::noticeQuiet(quiet, {5, 1, L"Mail"}), "apps without an ID are told apart by name");
    require(dx::quietName(quiet[0]) == L"Mail" && dx::quietName(quiet[1]) == L"Tool" && dx::quietName(L"id") == L"id" &&
        dx::quietName(L"id\n") == L"id", "the settings need a name for every entry");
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
    require(shown.size() == 3 && shown[0].id == 3 && shown[1].id == 2 && shown[2].id == 1, "rows must come newest first");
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

void checkSession() {
    dx::ServiceSnapshot values;
    values.notificationEnabled = true;
    values.access = 1;
    values.notices = mixed;
    values.unread = 7;
    values.recent.push_back(mail);
    values.arrival.sequence = 10;
    values.media.title = L"playing";
    dx::NoticeSession inbox;
    inbox.synced = inbox.syncing = inbox.probing = inbox.dirty = inbox.requesting = true;
    inbox.probeFrom = 41;
    inbox.probed.push_back({41, 100, 200});
    inbox.arrived.push_back(keyOf(mail));
    const auto old = inbox.generation;
    inbox.dismissed.add(keyOf(mail));
    require(inbox.canDismiss(old, keyOf(mail)), "a dismissal must run in the session that requested it");

    // The permission dialog, a list read, and a dismissal can all outlive a stop.
    inbox.reset(values, -1);
    require(values.notices.empty() && values.recent.empty() && !values.unread && !values.arrival.sequence &&
        values.media.title == L"playing", "stopping clears only the notification presentation");
    require(!inbox.synced && !inbox.syncing && !inbox.probing && !inbox.dirty && !inbox.requesting &&
        !inbox.probeFrom && inbox.probed.empty() && inbox.arrived.empty() && !inbox.dismissed.size(),
        "a fresh session must not inherit IDs, work or unread arrivals");
    inbox.requesting = true;
    inbox.dismissed.add(keyOf(mail));
    require(!inbox.canDismiss(old, keyOf(mail)), "an old removal cannot touch the new session");
    require(!inbox.finishRequest(old, values, 1) && !inbox.finishRequest(old, values, -2) &&
        inbox.requesting && values.access == -1, "late grant or failure must not finish a newer request");
    require(inbox.finishRequest(inbox.generation, values, 1) && !inbox.requesting && values.access == 1,
        "the current grant is applied");
    bool retry = false;
    inbox.syncing = inbox.dirty = true;
    require(!inbox.finishRead(old, retry) && inbox.syncing && inbox.dirty && !retry,
        "an old read must not clear the active read or consume its queued refresh");
    require(inbox.finishRead(inbox.generation, retry) && !inbox.syncing && !inbox.dirty && retry,
        "the current read gives the pending event one follow-up");
    const auto removing = inbox.generation;
    inbox.synced = true;
    inbox.lastPoll = 101;
    inbox.readFailed(values);
    require(!inbox.synced && values.access == -2 && inbox.lastPoll == 101 &&
        inbox.canDismiss(removing, keyOf(mail)), "a failed read preserves the backoff and pending removals");
    const auto before = ++inbox.order;
    inbox.dismissed.asked(keyOf(mail), ++inbox.order);
    auto list = mixed;
    require(inbox.dismissed.reconcile(list, before).empty() && list.size() == mixed.size() - 1,
        "a removal stays hidden during a slower read");
    list = mixed;
    require(inbox.dismissed.reconcile(list, ++inbox.order) == std::vector{keyOf(mail)},
        "the immediate follow-up can restore a removal Windows declined without waiting for a clock tick");
    values.notices = mixed;
    values.unread = 1;
    inbox.requesting = true;
    const auto granted = inbox.generation;
    require(inbox.finishRequest(granted, values, 2) && values.notices.empty() && !values.unread &&
        inbox.generation != granted && dx::noticeMode(values) == dx::NoticeMode::blocked,
        "denial invalidates an outstanding read and hides the previous content");
}

void checkDismissal() {
    const dx::Notice a{1, 100, L"a"}, b{2, 200, L"b"}, c{3, 300, L"c"};
    dx::DismissedNotices closed;
    require(closed.add(dx::keyOf(a)) && !closed.add(dx::keyOf(a)), "only one worker can take a dismissal");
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

void checkWelcome() {
    using Kind=dx::WelcomeLine::Kind;
    const auto notice=[](unsigned id,long long time,const wchar_t* app){
        dx::Notice made;
        made.id=id;made.time=time;made.app=app;made.source=std::wstring(L"id.")+app;made.title=L"secret";made.body=L"secret";
        return made;
    };
    const dx::Absence absence{1000,500,72*60000ull};
    const std::vector<dx::Notice> notices{notice(9,1900,L"Mail"),notice(8,1800,L"Chat"),notice(7,1700,L"Chat"),notice(6,1600,L"News"),
        notice(5,1500,L"Shop"),notice(4,1400,L"Loud"),notice(3,999,L"Chat")};
    const std::vector<std::wstring> quiet{dx::quietEntry(notices[5])};
    std::vector<dx::ActivityItem> tasks;
    const auto task=[&](const wchar_t* name,dx::ActivityState state,std::uint64_t changed){tasks.push_back({L"command",name,{},state,changed});};
    task(L"old",dx::ActivityState::done,499);
    task(L"build",dx::ActivityState::done,500);
    task(L"runs",dx::ActivityState::running,900);
    task(L"asks",dx::ActivityState::waiting,10);
    const auto card=dx::welcomeCard(absence,notices,quiet,tasks);
    require(card.lines.size()==3&&card.has(Kind::notices)&&card.has(Kind::waiting)&&card.has(Kind::done)&&card.tasks(),
        "the card must tell of the notices, of what waits and of what is done");
    const auto& came=card.lines[0];
    require(came.count==5&&came.names==std::vector<std::wstring>{L"Chat 2",L"Mail",L"News"}&&came.others==1,
        "the notices of the absence must be counted by app, without quiet apps and older ones");
    require(card.lines[1].count==1&&card.lines[1].names[0]==L"asks","a task that waits counts since whenever it waits");
    require(card.lines[2].count==1&&card.lines[2].names[0]==L"build","only a task that ended during the absence counts as done");
    require(dx::welcomeTitle(came,false)==L"通知 5 件"&&dx::welcomeDetail(came,false)==L"Chat 2、Mail、News ほか 1","the Japanese text is wrong");
    require(dx::welcomeTitle(card.lines[2],true)==L"1 task finished"&&dx::welcomeDetail(came,true)==L"Chat 2, Mail, News and 1 more","the English text is wrong");
    for(const auto& line:card.lines)
        require(dx::welcomeDetail(line,false).find(L"secret")==std::wstring::npos,"the text of a notification must never be on the card");
    require(dx::welcomeCard({2000,2000,60000},notices,quiet,{}).lines.empty(),"nothing new must leave the card empty");
    require(dx::welcomeAway(72*60000ull,false)==L"1 時間 12 分の離席"&&dx::welcomeAway(3600000,false)==L"1 時間の離席"&&
        dx::welcomeAway(119999,false)==L"1 分の離席"&&dx::welcomeAway(90000000,true)==L"Away for over a day","how long it was is wrong");
}
}

int main() {
    try {
        checkCells();
        checkSections();
        checkFocus();
        checkScroll();
        checkTexts();
        checkBanner();
        checkWelcome();
        checkDoublePress();
        checkRebuild();
        checkSession();
        checkDismissal();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "NoticeViewScenario: %s\n", error.what());
        return 1;
    }
    return 0;
}
