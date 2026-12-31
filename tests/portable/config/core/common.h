#pragma once
// What services/config.h and the headers it includes take from the Windows headers, for the portable
// theme-pack-ambient target only. Nothing here is called by the test; the types only have to be there.
#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using LONG = long; // As LONG_MAX, which the widget sizes are compared with.
using UINT = unsigned int;
struct POINT { LONG x, y; };
struct SIZE { LONG cx, cy; };
struct RECT { LONG left, top, right, bottom; };

inline int MulDiv(int value, int scale, int divisor) {
    // All scale factors and divisors here are positive. Halfway rounds away from zero.
    const auto product = static_cast<std::int64_t>(value) * scale;
    return static_cast<int>((product + (product < 0 ? -divisor / 2 : divisor / 2)) / divisor);
}
namespace dx {
namespace fs = std::filesystem;
}
