#pragma once
#include "core/common.h"

namespace dx {
// How well a window fits the app that a media session names; 0 is not at all. A session names its app by
// AppUserModelID, or by file name when a desktop app has none.
int mediaSourceRank(std::wstring_view session,std::wstring_view windowId,std::wstring_view processId,std::wstring_view exe);
// Brings a window of the app to the front, preferring one that shows the title; without a window it
// starts the app from the Start menu's entry. A browser's window is brought forward as it is: which tab
// plays is not known, and no page is opened. False if neither was possible.
bool showMediaSource(const std::wstring& session,const std::wstring& title);
}
