#pragma once
// Win32 surface for the launcher-tiles scenario only. Each pointer represents a separate control.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

using UINT = unsigned;
struct RECT { int left, top, right, bottom; };
struct POINT { int x, y; };
struct Button { bool shown{}; RECT box{}; };
using HWND = Button*;
using HDWP = int*;
constexpr int GWL_STYLE = 1, WS_VISIBLE = 2;
constexpr UINT SWP_NOACTIVATE = 1, SWP_NOZORDER = 2, SWP_NOREDRAW = 4, SWP_SHOWWINDOW = 8, SWP_HIDEWINDOW = 16;
inline int width(RECT r) { return r.right - r.left; }
inline int height(RECT r) { return r.bottom - r.top; }
inline int GetWindowLongPtrW(HWND h, int) { return h->shown ? WS_VISIBLE : 0; }
inline bool GetWindowRect(HWND h, RECT* box) { *box = h->box; return true; }
inline void MapWindowPoints(HWND, HWND, POINT*, UINT) {}
inline bool EqualRect(const RECT* a, const RECT* b) {
    return a->left == b->left && a->right == b->right && a->top == b->top && a->bottom == b->bottom;
}
HDWP BeginDeferWindowPos(int);
HDWP DeferWindowPos(HDWP, HWND, HWND, int, int, int, int, UINT);
bool EndDeferWindowPos(HDWP);
bool SetWindowPos(HWND, HWND, int, int, int, int, UINT);
inline int MulDiv(int value, int multiplier, int divisor) {
    return static_cast<int>((static_cast<std::int64_t>(value) * multiplier + divisor / 2) / divisor);
}
