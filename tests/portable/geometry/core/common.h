#pragma once
// Win32 geometry used by widget_place.h, scoped to the portable widget-arrange target.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

using LONG = std::int32_t;
using UINT = std::uint32_t;
struct POINT { LONG x, y; };
struct SIZE { LONG cx, cy; };
struct RECT { LONG left, top, right, bottom; };
inline constexpr int FALSE = 0;

inline int MulDiv(int value, int scale, int divisor) {
    // All scale factors and divisors in these tests are positive. Halfway rounds away from zero.
    const auto product = static_cast<std::int64_t>(value) * scale;
    return static_cast<int>((product + (product < 0 ? -divisor / 2 : divisor / 2)) / divisor);
}
inline void OffsetRect(RECT* box, LONG x, LONG y) {
    box->left += x; box->right += x;
    box->top += y; box->bottom += y;
}
inline void InflateRect(RECT* box, LONG x, LONG y) {
    box->left -= x; box->right += x;
    box->top -= y; box->bottom += y;
}
inline bool EqualRect(const RECT* a, const RECT* b) {
    return a->left == b->left && a->right == b->right && a->top == b->top && a->bottom == b->bottom;
}
inline bool IntersectRect(RECT* out, const RECT* a, const RECT* b) {
    *out = {std::max(a->left, b->left), std::max(a->top, b->top),
            std::min(a->right, b->right), std::min(a->bottom, b->bottom)};
    if (out->left < out->right && out->top < out->bottom) return true;
    *out = {};
    return false;
}
namespace dx {
inline int dip(int value, UINT dpi) { return MulDiv(value, dpi, 96); }
inline UINT scaledDpi(UINT dpi, int percent) { return static_cast<UINT>(MulDiv(dpi, percent, 100)); }
}
