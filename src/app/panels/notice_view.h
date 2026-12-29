#pragma once
#include "services/services.h"
#include <cstdint>
#include <functional>
#include <set>

namespace dx {
// What the notification panel shows: the enable button, the access buttons or the list.
enum class NoticeMode { off, blocked, list };
NoticeMode noticeMode(const ServiceSnapshot& snapshot);
// The notices of the list, newest first; empty unless the mode is list.
std::vector<Notice> noticeRows(const ServiceSnapshot& snapshot,bool history);
bool sameNotices(const std::vector<Notice>& a,const std::vector<Notice>& b);
// The same for all notices of one app. A name stands in for an app without an ID.
std::wstring noticeGroup(const Notice& notice);

// One piece of the list. The notices of one app lie in a stack, with the newest on top, until the user opens it:
// then a head with the name of the app is followed by a card for each.
struct NoticeCell {
    enum class Kind { section,head,card,stack };
    Kind kind{};
    std::wstring key;            // The same for the same thing in every update.
    std::wstring group;
    std::vector<size_t> members; // Places in the rows. What closing this closes, newest first.
    int top{},height{};
    int lines{};                 // Of the text below the title.
};
struct NoticeSizes { int section{30},head{36},gap{8},pad{12},meta{17},title{21},line{20},more{21},peek{10}; };
// freshAfter: a group with a notice newer than that comes under 新着, the others under 以前. Without a new one, or
// without sections, there are no such headings. lines: how many the text of a notice takes, at most two.
std::vector<NoticeCell> noticeCells(const std::vector<Notice>& rows,const std::set<std::wstring>& expanded,bool sections,
    long long freshAfter,const NoticeSizes& sizes,const std::function<int(const Notice&)>& lines);
inline int noticeContent(const std::vector<NoticeCell>& cells) {return cells.empty()?0:cells.back().top+cells.back().height;}
// Where the focus goes after an update: it stays with its cell; when that is gone, it takes the one at the same
// place, or the last one. Never a section heading. -1: nothing is left.
int noticeFocus(const std::vector<NoticeCell>& cells,const std::wstring& key,int before);
// The next cell that can be used in that direction, or `from` when there is none.
int noticeStep(const std::vector<NoticeCell>& cells,int from,int step);
// The scroll that leaves the cell where the user sees it, though others came or went above it.
int noticeScrollKept(const std::vector<NoticeCell>& before,const std::vector<NoticeCell>& after,const std::wstring& key,int scroll);
// The cells between which the window lies, with one more on both sides for the keyboard. {0,0}: none.
std::pair<size_t,size_t> noticeWindow(const std::vector<NoticeCell>& cells,int scroll,int view);
// Initial vertical offsets after a stack opens or closes, in viewport coordinates.
std::vector<int> noticeStackOffsets(const std::vector<NoticeCell>& before,const std::vector<NoticeCell>& next,
    const NoticeCell& toggled,int beforeScroll,int scroll,int step);

// Closing a card moves the next one under the pointer, so the second press of a double-click would act on a
// notice the user did not choose. True when a press follows the previous one that acted this closely.
bool noticeDismissRepeated(std::optional<std::uint64_t> previous,std::uint64_t now,std::uint32_t doubleClickTime);

// The time as Windows gives it with a notice, in UTC.
inline long long noticeNow100ns() {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    return static_cast<long long>((static_cast<unsigned long long>(now.dwHighDateTime)<<32)|now.dwLowDateTime);
}
// How long ago, or when. Both times are local, in the unit of FILETIME.
std::wstring noticeTime(long long created,long long now);
// The text on one line: some apps send line breaks and rows of spaces.
std::wstring noticeText(const std::wstring& text);
}
