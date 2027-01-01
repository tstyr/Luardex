#include "graphics/design.h"
#include "graphics/glass.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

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

void verifyRegion(const SurfaceShape& shape) {
    const HRGN region = shape.region();
    if (shape.width <= 0 || shape.height <= 0 || shape.height > 16384) {
        require(region == nullptr, "invalid shapes should produce no region");
        return;
    }
    require(region != nullptr, "valid shapes should produce a region");
    RECT box{};
    require(GetRgnBox(region, &box) != ERROR, "region bounds should be readable");
    require(box.left == 0 && box.top == 0 && box.right == shape.width && box.bottom == shape.height,
        "region bounds should match the shape");
    const int corner = std::clamp(shape.radius, 0, std::min(shape.width, shape.height) / 2);
    const int midY = shape.height / 2;
    require(PtInRegion(region, shape.width / 2, midY) != FALSE, "shape center should be inside the region");
    for (int y = 0; y < shape.height; ++y) {
        const bool cornerRow = y < corner || y >= shape.height - corner;
        if (!cornerRow) {
            require(PtInRegion(region, 0, y) != FALSE && PtInRegion(region, shape.width - 1, y) != FALSE,
                "straight rows should span the full width");
            continue;
        }
        const int span = std::min(shape.width, corner + 2);
        for (int x = 0; x < span; ++x) {
            const int mirrored = shape.width - 1 - x;
            require((PtInRegion(region, x, y) != FALSE) == shape.contains(x, y),
                "left corner region pixels must match contains()");
            require((PtInRegion(region, mirrored, y) != FALSE) == shape.contains(mirrored, y),
                "right corner region pixels must match contains()");
        }
    }
    DeleteObject(region);
}

void checkRegionCache() {
    const auto runPass = [&] {
        for (const int w : {300, 301, 446, 447, 570, 571, 446, 300}) verifyRegion({w, 38, 19});
        for (const int w : {450, 451, 600, 601, 450}) verifyRegion({w, 57, 28});
        verifyRegion({406, 203, 26});
        verifyRegion({430, 362, 26});
        verifyRegion({508, 471, 26});
        verifyRegion({37, 38, 19});
        verifyRegion({38, 38, 19});
        verifyRegion({39, 38, 19});
        verifyRegion({38, 39, 20});
        verifyRegion({37, 39, 20});
        verifyRegion({200, 40, 0});
        verifyRegion({200, 40, -5});
        verifyRegion({1, 1, 5});
        verifyRegion({2, 2, 1});
        verifyRegion({3, 3, 2});
        verifyRegion({4, 4, 2});
        verifyRegion({200, 160, 75});
        verifyRegion({0, 10, 4});
        verifyRegion({10, 0, 4});
        verifyRegion({10, 20000, 4});
    };
    // Warm up Win32's bounded user-mode GDI region cache to steady state before counting handles.
    for (int i = 0; i < 4; ++i) runPass();
    GdiFlush();
    const auto gdiBefore = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 0; i < 4; ++i) runPass();
    GdiFlush();
    const auto gdiAfter = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    if (gdiAfter != gdiBefore)
        std::fprintf(stderr, "region GDI handles changed: before=%lu after=%lu\n", gdiBefore, gdiAfter);
    require(gdiAfter == gdiBefore, "region checks must not leak GDI handles");
}

float refSaturate(float v) { return std::clamp(v, 0.0f, 1.0f); }

struct RefColor { float r{}, g{}, b{}; };

RefColor refFrom(COLORREF c) {
    return {static_cast<float>(GetRValue(c)), static_cast<float>(GetGValue(c)), static_cast<float>(GetBValue(c))};
}

RefColor refBlend(RefColor a, RefColor b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

DWORD refPremul(RefColor color, float coverage, float alpha, float shadow) {
    const float realAlpha = refSaturate(coverage * alpha);
    const float underlay = refSaturate(shadow) * (1.0f - realAlpha);
    const auto channel = [&](float v) {
        return static_cast<DWORD>(std::clamp(v * realAlpha + 8.0f * underlay, 0.f, 255.f) + .5f);
    };
    const auto outputAlpha = static_cast<DWORD>(refSaturate(realAlpha + underlay) * 255.0f + .5f);
    return (outputAlpha << 24) | (channel(color.r) << 16) | (channel(color.g) << 8) | channel(color.b);
}

std::vector<DWORD> refContentPixels(const SurfaceShape& s, int fringe, const Material& m) {
    const auto tone = refFrom(m.tone), shade = refFrom(m.shade), rim = refFrom(m.rim), tint = refFrom(m.tint);
    const float body = bodyAlpha(m);
    const float shadowFalloff = static_cast<float>(std::max(1, fringe));
    const float shadowStrength = m.light ? .12f : .27f;
    std::vector<DWORD> out(static_cast<size_t>(s.width) * static_cast<size_t>(s.height));
    for (int cy = 0; cy < s.height; ++cy) {
        const float fy = static_cast<float>(cy + fringe) + .5f - static_cast<float>(fringe);
        const float v = refSaturate(fy / std::max(1, s.height));
        const auto base = refBlend(tone, shade, refSaturate(v * 1.4f));
        const float upper = (1 - v) * (1 - v);
        const float reflected = (m.frost ? .020f : .054f) * upper;
        const auto interior = refBlend(base, tint, reflected);
        for (int cx = 0; cx < s.width; ++cx) {
            const float fx = static_cast<float>(cx + fringe) + .5f - static_cast<float>(fringe);
            const float dist = s.distance(fx, fy);
            const float cover = refSaturate(.58f - dist);
            const float shadowDist = s.distance(fx, fy - fringe * .24f);
            const float fall = refSaturate(1 - std::max(0.0f, shadowDist) / shadowFalloff);
            const float shadow = fall * fall * fall * shadowStrength;
            DWORD px{};
            if (cover != 0 || shadow != 0) {
                const float edge = refSaturate(1.5f + dist) * (m.frost ? .27f : .43f) * (.34f + .66f * (1 - v));
                const auto value = refBlend(interior, rim, edge);
                px = refPremul(value, cover, std::min(1.0f, body + edge * .20f), shadow);
            }
            out[static_cast<size_t>(cy) * static_cast<size_t>(s.width) + static_cast<size_t>(cx)] = px;
        }
    }
    return out;
}

std::vector<DWORD> captureSurfacePixels(GlassSurface& surface, HWND content, int radius, int fringe,
    const Material& material, const std::vector<Plate>& plates = {}, SurfaceInput input = SurfaceInput::none) {
    std::vector<DWORD> pixels;
    surface.setOverlay([&](const OverlayPixels& view) {
        pixels.reserve(static_cast<size_t>(view.shape.width) * static_cast<size_t>(view.shape.height));
        for (int y = 0; y < view.shape.height; ++y) {
            const auto* row = view.pixels + static_cast<size_t>(y) * static_cast<size_t>(view.stride);
            pixels.insert(pixels.end(), row, row + view.shape.width);
        }
    });
    surface.setPlates(plates);
    require(surface.sync(content, radius, fringe, material, input), "glass sync failed");
    surface.setOverlay({});
    require(!pixels.empty(), "overlay callback did not capture pixels");
    return pixels;
}

HWND findInputWindow(const GlassSurface& surface) {
    struct Search { const GlassSurface* surface; HWND found{}; } search{&surface};
    EnumThreadWindows(GetCurrentThreadId(), [](HWND hwnd, LPARAM data) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(data);
        if (!s.surface->isInputWindow(hwnd)) return TRUE;
        s.found = hwnd;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

void checkGlassResizeBitIdentical() {
    constexpr wchar_t testClass[] = L"DesktopExtension.Test.SurfacePlateResize";
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = testClass;
    RegisterClassW(&cls);
    const HWND content = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        testClass, L"", WS_POPUP, -4000, -4000, 300, 38, nullptr, nullptr, cls.hInstance, nullptr);
    require(content != nullptr, "off-screen test window creation failed");
    ShowWindow(content, SW_SHOWNOACTIVATE);

    Material darkGlass{RGB(44, 52, 68), RGB(22, 26, 36), RGB(222, 227, 238), RGB(72, 128, 255), false, false, false, 94, 0.0f, false};
    Material lightFrost{day.raised, day.base, RGB(255, 255, 255), day.accent, true, true, false, 92, 0.0f, false};
    Material lightOverDark{day.raised, day.base, RGB(255, 255, 255), day.accent, true, false, false, 88, 0.0f, true};
    Material opaqueMat{RGB(30, 35, 45), RGB(20, 24, 30), RGB(200, 210, 225), RGB(80, 120, 220), false, false, true, 100, 1.0f, false};
    constexpr int h = 38, radius = 19, fringe = 11;
    const auto runPass = [&] {
        const std::vector<int> widths{300, 301, 446, 355, 42, 41, 43, 20, 570, 571, 300};
        for (const auto& mat : {darkGlass, lightFrost, lightOverDark, opaqueMat}) {
            GlassSurface reused;
            for (const int w : widths) {
                require(SetWindowPos(content, HWND_TOPMOST, -4000, -4000, w, h,
                    SWP_NOACTIVATE | SWP_NOOWNERZORDER) != FALSE, "resize content window failed");
                const auto got = captureSurfacePixels(reused, content, radius, fringe, mat);
                GlassSurface fresh;
                const auto freshPixels = captureSurfacePixels(fresh, content, radius, fringe, mat);
                const auto reference = refContentPixels({w, h, radius}, fringe, mat);
                require(got == reference, "cached rasterize must match independent reference bit-for-bit");
                require(got == freshPixels, "reused surface must match fresh surface bit-for-bit");
            }
        }

        // Plates composited after cached horizontal resizes must match a fresh surface.
        GlassSurface plated;
        for (const int w : {300, 446, 355, 570}) {
            require(SetWindowPos(content, HWND_TOPMOST, -4000, -4000, w, h,
                SWP_NOACTIVATE | SWP_NOOWNERZORDER) != FALSE, "resize plated window failed");
            const std::vector<Plate> plates{
                {{6, 4, w - 6, h - 4}, 12, RGB(255, 255, 255), 24},
                {{12, 8, 90, h - 8}, 8, RGB(70, 130, 255), 40}
            };
            const auto got = captureSurfacePixels(plated, content, radius, fringe, darkGlass, plates);
            GlassSurface fresh;
            const auto expected = captureSurfacePixels(fresh, content, radius, fringe, darkGlass, plates);
            require(got == expected, "plated resize must match fresh surface bit-for-bit");
        }

        // Verify input window bounds, clip region, and Z-order stay exact across both reordering and SWP_NOZORDER resizes.
        for (const auto mode : {SurfaceInput::aboveContent, SurfaceInput::behindContent}) {
            GlassSurface surface;
            for (const bool keepZOrder : {false, true}) {
                for (const int w : {300, 446, 355, 570, 300}) {
                    const UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | (keepZOrder ? SWP_NOZORDER : 0u);
                    require(SetWindowPos(content, HWND_TOPMOST, -4000, -4000, w, h, flags) != FALSE,
                        "resize input test window failed");
                    require(surface.sync(content, radius, fringe, darkGlass, mode), "sync with input failed");
                    const HWND input = findInputWindow(surface);
                    require(input != nullptr, "input window missing");
                    RECT contentRect{}, inputRect{}, clipBox{};
                    require(GetWindowRect(content, &contentRect) && GetWindowRect(input, &inputRect),
                        "window bounds unavailable");
                    require(EqualRect(&contentRect, &inputRect), "input bounds must match content bounds");
                    const HRGN clip = CreateRectRgn(0, 0, 0, 0);
                    require(clip && GetWindowRgn(input, clip) != ERROR && GetRgnBox(clip, &clipBox) != ERROR,
                        "input clip region missing");
                    require(clipBox.left == 0 && clipBox.top == 0 && clipBox.right == w && clipBox.bottom == h,
                        "input clip region bounds must match content size");
                    require(!PtInRegion(clip, 1, 1) && PtInRegion(clip, w / 2, h / 2),
                        "input clip region must mask rounded corners");
                    DeleteObject(clip);
                    const bool zOk = mode == SurfaceInput::aboveContent
                        ? (GetWindow(content, GW_HWNDPREV) == input &&
                           (GetWindowLongPtrW(input, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
                        : (GetWindow(content, GW_HWNDNEXT) == input);
                    require(zOk, "input window Z-order must remain exact across resizes");
                }
            }
        }
    };
    // Warm up Win32 layered-window and GDI caches to steady state before counting handles.
    runPass();
    GdiFlush();
    const auto gdiBefore = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    runPass();
    GdiFlush();
    const auto gdiAfter = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    if (gdiAfter != gdiBefore)
        std::fprintf(stderr, "glass resize GDI handles changed: before=%lu after=%lu\n", gdiBefore, gdiAfter);
    require(gdiAfter == gdiBefore, "glass resize checks must not leak GDI handles");
    DestroyWindow(content);
    UnregisterClassW(testClass, cls.hInstance);
}
}

void checkTooLargeSurface() {
    const HWND content = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"Static", L"",
        WS_POPUP, 0, 0, 400, 300, nullptr, nullptr, instance(), nullptr);
    require(content && SetLayeredWindowAttributes(content, 0, 1, LWA_ALPHA), "could not create the content");
    ShowWindow(content, SW_SHOWNOACTIVATE);
    const auto shown = [] {
        for (HWND layer = nullptr; (layer = FindWindowExW(nullptr, layer, L"DesktopExtension.Material", nullptr)) != nullptr;) {
            DWORD process{};
            GetWindowThreadProcessId(layer, &process);
            if (process == GetCurrentProcessId() && IsWindowVisible(layer)) return true;
        }
        return false;
    };
    const auto resize = [&](int width, int height) {
        SetWindowPos(content, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    };
    {
        GlassSurface surface;
        require(surface.sync(content, 12, 13, {}, SurfaceInput::none, 1) && shown(), "the material is shown");
        resize(3840, 2160);
        require(surface.sync(content, 12, 26, {}, SurfaceInput::none, 1) && shown(), "a 4K window gets its material");
        resize(7680, 4320);
        require(!surface.sync(content, 12, 26, {}, SurfaceInput::none, 1), "a size past the limit is refused");
        require(!shown(), "the material of the earlier size stays behind the window");
        resize(400, 300);
        require(surface.sync(content, 12, 13, {}, SurfaceInput::none, 1) && shown(), "the material comes back");
    }
    DestroyWindow(content);
}

int main() {
    checkCoverage();
    checkComposite();
    checkChanges();
    checkKeyedPaint();
    checkUnderlayBeforeDrawing();
    checkLightOverDark();
    checkRegionCache();
    checkGlassResizeBitIdentical();
    checkTooLargeSurface();
    std::puts("surface plates OK");
    return 0;
}
