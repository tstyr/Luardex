#pragma once
#include "core/common.h"
#include <functional>
#include <span>

namespace dx::ui {

// This ink is removed by the native content window. It is never a material color.
inline constexpr COLORREF clearInk = RGB(17, 29, 25);
// The largest picture kept for one surface, in pixels: a 3840x2160 window and the shadow around it, about 40 MB.
inline constexpr unsigned long long surfacePixelLimit = 10'000'000;
inline constexpr wchar_t immediateSurfaceClick[] = L"DesktopExtension.ImmediateSurfaceClick";
inline constexpr wchar_t surfaceHoverControl[] = L"DesktopExtension.SurfaceHoverControl";
inline constexpr UINT WM_SURFACE_HOVER = WM_APP + 31;
// Sent to the content when its input window is asked for an accessible object. The message carries no pointer, as any
// process can send it: the content reads the question from surfaceObjectQuery(), which is null outside of one.
inline constexpr UINT WM_SURFACE_OBJECT = WM_APP + 48;
struct SurfaceObjectQuery { HWND input; WPARAM w; LPARAM l; };
const SurfaceObjectQuery* surfaceObjectQuery();
// A slider that takes the wheel over its keyed pixels, which reaches the input window behind it.
inline constexpr wchar_t surfaceWheelControl[] = L"DesktopExtension.SurfaceWheelControl";
struct Material {
    COLORREF tone{}, shade{}, rim{}, tint{};
    bool light{}, frost{}, opaque{};
    int opacity{97};
    float density{};
    bool darkBehind{}; // What shows through is usually dark, as when Windows apps use the dark mode.
    bool operator==(const Material&) const = default;
};
// Share of the material's own colour inside the outline; the rest is what lies behind it.
float bodyAlpha(const Material& material);
struct SurfaceShape {
    int width{}, height{}, radius{};
    float distance(float x, float y) const;
    bool contains(int x, int y) const;
    HRGN region() const;
};
// A translucent rounded shape composited into the material layer, in content coordinates. Groups,
// cards, hover and selection are drawn this way, so that they stay translucent behind a keyed window.
struct Plate {
    RECT area{};
    int radius{};
    COLORREF color{};
    BYTE alpha{255};
    bool operator==(const Plate& other) const {
        return EqualRect(&area,&other.area)&&radius==other.radius&&color==other.color&&alpha==other.alpha;
    }
    // Share of the content pixel (x,y) that the plate covers, scaled by its alpha.
    float coverage(int x,int y) const;
};
// The colour behind the content pixel (x,y): under, with the plates over it in order.
COLORREF underPlates(COLORREF under,std::span<const Plate> plates,int x,int y);
// The smallest rectangle holding everything that looks different between the two lists.
RECT changedPlates(std::span<const Plate> before,std::span<const Plate> after);
// Draws a child of a keyed window over the colours that show behind it (row by row, 0x00RRGGBB), so
// that anti-aliased edges blend with them. Pixels the callback left alone become the key again when
// keyed, and the material shows through. paint receives a DC whose origin is the area's top left.
void paintOverUnderlay(HDC target,const RECT& area,std::span<const DWORD> under,COLORREF key,bool keyed,
    const std::function<void(HDC,RECT)>& paint);
// The content area of the material layer, premultiplied, for something drawn over the material and its plates.
struct OverlayPixels {
    DWORD* pixels{};
    int stride{};
    SurfaceShape shape;
};
enum class SurfaceInput { none, behindContent, aboveContent };
class GlassSurface {
public:
    GlassSurface() = default;
    GlassSurface(const GlassSurface&) = delete;
    GlassSurface& operator=(const GlassSurface&) = delete;
    ~GlassSurface();
    bool isInputWindow(HWND window) const { return window && window == input_; }
    HWND pressedControl() const;
    bool sync(HWND content, int radius, int fringe, const Material& material, SurfaceInput input = SurfaceInput::none, BYTE opacity = 255);
    bool present(RECT content, BYTE opacity);
    void hide();
    void reset();
    // Shapes drawn over the material. The next sync() shows them, repainting only what changed.
    void setPlates(std::vector<Plate> plates);
    std::span<const Plate> plates() const { return plates_; }
    // Draws over the plates and under the content; empty removes it with the next sync(). underlay() leaves it out.
    void setOverlay(std::function<void(const OverlayPixels&)> paint);
    // Draws the overlay again over an unchanged material, for its next frame. False until sync() has shown it.
    bool refreshOverlay();
    // The colours behind the content pixels of area, ignoring the material's translucency. False until
    // the material has been drawn.
    bool underlay(const RECT& area, std::span<DWORD> out) const;
private:
    bool create();
    bool allocate(int width, int height);
    void rasterize(const SurfaceShape& shape, int fringe, const Material& material);
    void repaintArea(RECT pixels);
    void composePlates(RECT pixels);
    void copyUnder(bool restore);
    void paintOverlay();
    bool updateLayer(RECT content, BYTE opacity);
    bool updateDirty(const RECT& pixels);
    void releaseBitmap();
    HWND window_{};
    HWND input_{};
    HDC dc_{};
    HBITMAP bitmap_{};
    HGDIOBJ previous_{};
    DWORD* pixels_{};
    int width_{}, height_{}, stride_{}, capacityHeight_{}, radius_{}, fringe_{};
    BYTE opacity_{255};
    Material material_{};
    std::vector<Plate> plates_;
    std::function<void(const OverlayPixels&)> overlay_;
    std::vector<DWORD> under_; // The content area without the overlay; empty while none is shown.
    RECT plateDirty_{}; // Content coordinates; empty when the bitmap already shows plates_.
};
void clipSurface(HWND window, int width, int height, int radius, bool redraw = true);
}
