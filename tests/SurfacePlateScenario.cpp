#include "graphics/design.h"
#include "graphics/glass.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace dx;
using namespace dx::ui;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

void checkCoverage() {
    const Plate plate{{10, 10, 50, 30}, 10, RGB(255, 255, 255), 51};
    require(plate.coverage(30, 20) == 51 / 255.f, "the middle should carry the plate's alpha");
    require(plate.coverage(9, 20) == 0 && plate.coverage(50, 20) == 0, "nothing outside the rectangle");
    require(plate.coverage(10, 10) == 0, "a rounded corner should not be filled");
    require(plate.coverage(10, 20) > 0, "the straight edge should be filled");
}

void checkComposite() {
    const std::array<Plate, 2> plates{{{{0, 0, 20, 20}, 0, RGB(255, 0, 0), 255}, {{10, 0, 20, 20}, 0, RGB(0, 0, 255), 128}}};
    require(underPlates(RGB(0, 255, 0), plates, 5, 5) == RGB(255, 0, 0), "an opaque plate replaces the colour");
    const auto mixed = underPlates(RGB(0, 255, 0), plates, 15, 5);
    require(GetRValue(mixed) == 127 && GetBValue(mixed) == 128 && GetGValue(mixed) == 0, "plates apply in order");
    require(underPlates(RGB(1, 2, 3), plates, 40, 40) == RGB(1, 2, 3), "outside every plate the colour stays");
}

void checkChanges() {
    const Plate first{{0, 0, 10, 10}, 4, RGB(1, 1, 1), 20}, second{{30, 0, 40, 10}, 4, RGB(1, 1, 1), 20};
    Plate brighter = second;
    brighter.alpha = 40;
    const std::vector<Plate> before{first, second};
    const RECT none = changedPlates(before, before);
    require(IsRectEmpty(&none), "no change, nothing to repaint");
    auto changed = changedPlates(before, std::vector<Plate>{first, brighter});
    require(changed.left == 30 && changed.right == 40, "only the changed plate is repainted");
    changed = changedPlates(before, std::vector<Plate>{second});
    require(changed.left == 0 && changed.right == 10, "a removed plate is repainted");
    // Overlapping plates of different colours: swapping them changes the shared pixels.
    const Plate over{{0, 0, 10, 10}, 4, RGB(9, 9, 9), 20};
    changed = changedPlates(std::vector<Plate>{first, over}, std::vector<Plate>{over, first});
    require(changed.left == 0 && changed.right == 10, "a new order repaints the overlap");
    // A veil equal to the plate under it is still a change, when it arrives and when it leaves.
    changed = changedPlates(before, std::vector<Plate>{first, second, second});
    require(changed.left == 30 && changed.right == 40, "an added copy of a plate is repainted");
    changed = changedPlates(std::vector<Plate>{first, first, second}, before);
    require(changed.left == 0 && changed.right == 10, "a removed copy of a plate is repainted");
    // The veil moves from one plate to another: both places are repainted.
    changed = changedPlates(std::vector<Plate>{first, first, second}, std::vector<Plate>{first, second, second});
    require(changed.left == 0 && changed.right == 40, "both ends of a moved veil are repainted");

    const Plate middle{{12, 1, 28, 9}, 3, RGB(4, 5, 6), 80};
    const std::vector<Plate> withHover{first, middle, second};
    changed = changedPlates(before, withHover);
    require(EqualRect(&changed, &middle.area), "only the inserted hover veil changes");
    changed = changedPlates(withHover, before);
    require(EqualRect(&changed, &middle.area), "only the removed hover veil changes");
    const Plate tint{middle.area, middle.radius, RGB(90, 90, 90), 40};
    changed = changedPlates(std::vector<Plate>{first, middle, tint, second},
        std::vector<Plate>{first, tint, middle, second});
    require(EqualRect(&changed, &middle.area), "unchanged ends stay outside the reorder");
}

struct Canvas {
    HDC dc{CreateCompatibleDC(nullptr)};
    HBITMAP bitmap{};
    DWORD* pixels{};
    Canvas() {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = 8; info.bmiHeader.biHeight = -4;
        info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
        SelectObject(dc, bitmap);
    }
    ~Canvas() { DeleteDC(dc); DeleteObject(bitmap); }
    DWORD at(int x, int y) const { GdiFlush(); return pixels[y * 8 + x] & 0xFFFFFF; }
};

void checkKeyedPaint() {
    const std::vector<DWORD> under(8 * 4, 0x00203040);
    const auto draw = [](HDC dc, RECT) {
        const RECT mark{1, 1, 3, 3};
        const auto brush = CreateSolidBrush(RGB(200, 100, 50));
        FillRect(dc, &mark, brush);
        DeleteObject(brush);
    };
    Canvas keyed;
    require(keyed.pixels != nullptr, "test bitmap unavailable");
    paintOverUnderlay(keyed.dc, {0, 0, 8, 4}, under, RGB(36, 39, 45), true, draw);
    require(keyed.at(1, 1) == 0x00C86432, "drawn pixels stay");
    require(keyed.at(5, 2) == 0x0024272D, "untouched pixels become the key");
    Canvas opaque;
    paintOverUnderlay(opaque.dc, {0, 0, 8, 4}, under, RGB(36, 39, 45), false, draw);
    require(opaque.at(5, 2) == 0x00203040, "without a key the underlay is shown");

    // A painter may fail after the temporary DIB was selected. Neither its DC nor the bitmap may escape.
    struct Interrupted {};
    const auto before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 0; i < 16; ++i) {
        try {
            paintOverUnderlay(keyed.dc, {0, 0, 8, 4}, under, 0, true, [](HDC, RECT) { throw Interrupted{}; });
            require(false, "the painter's failure reaches its caller");
        } catch (const Interrupted&) {}
    }
    require(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) == before, "temporary DCs and bitmaps released on failure");
    require(keyed.at(1, 1) == 0x00C86432, "an unfinished frame is not shown");
}

void checkUnderlayBeforeDrawing() {
    const GlassSurface surface;
    std::array<DWORD, 4> out{};
    require(!surface.underlay({0, 0, 2, 2}, out), "there is no underlay before the material exists");
}

double luminance(COLORREF color, float share) {
    const auto linear = [&](BYTE value) {
        const double v = value * share / 255.0;
        return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
    };
    return .2126 * linear(GetRValue(color)) + .7152 * linear(GetGValue(color)) + .0722 * linear(GetBValue(color));
}

void checkLightOverDark() {
    Material thin{day.raised, day.base, RGB(255, 255, 255), day.accent, true};
    for (const bool frost : {false, true})
        for (int opacity = 75; opacity <= 100; ++opacity) {
            thin.frost = frost;
            thin.opacity = opacity;
            auto covering = thin;
            covering.darkBehind = true;
            const float share = bodyAlpha(covering);
            // Secondary text on the darkest part of the surface, over black.
            require((luminance(day.raised, share) + .05) / (luminance(day.quiet, 1) + .05) >= 3.4,
                "secondary text should stay readable on a light surface over dark windows");
            require(share >= bodyAlpha(thin) && share < 1, "the surface gets denser but stays translucent");
            covering.light = false;
            auto dark = thin;
            dark.light = false;
            require(bodyAlpha(covering) == bodyAlpha(dark), "a dark surface over dark windows keeps its density");
        }
    Material panel{day.raised, day.base, RGB(255, 255, 255), day.accent, true};
    panel.density = 1;
    auto covering = panel;
    covering.darkBehind = true;
    require(bodyAlpha(covering) == bodyAlpha(panel), "a panel that is already dense stays as it is");
    covering.opaque = true;
    require(bodyAlpha(covering) == 1, "without transparency the surface is opaque");
}
}

int main() {
    checkCoverage();
    checkComposite();
    checkChanges();
    checkKeyedPaint();
    checkUnderlayBeforeDrawing();
    checkLightOverDark();
    std::puts("surface plates OK");
    return 0;
}
