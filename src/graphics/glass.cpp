#include "graphics/glass.h"
#include "graphics/control_input.h"
#include "graphics/dib_canvas.h"
#include <array>
#include <commctrl.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <windowsx.h>

namespace dx::ui {
namespace {
constexpr wchar_t layerClass[] = L"DesktopExtension.Material";
constexpr wchar_t inputClass[] = L"DesktopExtension.MaterialInput";
constexpr wchar_t pressedButton[] = L"DesktopExtension.PressedButton";
constexpr wchar_t lastPressed[] = L"DesktopExtension.LastPressed";
constexpr wchar_t hoveredControl[] = L"DesktopExtension.HoveredControl";
constexpr int inputModeOffset = 0;
LRESULT CALLBACK frameProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, w, l);
}
const SurfaceObjectQuery* objectQuery{};

LRESULT CALLBACK inputProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    const auto content = reinterpret_cast<HWND>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    const bool aboveContent = GetWindowLongPtrW(hwnd, inputModeOffset) == static_cast<LONG_PTR>(SurfaceInput::aboveContent);
    const auto controlUnderPointer = [&] {
        POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ClientToScreen(hwnd, &point);
        return childAt(content, point);
    };
    if (msg == WM_GETOBJECT && content) {
        const SurfaceObjectQuery query{hwnd, w, l};
        const auto* outer = std::exchange(objectQuery, &query);
        const auto answer = SendMessageW(content, WM_SURFACE_OBJECT, 0, 0);
        objectQuery = outer;
        return answer;
    }
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_MOUSEMOVE && content) {
        if (!aboveContent) {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tracking);
            PostMessageW(content, WM_SURFACE_HOVER, reinterpret_cast<WPARAM>(controlUnderPointer()), 0);
        }else{
            const auto child=controlUnderPointer();
            const auto target=GetPropW(child,surfaceHoverControl)?child:nullptr;
            if(target!=GetPropW(hwnd,hoveredControl)){
                if(target){
                    SetPropW(hwnd,hoveredControl,target);
                    TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
                    TrackMouseEvent(&tracking);
                }else RemovePropW(hwnd,hoveredControl);
                PostMessageW(content,WM_SURFACE_HOVER,reinterpret_cast<WPARAM>(target),0);
            }
        }
        return 0;
    }
    if (msg == WM_MOUSELEAVE && content) {
        if(!aboveContent||RemovePropW(hwnd,hoveredControl))PostMessageW(content,WM_SURFACE_HOVER,0,0);
        return 0;
    }
    if ((msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) && content) {
        const auto target = controlUnderPointer();
        // A second quick press on the same control, as that control itself would count it.
        const bool repeated = msg == WM_LBUTTONDBLCLK && GetPropW(hwnd, lastPressed) == target;
        SetPropW(hwnd, lastPressed, target);
        wchar_t type[32]{};
        GetClassNameW(target, type, static_cast<int>(std::size(type)));
        const std::wstring_view controlType(type);
        if (controlType == TRACKBAR_CLASSW || controlType == WC_LISTBOXW) {
            // Color-keyed pixels route the press through this backing window.
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            MapWindowPoints(hwnd, target, &point, 1);
            SendMessageW(target, WM_LBUTTONDOWN, w, MAKELPARAM(point.x, point.y));
        } else if (controlType == L"Button") {
            // A button reports the second press of a double-click when it goes down and sends
            // nothing on its release. A bar click has always counted each release.
            if (repeated && !aboveContent)
                PostMessageW(GetParent(target), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(target), BN_DOUBLECLICKED), reinterpret_cast<LPARAM>(target));
            else if (SetPropW(hwnd, pressedButton, target)) SetCapture(hwnd);
        }
        return 0;
    }
    if (msg == WM_LBUTTONUP && content) {
        const auto pressed = reinterpret_cast<HWND>(RemovePropW(hwnd, pressedButton));
        if (GetCapture() == hwnd) ReleaseCapture();
        if (pressed && pressed == controlUnderPointer()) {
            const auto command = MAKEWPARAM(GetDlgCtrlID(pressed), BN_CLICKED);
            // A live item can be replaced as soon as input capture ends.
            if (GetPropW(pressed, immediateSurfaceClick))
                SendMessageW(GetParent(pressed), WM_COMMAND, command, reinterpret_cast<LPARAM>(pressed));
            else
                PostMessageW(GetParent(pressed), WM_COMMAND, command, reinterpret_cast<LPARAM>(pressed));
        }
        return 0;
    }
    if (msg == WM_MOUSEWHEEL && content && !aboveContent) {
        // The same applies to the wheel over a list row or a marked slider. Its position is in screen pixels.
        const auto target = childAt(content, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        wchar_t type[32]{};
        GetClassNameW(target, type, static_cast<int>(std::size(type)));
        if (std::wstring_view(type) == WC_LISTBOXW || GetPropW(target, surfaceWheelControl))
            SendMessageW(target, msg, w, l);
        else if (const auto holder = GetParent(target); holder != content && GetPropW(holder, surfaceWheelControl))
            SendMessageW(holder, msg, w, l); // A part inside a scrolled view moves the view.
        return 0;
    }
    if (msg == WM_CAPTURECHANGED || msg == WM_NCDESTROY) RemovePropW(hwnd, pressedButton);
    if(msg==WM_NCDESTROY){RemovePropW(hwnd,lastPressed);RemovePropW(hwnd,hoveredControl);}
    if (msg == WM_CONTEXTMENU) {
        // As with a real control, the content learns which child was clicked. The position is in screen pixels.
        if (content) {
            const auto target = childAt(content, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            PostMessageW(content, msg, reinterpret_cast<WPARAM>(target ? target : content), l);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}
float saturate(float value) { return std::clamp(value, 0.0f, 1.0f); }
struct LinearColor {
    float r{}, g{}, b{};
};
LinearColor fromColor(COLORREF c) {
    return {static_cast<float>(GetRValue(c)), static_cast<float>(GetGValue(c)), static_cast<float>(GetBValue(c))};
}
LinearColor blend(LinearColor a, LinearColor b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
DWORD premultiplied(LinearColor color, float coverage, float alpha, float shadow) {
    const auto realAlpha = saturate(coverage * alpha);
    const auto underlay = saturate(shadow) * (1.0f - realAlpha);
    const auto channel = [&](float v) { return static_cast<DWORD>(std::clamp(v * realAlpha + 8.0f * underlay, 0.f, 255.f) + .5f); };
    const auto outputAlpha = static_cast<DWORD>(saturate(realAlpha + underlay) * 255.0f + .5f);
    return (outputAlpha << 24) | (channel(color.r) << 16) | (channel(color.g) << 8) | channel(color.b);
}
// The material at one pixel, so that the whole surface, a repainted part of it and the colours behind
// the content all come from the same formula.
struct Shader {
    SurfaceShape shape;
    int fringe{};
    const Material& material;
    LinearColor tone, shade, rim, tint;
    float body{}, shadowFalloff{}, shadowStrength{};
    Shader(const SurfaceShape& s, int margin, const Material& m)
        : shape(s), fringe(margin), material(m), tone(fromColor(m.tone)), shade(fromColor(m.shade)),
          rim(fromColor(m.rim)), tint(fromColor(m.tint)) {
        body = bodyAlpha(m);
        shadowFalloff = static_cast<float>(std::max(1, fringe));
        shadowStrength = m.light ? .12f : .27f;
    }
    struct Row { float fy{}, v{}; LinearColor interior; };
    Row row(float fy) const {
        const float v = saturate(fy / std::max(1, shape.height));
        const auto base = blend(tone, shade, saturate(v * 1.4f));
        const float upper = (1 - v) * (1 - v);
        const float reflected = (material.frost ? .020f : .054f) * upper;
        return {fy, v, blend(base, tint, reflected)};
    }
    // The colour inside the outline, lighter towards the rim.
    LinearColor color(float dist, const Row& r, float& edge) const {
        edge = saturate(1.5f + dist) * (material.frost ? .27f : .43f) * (.34f + .66f * (1 - r.v));
        return blend(r.interior, rim, edge);
    }
    // Premultiplied value of the bitmap pixel x in the row, shadow included.
    DWORD pixel(int x, const Row& r) const {
        const auto fx = x + .5f - fringe;
        const auto dist = shape.distance(fx, r.fy);
        const auto cover = saturate(.58f - dist);
        const auto shadowDist = shape.distance(fx, r.fy - fringe * .24f);
        const auto fall = saturate(1 - std::max(0.0f, shadowDist) / shadowFalloff);
        const auto shadow = fall * fall * fall * shadowStrength;
        if (cover == 0 && shadow == 0) return DWORD{};
        float edge{};
        const auto value = color(dist, r, edge);
        return premultiplied(value, cover, std::min(1.0f, body + edge * .20f), shadow);
    }
};
// Calls use(x, value) for x in [from, to) along a row of a rounded shape spanning [left, right). Farther
// than margin from both sides every x has the same value, so that one is computed once.
template <class Value, class Use>
void alongRow(int from, int to, int left, int right, int margin, const Value& value, const Use& use) {
    const int inner = left + margin, outer = std::max(inner, right - margin);
    int x = from;
    for (; x < std::min(to, inner); ++x) use(x, value(x));
    if (x < std::min(to, outer)) {
        const auto same = value(inner);
        for (; x < std::min(to, outer); ++x) use(x, same);
    }
    for (; x < to; ++x) use(x, value(x));
}
struct SrwGuard {
    SRWLOCK& lock;
    explicit SrwGuard(SRWLOCK& l) noexcept : lock(l) { AcquireSRWLockExclusive(&lock); }
    ~SrwGuard() noexcept { ReleaseSRWLockExclusive(&lock); }
    SrwGuard(const SrwGuard&) = delete;
    SrwGuard& operator=(const SrwGuard&) = delete;
};
struct StripKey {
    int height{}, radius{}, fringe{};
    Material material{};
    bool operator==(const StripKey&) const = default;
};
struct StripCacheEntry {
    StripKey key{};
    int strip{};
    std::vector<DWORD> left, right, middle;
    std::uint64_t stamp{};
};
SRWLOCK stripCacheLock = SRWLOCK_INIT;
std::array<StripCacheEntry, 6> stripCache{};
std::uint64_t stripCacheClock{};
struct RegionCacheEntry {
    int r2{-1};
    std::vector<int> left;
    std::uint64_t stamp{};
};
SRWLOCK regionCacheLock = SRWLOCK_INIT;
std::array<RegionCacheEntry, 8> regionCache{};
std::uint64_t regionCacheClock{};
}
float bodyAlpha(const Material& m) {
    if (m.opaque) return 1.0f;
    const float compactAlpha = std::clamp(m.opacity / 100.f * (m.frost ? .978f : .88f), .66f, .986f);
    const float dense = .981f + m.opacity * .00016f;
    // Nothing blurs what is behind, so dark windows turn a thin light surface grey: secondary text fades
    // into it, and anti-aliased edges, drawn for the light colour, stand out as a pale outline.
    const float density = m.light && m.darkBehind ? std::max(m.density, .75f) : m.density;
    return std::lerp(compactAlpha, dense, density);
}
float Plate::coverage(int x, int y) const {
    const int w = width(area), h = height(area);
    if (x < area.left || y < area.top || x >= area.right || y >= area.bottom || w <= 0 || h <= 0) return 0;
    const float dist = SurfaceShape{w, h, radius}.distance(x - area.left + .5f, y - area.top + .5f);
    return saturate(.5f - dist) * alpha / 255.f;
}
COLORREF underPlates(COLORREF under, std::span<const Plate> plates, int x, int y) {
    float r = GetRValue(under), g = GetGValue(under), b = GetBValue(under);
    for (const auto& plate : plates) {
        const float share = plate.coverage(x, y);
        if (share <= 0) continue;
        r += (GetRValue(plate.color) - r) * share;
        g += (GetGValue(plate.color) - g) * share;
        b += (GetBValue(plate.color) - b) * share;
    }
    return RGB(static_cast<BYTE>(r + .5f), static_cast<BYTE>(g + .5f), static_cast<BYTE>(b + .5f));
}
RECT changedPlates(std::span<const Plate> before, std::span<const Plate> after) {
    // Most updates leave every plate in place or insert/remove one hover veil. Match both ends
    // before allocating a table, so those cases need one scan and no allocation.
    while (!before.empty() && !after.empty() && before.front() == after.front()) {
        before = before.subspan(1);
        after = after.subspan(1);
    }
    while (!before.empty() && !after.empty() && before.back() == after.back()) {
        before = before.first(before.size() - 1);
        after = after.first(after.size() - 1);
    }
    RECT changed{};
    if (before.empty() || after.empty() || (before.size() == 1 && after.size() == 1)) {
        for (const auto& plate : before) UnionRect(&changed, &changed, &plate.area);
        for (const auto& plate : after) UnionRect(&changed, &changed, &plate.area);
        return changed;
    }
    // Only plates outside the longest common subsequence can change a pixel. Equal plates may repeat (a
    // hover veil can match the card under it), so whether a plate is present somewhere does not tell.
    const size_t n = before.size(), m = after.size();
    std::vector<size_t> common((n + 1) * (m + 1));
    const auto at = [&](size_t i, size_t j) -> size_t& { return common[i * (m + 1) + j]; };
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;)
            at(i, j) = before[i] == after[j] ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));
    for (size_t i = 0, j = 0; i < n || j < m;) {
        if (i < n && j < m && before[i] == after[j]) { ++i; ++j; }
        else if (j == m || (i < n && at(i + 1, j) >= at(i, j + 1))) UnionRect(&changed, &changed, &before[i++].area);
        else UnionRect(&changed, &changed, &after[j++].area);
    }
    return changed;
}
void paintOverUnderlay(HDC target, const RECT& area, std::span<const DWORD> under, COLORREF key, bool keyed,
    const std::function<void(HDC, RECT)>& paint) {
    const int w = width(area), h = height(area);
    if (w <= 0 || h <= 0 || under.size() < static_cast<size_t>(w) * h) return;
    DibCanvas canvas(w, h, target);
    if (!canvas) return;
    const size_t count = static_cast<size_t>(w) * h;
    std::memcpy(canvas.pixels, under.data(), count * sizeof(DWORD));
    paint(canvas.dc, {0, 0, w, h});
    if (keyed) {
        GdiFlush();
        const DWORD through = (static_cast<DWORD>(GetRValue(key)) << 16) | (GetGValue(key) << 8) | GetBValue(key);
        for (size_t i = 0; i < count; ++i)
            if ((canvas.pixels[i] & 0xFFFFFF) == (under[i] & 0xFFFFFF)) canvas.pixels[i] = through;
    }
    BitBlt(target, area.left, area.top, w, h, canvas.dc, 0, 0, SRCCOPY);
}
float SurfaceShape::distance(float x, float y) const {
    const auto halfW = width * .5f, halfH = height * .5f;
    const auto r = std::clamp(static_cast<float>(radius), 0.0f, std::min(halfW, halfH));
    const auto a = std::abs(x - halfW) - (halfW - r);
    const auto b = std::abs(y - halfH) - (halfH - r);
    if (a <= 0 || b <= 0) return std::max(a, b) - r;
    return std::sqrt(a * a + b * b) - r;
}
const SurfaceObjectQuery* surfaceObjectQuery() { return objectQuery; }

bool SurfaceShape::contains(int x, int y) const {
    return x >= 0 && y >= 0 && x < width && y < height && distance(x + .5f, y + .5f) <= 0;
}
HRGN SurfaceShape::region() const {
    if (width <= 0 || height <= 0 || height > 16384) return nullptr;
    const int limit = std::min(width, height);
    const int r2 = radius <= 0 ? 0 : (radius >= limit ? limit : std::min(radius * 2, limit));
    const int corner = r2 / 2;
    if (corner == 0) return CreateRectRgn(0, 0, width, height);
    if (width > 4'000'000) {
        std::vector<RECT> rows;
        rows.reserve(static_cast<size_t>(corner) * 2 + 1);
        for (int y = 0; y < height; ++y) {
            int left = 0, right = width;
            if (y < corner || y >= height - corner) {
                int low = 0, high = corner;
                while (low < high) {
                    const int at = (low + high) / 2;
                    if (contains(at, y)) high = at; else low = at + 1;
                }
                left = low;
                right = width - left;
            }
            if (!rows.empty() && rows.back().left == left && rows.back().right == right) ++rows.back().bottom;
            else rows.push_back({left, y, right, y + 1});
        }
        const auto bytes = static_cast<DWORD>(rows.size() * sizeof(RECT));
        std::vector<DWORD> data((sizeof(RGNDATAHEADER) + bytes + sizeof(DWORD) - 1) / sizeof(DWORD));
        auto* region = reinterpret_cast<RGNDATA*>(data.data());
        region->rdh = {sizeof(RGNDATAHEADER), RDH_RECTANGLES, static_cast<DWORD>(rows.size()), bytes, {0, 0, width, height}};
        std::memcpy(region->Buffer, rows.data(), bytes);
        return ExtCreateRegion(nullptr, static_cast<DWORD>(sizeof(RGNDATAHEADER)) + bytes, region);
    }
    const size_t maxRects = static_cast<size_t>(corner) * 2 + 1;
    constexpr size_t stackRectLimit = 128;
    alignas(RGNDATAHEADER) std::byte stackBuf[sizeof(RGNDATAHEADER) + stackRectLimit * sizeof(RECT)];
    std::vector<DWORD> heapBuf;
    RGNDATA* region{};
    if (maxRects <= stackRectLimit) {
        region = reinterpret_cast<RGNDATA*>(stackBuf);
    } else {
        const size_t totalBytes = sizeof(RGNDATAHEADER) + maxRects * sizeof(RECT);
        heapBuf.resize((totalBytes + sizeof(DWORD) - 1) / sizeof(DWORD));
        region = reinterpret_cast<RGNDATA*>(heapBuf.data());
    }
    DWORD bytes{};
    {
        SrwGuard guard(regionCacheLock);
        RegionCacheEntry* entry{};
        for (auto& candidate : regionCache) {
            if (candidate.r2 == r2) { entry = &candidate; break; }
            if (!entry || candidate.stamp < entry->stamp) entry = &candidate;
        }
        if (entry->r2 != r2) {
            entry->r2 = r2;
            entry->left.resize(static_cast<size_t>(corner));
            const float r = r2 * 0.5f;
            for (int y = 0; y < corner; ++y) {
                const float b = r - (y + 0.5f);
                int low = 0, high = corner;
                while (low < high) {
                    const int at = (low + high) / 2;
                    const float a = r - (at + 0.5f);
                    if (std::sqrt(a * a + b * b) - r <= 0.0f) high = at; else low = at + 1;
                }
                entry->left[static_cast<size_t>(y)] = low;
            }
        }
        entry->stamp = ++regionCacheClock;
        const auto& offsets = entry->left;
        auto* rects = reinterpret_cast<RECT*>(region->Buffer);
        DWORD rectCount = 0;
        const auto pushRow = [&](int left, int right, int top, int bottom) {
            if (rectCount && rects[rectCount - 1].left == left && rects[rectCount - 1].right == right)
                rects[rectCount - 1].bottom = bottom;
            else
                rects[rectCount++] = {left, top, right, bottom};
        };
        for (int y = 0; y < corner; ++y) {
            const int left = offsets[static_cast<size_t>(y)];
            pushRow(left, width - left, y, y + 1);
        }
        if (corner < height - corner) pushRow(0, width, corner, height - corner);
        for (int y = height - corner; y < height; ++y) {
            const int left = offsets[static_cast<size_t>(height - 1 - y)];
            pushRow(left, width - left, y, y + 1);
        }
        bytes = rectCount * static_cast<DWORD>(sizeof(RECT));
        region->rdh = {sizeof(RGNDATAHEADER), RDH_RECTANGLES, rectCount, bytes, {0, 0, width, height}};
    }
    return ExtCreateRegion(nullptr, static_cast<DWORD>(sizeof(RGNDATAHEADER)) + bytes, region);
}
void clipSurface(HWND window, int w, int h, int radius, bool redraw) {
    if (auto region = SurfaceShape{w, h, radius}.region()) {
        if (!SetWindowRgn(window, region, redraw)) DeleteObject(region);
    }
}
GlassSurface::~GlassSurface() { reset(); }
bool GlassSurface::create() {
    if (window_) return true;
    WNDCLASSW windowClass{};
    windowClass.hInstance = instance(); windowClass.lpszClassName = layerClass; windowClass.lpfnWndProc = frameProc;
    if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        layerClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance(), nullptr);
    return window_ != nullptr;
}
void GlassSurface::releaseBitmap() {
    if (dc_ && previous_) SelectObject(dc_, previous_);
    if (bitmap_) DeleteObject(bitmap_);
    if (dc_) DeleteDC(dc_);
    dc_ = nullptr; bitmap_ = nullptr; previous_ = nullptr; pixels_ = nullptr;
    width_ = height_ = stride_ = capacityHeight_ = 0;
}
bool GlassSurface::allocate(int width, int height) {
    if (width <= 0 || height <= 0 || static_cast<unsigned long long>(width) * height > surfacePixelLimit) return false;
    if (pixels_ && width <= stride_ && height <= capacityHeight_) {
        width_ = width;
        height_ = height;
        return true;
    }
    const int reserveWidth=std::max(stride_,(width+63)/64*64);
    const int reserveHeight=std::max(capacityHeight_,(height+63)/64*64);
    releaseBitmap();
    const bool reserve=static_cast<unsigned long long>(reserveWidth)*reserveHeight<=surfacePixelLimit;
    stride_=reserve?reserveWidth:width;
    capacityHeight_=reserve?reserveHeight:height;
    dc_ = CreateCompatibleDC(nullptr);
    if (!dc_) return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = stride_; info.bmiHeader.biHeight = -capacityHeight_;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels_), nullptr, 0);
    if (!bitmap_ || !pixels_) { releaseBitmap(); return false; }
    previous_ = SelectObject(dc_, bitmap_);
    if (!previous_ || previous_ == HGDI_ERROR) { previous_ = nullptr; releaseBitmap(); return false; }
    width_ = width; height_ = height;
    return true;
}
void GlassSurface::rasterize(const SurfaceShape& s, int fringe, const Material& m) {
    const int strip = fringe + s.radius + 2;
    const bool cacheable = s.width > 0 && s.height > 0 && s.radius >= 0 && fringe >= 0 &&
        width_ == s.width + fringe * 2 && height_ == s.height + fringe * 2 &&
        s.width <= 16384 && s.height <= 16384 && fringe <= 512 && s.radius <= 8192 &&
        s.width >= 2 * s.radius + 4 &&
        static_cast<size_t>(height_) * static_cast<size_t>(strip) <= 262144;
    if (!cacheable) {
        const Shader shader(s, fringe, m);
        for (int y = 0; y < height_; ++y) {
            const auto at = shader.row(y + .5f - fringe);
            auto* row = pixels_ + static_cast<size_t>(y) * stride_;
            // Between the two corner strips the distance field only affects the top and bottom edges.
            const int span = std::min(width_ / 2, strip);
            for (int x = 0; x < span; ++x) row[x] = shader.pixel(x, at);
            std::fill(row + span, row + width_ - span, shader.pixel(width_ / 2, at));
            for (int x = width_ - span; x < width_; ++x) row[x] = shader.pixel(x, at);
        }
        return;
    }
    const StripKey key{s.height, s.radius, fringe, m};
    SrwGuard guard(stripCacheLock);
    StripCacheEntry* entry{};
    for (auto& candidate : stripCache) {
        if (candidate.stamp && candidate.key == key) { entry = &candidate; break; }
        if (!entry || candidate.stamp < entry->stamp) entry = &candidate;
    }
    if (!entry->stamp || !(entry->key == key)) {
        entry->key = key;
        entry->strip = strip;
        const size_t stripPixels = static_cast<size_t>(height_) * static_cast<size_t>(strip);
        entry->left.resize(stripPixels);
        entry->right.resize(stripPixels);
        entry->middle.resize(static_cast<size_t>(height_));
        const Shader shader(s, fringe, m);
        for (int y = 0; y < height_; ++y) {
            const auto at = shader.row(y + .5f - fringe);
            const size_t offset = static_cast<size_t>(y) * static_cast<size_t>(strip);
            auto* left = entry->left.data() + offset;
            auto* right = entry->right.data() + offset;
            for (int x = 0; x < strip; ++x) {
                const DWORD px = shader.pixel(x, at);
                left[x] = px;
                right[strip - 1 - x] = px;
            }
            entry->middle[static_cast<size_t>(y)] = shader.pixel(width_ / 2, at);
        }
    }
    entry->stamp = ++stripCacheClock;
    const size_t stripBytes = static_cast<size_t>(strip) * sizeof(DWORD);
    for (int y = 0; y < height_; ++y) {
        auto* row = pixels_ + static_cast<size_t>(y) * stride_;
        const size_t offset = static_cast<size_t>(y) * static_cast<size_t>(strip);
        std::memcpy(row, entry->left.data() + offset, stripBytes);
        std::fill(row + strip, row + width_ - strip, entry->middle[static_cast<size_t>(y)]);
        std::memcpy(row + width_ - strip, entry->right.data() + offset, stripBytes);
    }
}
// pixels is in bitmap coordinates.
void GlassSurface::repaintArea(RECT pixels) {
    const SurfaceShape shape{width_ - fringe_ * 2, height_ - fringe_ * 2, radius_};
    const Shader shader(shape, fringe_, material_);
    for (LONG y = pixels.top; y < pixels.bottom; ++y) {
        const auto at = shader.row(y + .5f - fringe_);
        auto* row = pixels_ + static_cast<size_t>(y) * stride_;
        // The same flat middle as rasterize(), often the entire width of a hovered row.
        alongRow(pixels.left, pixels.right, 0, width_, fringe_ + radius_ + 2,
            [&](int x) { return shader.pixel(x, at); }, [&](int x, DWORD value) { row[x] = value; });
    }
    composePlates(pixels);
}
void GlassSurface::composePlates(RECT pixels) {
    for (const auto& plate : plates_) {
        RECT area = plate.area;
        OffsetRect(&area, fringe_, fringe_);
        if (!IntersectRect(&area, &area, &pixels)) continue;
        const float red = GetRValue(plate.color), green = GetGValue(plate.color), blue = GetBValue(plate.color);
        for (LONG y = area.top; y < area.bottom; ++y) {
            auto* row = pixels_ + static_cast<size_t>(y) * stride_;
            for (LONG x = area.left; x < area.right; ++x) {
                const float share = plate.coverage(x - fringe_, y - fringe_);
                if (share <= 0) continue;
                // Premultiplied source over the premultiplied material.
                const DWORD under = row[x];
                const auto channel = [&](int shift, float value) {
                    const float below = static_cast<float>((under >> shift) & 0xFF);
                    return static_cast<DWORD>(std::clamp(value * share + below * (1 - share), 0.f, 255.f) + .5f);
                };
                row[x] = (channel(24, 255.f) << 24) | (channel(16, red) << 16) | (channel(8, green) << 8) | channel(0, blue);
            }
        }
    }
}
void GlassSurface::setPlates(std::vector<Plate> plates) {
    const RECT changed = changedPlates(plates_, plates);
    if (IsRectEmpty(&changed)) return;
    plates_ = std::move(plates);
    UnionRect(&plateDirty_, &plateDirty_, &changed);
}
void GlassSurface::setOverlay(std::function<void(const OverlayPixels&)> paint) { overlay_ = std::move(paint); }
void GlassSurface::copyUnder(bool restore) {
    const int w = width_ - fringe_ * 2, h = height_ - fringe_ * 2;
    under_.resize(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        auto* row = pixels_ + static_cast<size_t>(y + fringe_) * stride_ + fringe_;
        auto* kept = under_.data() + static_cast<size_t>(y) * w;
        std::memcpy(restore ? row : kept, restore ? kept : row, w * sizeof(DWORD));
    }
}
void GlassSurface::paintOverlay() {
    GdiFlush();
    overlay_({pixels_ + static_cast<size_t>(fringe_) * stride_ + fringe_, stride_,
        {width_ - fringe_ * 2, height_ - fringe_ * 2, radius_}});
}
bool GlassSurface::refreshOverlay() {
    if (!window_ || !pixels_ || radius_ < 0 || !overlay_ || under_.empty()) return false;
    copyUnder(true);
    paintOverlay();
    return updateDirty({fringe_, fringe_, width_ - fringe_, height_ - fringe_});
}
bool GlassSurface::underlay(const RECT& area, std::span<DWORD> out) const {
    const int w = width(area), h = height(area);
    if (!pixels_ || radius_ < 0 || w <= 0 || h <= 0 || out.size() < static_cast<size_t>(w) * h) return false;
    const SurfaceShape shape{width_ - fringe_ * 2, height_ - fringe_ * 2, radius_};
    const Shader shader(shape, fringe_, material_);
    std::vector<const Plate*> crossing;
    for (const auto& plate : plates_) {
        RECT shared{};
        if (IntersectRect(&shared, &plate.area, &area)) crossing.push_back(&plate);
    }
    // Every child of a keyed window asks for its underlay whenever it paints, so this works by the row.
    // The result is what underPlates gives for each pixel over the rounded material colour.
    const auto byte = [](float value) { return static_cast<BYTE>(value + .5f); };
    std::vector<LinearColor> row(static_cast<size_t>(w));
    for (int y = 0; y < h; ++y) {
        const int top = area.top + y;
        const auto at = shader.row(top + .5f);
        alongRow(area.left, area.right, 0, shape.width, radius_ + 2,
            [&](int x) {
                float edge{};
                const auto value = shader.color(shape.distance(x + .5f, at.fy), at, edge);
                return LinearColor{static_cast<float>(byte(value.r)), static_cast<float>(byte(value.g)),
                    static_cast<float>(byte(value.b))};
            },
            [&](int x, const LinearColor& value) { row[x - area.left] = value; });
        for (const auto* plate : crossing) {
            if (top < plate->area.top || top >= plate->area.bottom) continue;
            const auto color = fromColor(plate->color);
            alongRow(std::max(area.left, plate->area.left), std::min(area.right, plate->area.right),
                plate->area.left, plate->area.right, plate->radius + 2,
                [&](int x) { return plate->coverage(x, top); },
                [&](int x, float share) {
                    if (share > 0) row[x - area.left] = blend(row[x - area.left], color, share);
                });
        }
        for (int x = 0; x < w; ++x)
            out[static_cast<size_t>(y) * w + x] =
                (static_cast<DWORD>(byte(row[x].r)) << 16) | (byte(row[x].g) << 8) | byte(row[x].b);
    }
    return true;
}
bool GlassSurface::sync(HWND content, int radius, int fringe, const Material& material, SurfaceInput input, BYTE opacity) {
    RECT contentRect{};
    if (!content || !IsWindowVisible(content) || !GetWindowRect(content, &contentRect)) { hide(); return false; }
    if (!create()) return false;
    const int w = width(contentRect) + fringe * 2, h = height(contentRect) + fringe * 2;
    bool newInput = false;
    if (input != SurfaceInput::none && !input_) {
        WNDCLASSW inputWindow{};
        inputWindow.hInstance = instance(); inputWindow.lpszClassName = inputClass; inputWindow.lpfnWndProc = inputProc;
        inputWindow.style = CS_DBLCLKS;
        inputWindow.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        inputWindow.cbWndExtra = sizeof(LONG_PTR);
        if (RegisterClassW(&inputWindow) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            input_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                inputClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance(), nullptr);
            if (input_) {
                SetWindowLongPtrW(input_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(content));
                SetWindowLongPtrW(input_, inputModeOffset, static_cast<LONG_PTR>(input));
                newInput = SetLayeredWindowAttributes(input_, 0, 1, LWA_ALPHA) != FALSE;
                if (!newInput) {
                    DestroyWindow(input_);
                    input_ = nullptr;
                }
            }
        }
    }
    const bool inputAboveContent = input == SurfaceInput::aboveContent;
    if (inputAboveContent && !input_) return false;
    const int contentW = width(contentRect), contentH = height(contentRect);
    const bool shapeChanged = !pixels_ || width_ - fringe_ * 2 != contentW || height_ - fringe_ * 2 != contentH || radius_ != radius;
    const bool repaint = !pixels_ || width_ != w || height_ != h || radius_ != radius || fringe_ != fringe || !(material_ == material);
    const bool overlayChanged = overlay_ ? under_.empty() : !under_.empty();
    RECT partial{};
    if (repaint) {
        // The picture of the earlier size must not stay behind a window that has another one now.
        if (!allocate(w, h)) { hide(); return false; }
        under_.clear();
        rasterize({contentW, contentH, radius}, fringe, material);
        material_ = material; radius_ = radius; fringe_ = fringe;
        composePlates({0, 0, w, h});
    } else if (!IsRectEmpty(&plateDirty_) || overlayChanged) {
        if (!under_.empty()) copyUnder(true);
        // Only the rows and columns under changed plates are drawn again.
        partial = plateDirty_;
        OffsetRect(&partial, fringe_, fringe_);
        const RECT bitmap{0, 0, width_, height_};
        if (IntersectRect(&partial, &partial, &bitmap)) repaintArea(partial);
        if (overlay_ || overlayChanged) partial = {fringe_, fringe_, width_ - fringe_, height_ - fringe_};
    }
    plateDirty_ = {};
    if (!overlay_) std::vector<DWORD>().swap(under_);
    else if (repaint || !IsRectEmpty(&partial)) { copyUnder(false); paintOverlay(); }
    const bool updatedLayer = repaint || opacity != opacity_;
    if (updatedLayer) {
        if (!updateLayer(contentRect, opacity)) { radius_ = -1; hide(); return false; }
    } else if (!IsRectEmpty(&partial) && !updateDirty(partial)) { radius_ = -1; hide(); return false; }
    if (input_) {
        const bool showInput = opacity == 255;
        const bool inputVisible = IsWindowVisible(input_) != FALSE;
        RECT inputRect{};
        const bool sameRect = GetWindowRect(input_, &inputRect) && EqualRect(&inputRect, &contentRect);
        const bool inputZOrderOk = inputAboveContent
            ? (GetWindow(content, GW_HWNDPREV) == input_ && (GetWindowLongPtrW(input_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
            : (GetWindow(content, GW_HWNDNEXT) == input_);
        if (!sameRect || !inputZOrderOk || showInput != inputVisible) {
            UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOCOPYBITS;
            if (sameRect) flags |= SWP_NOMOVE | SWP_NOSIZE;
            if (inputZOrderOk) flags |= SWP_NOZORDER;
            if (showInput && !inputVisible) flags |= SWP_SHOWWINDOW;
            else if (!showInput && inputVisible) flags |= SWP_HIDEWINDOW;
            if (!SetWindowPos(input_, inputAboveContent ? HWND_TOPMOST : content,
                contentRect.left, contentRect.top, contentW, contentH, flags)) return false;
        }
        if (shapeChanged || newInput) clipSurface(input_, contentW, contentH, radius, newInput || sameRect);
    }
    const HWND windowAnchor = input_ && !inputAboveContent ? input_ : content;
    const bool windowVisible = IsWindowVisible(window_) != FALSE;
    const bool windowZOrderOk = GetWindow(windowAnchor, GW_HWNDNEXT) == window_;
    RECT windowRect{};
    const RECT targetWindowRect{contentRect.left - fringe, contentRect.top - fringe,
        contentRect.left - fringe + w, contentRect.top - fringe + h};
    const bool windowPosOk = updatedLayer || (GetWindowRect(window_, &windowRect) && EqualRect(&windowRect, &targetWindowRect));
    if (!windowPosOk || !windowZOrderOk || !windowVisible) {
        UINT flags = SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
        if (windowPosOk) flags |= SWP_NOMOVE;
        if (windowZOrderOk) flags |= SWP_NOZORDER;
        if (!windowVisible) flags |= SWP_SHOWWINDOW;
        SetWindowPos(window_, windowAnchor, targetWindowRect.left, targetWindowRect.top, w, h, flags);
    }
    return true;
}
bool GlassSurface::updateLayer(RECT content, BYTE opacity) {
    POINT screen{content.left-fringe_,content.top-fringe_},source{};
    SIZE extent{width_,height_};
    BLENDFUNCTION blend{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
    if(!UpdateLayeredWindow(window_,nullptr,&screen,&extent,dc_,&source,0,&blend,ULW_ALPHA))return false;
    opacity_=opacity;
    return true;
}
bool GlassSurface::updateDirty(const RECT& pixels) {
    POINT source{};
    SIZE extent{width_,height_};
    BLENDFUNCTION blend{AC_SRC_OVER,0,opacity_,AC_SRC_ALPHA};
    UPDATELAYEREDWINDOWINFO info{sizeof(info)};
    info.hdcSrc=dc_; info.pptSrc=&source; info.psize=&extent; info.pblend=&blend;
    info.dwFlags=ULW_ALPHA; info.prcDirty=&pixels;
    return UpdateLayeredWindowIndirect(window_,&info)!=FALSE;
}
bool GlassSurface::present(RECT content, BYTE opacity) {
    if(!window_||!pixels_)return false;
    if(opacity!=opacity_){
        if(!updateLayer(content,opacity))return false;
    }else SetWindowPos(window_,nullptr,content.left-fringe_,content.top-fringe_,0,0,
        SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
    if(input_&&opacity==255){
        const bool visible=IsWindowVisible(input_)!=FALSE;
        SetWindowPos(input_,nullptr,content.left,content.top,0,0,
            SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|(visible?0u:SWP_SHOWWINDOW));
    }else if(input_&&IsWindowVisible(input_))ShowWindow(input_,SW_HIDE);
    return true;
}
HWND GlassSurface::pressedControl() const {
    return input_?reinterpret_cast<HWND>(GetPropW(input_,pressedButton)):nullptr;
}
void GlassSurface::hide() {
    if (window_ && IsWindowVisible(window_)) ShowWindow(window_, SW_HIDE);
    if (input_ && IsWindowVisible(input_)) ShowWindow(input_, SW_HIDE);
}
void GlassSurface::reset() {
    if (input_) DestroyWindow(input_);
    if (window_) DestroyWindow(window_);
    window_ = input_ = nullptr;
    under_.clear();
    releaseBitmap();
}
}
