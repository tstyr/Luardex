// The appearance editor of the debug menu reads and writes colours as #RRGGBB and copies them as RGB().
#include "app/debug/appearance_values.h"

#include <climits>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace dx::debug;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

constexpr unsigned long rgb(unsigned r, unsigned g, unsigned b) { return r | g << 8 | b << 16; }
}

int main() {
    require(formatColor(rgb(181, 230, 211)) == L"#B5E6D3", "a colour is written red first");
    require(formatColor(0) == L"#000000" && formatColor(rgb(255, 255, 255)) == L"#FFFFFF", "the ends are padded");
    require(parseColor(L"#B5E6D3") == rgb(181, 230, 211), "a written colour is read back");
    require(parseColor(L"  b5e6d3 ") == rgb(181, 230, 211), "the hash, case and spaces do not matter");
    require(!parseColor(L"#B5E6D") && !parseColor(L"#B5E6D3F") && !parseColor(L"#B5E6DG") && !parseColor(L""),
        "anything but six hexadecimal digits is refused");
    for (unsigned long color : {rgb(1, 2, 3), rgb(254, 128, 7), rgb(22, 106, 82)})
        require(parseColor(formatColor(color)) == color, "every colour survives a round trip");
    require(rgbLiteral(rgb(32, 34, 40)) == L"RGB(32,34,40)", "the copied form matches design.h");
    require(snapWeight(0) == 100 && snapWeight(449) == 400 && snapWeight(450) == 500 && snapWeight(1000) == 900,
        "weights snap to hundreds between 100 and 900");
    require(snapWeight(INT_MIN) == 100 && snapWeight(INT_MAX) == 900, "clamp before rounding extreme weights");
    std::puts("appearance values ok");
}
