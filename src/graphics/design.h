#pragma once
#include "core/common.h"
#include "graphics/capsule_motion.h"
#include <functional>
#include <span>

namespace dx::ui {
inline constexpr int capsuleHeight=38;
inline constexpr int topInset=10;
inline constexpr int dockIcon=42;
inline constexpr int dockIconHover=52;
inline constexpr int panelRadius=26;
inline constexpr int cardRadius=14;
inline constexpr int dockPreviewInset=8, dockPreviewHeader=36, dockPreviewClose=20, dockPreviewEdge=3;
inline constexpr int widthDuration=220;
inline constexpr int fadeDuration=150;
inline constexpr int dockDuration=195;
inline constexpr int dockDismissDuration=115;
inline constexpr int hoverDuration=146;
inline constexpr int dockReorderDuration=220;
inline constexpr double dockMakeWayMs=55; // Time constant of the buttons easing aside for a dragged app.
enum class Glyph {
    search, workspaces, music, chart, clock, bell, controls, wallpaper, cloud, grid, wifi, bluetooth, sound,
    brightness, chevron, back, play, pause, previous, next, close, check, palette, settings, shield, info,
    apps, folder, battery, keyboard, pin, trash, plus, heart, monitor, minus, power,
    droplet, ethernet, moon, chevronDown, chevronUp, bug, list, muted, headphones, lock, mouse, phone, gamepad
};
struct Theme {
    COLORREF base,card,sidebar,text,quiet,line,accent,hover,raised,focus,track;
};
inline constexpr Theme night{RGB(32,34,40),RGB(43,46,53),RGB(25,27,32),RGB(241,243,246),
    RGB(160,166,176),RGB(59,63,71),RGB(181,230,211),RGB(56,61,71),RGB(48,51,59),RGB(171,223,207),RGB(75,81,93)};
inline constexpr Theme day{RGB(245,246,248),RGB(255,255,255),RGB(236,238,241),RGB(32,36,42),
    RGB(103,110,122),RGB(221,224,229),RGB(22,106,82),RGB(228,231,236),RGB(232,234,238),RGB(30,114,92),RGB(213,218,225)};
// One type ramp for the shell, in DIPs. Selection is shown by colour and surface, never by weight,
// so that a chosen item does not change width.
struct TypeStyle {int size,weight;};
namespace type {
inline constexpr TypeStyle caption{12,FW_NORMAL},body{14,FW_NORMAL},strong{14,FW_SEMIBOLD},
    title{20,FW_SEMIBOLD},hero{29,FW_SEMIBOLD},numeral{40,FW_SEMIBOLD},mono{13,FW_MEDIUM};
}
// One choice of face that draws Latin and Japanese text with different families. Settings store its name.
struct FacePair {const wchar_t *name,*latin,*japanese;};
inline constexpr FacePair robotoNoto{L"Roboto + Noto Sans JP",L"Roboto",L"Noto Sans JP"};
// The pair of that name when both of its faces are installed, otherwise null.
const FacePair* installedPair(std::wstring_view name);
// The face itself when Windows can draw it, otherwise Segoe UI; for a pair, its Latin face by the same rule.
// The stored setting is left alone.
std::wstring installedFace(const std::wstring& face);
// Draws and measures Japanese with the pair's face from now on, or with the default order for any other name.
void useJapaneseFace(std::wstring_view name);
// Each name once: the preferred ones that are present first, then the rest in the user's sort order.
std::vector<std::wstring> orderFaces(std::vector<std::wstring> found,std::span<const wchar_t* const> preferred);
// Families a setting can name and installedFace() keeps, ordered by orderFaces(). Vertical (@) faces,
// symbol and icon fonts, and raster or vector fonts are left out; a pair is listed when both of its faces are.
// Enumerates on every call; empty if Windows cannot.
std::vector<std::wstring> installedFaces(std::span<const wchar_t* const> preferred);
COLORREF mix(COLORREF a,COLORREF b,double amount);
void fill(HDC dc,RECT area,COLORREF color);
void card(HDC dc,RECT area,int radius,COLORREF background,COLORREF stroke=CLR_INVALID);
void icon(HDC dc,Glyph glyph,RECT area,COLORREF color);
// The left part, wide pixels, of a rounded surface that covers area to its edges, as a plate does.
void cardPart(HDC dc,RECT area,int radius,int wide,COLORREF color);
void bolt(HDC dc,RECT area,COLORREF color); // Filled, for a battery that charges.
// The strength of a signal: the dot and as many of the three arcs as bars tells in color, the others in rest.
void signal(HDC dc,RECT area,int bars,COLORREF color,COLORREF rest);
void label(HDC dc,std::wstring_view value,RECT area,HFONT font,COLORREF color,UINT flags);
// Draws the icon() and label() calls made by draw over one area in a single Direct2D pass. Binding, beginning
// and ending a pass cost far more than a short text, so a control repainted every second draws its parts together.
// draw may only call icon() and label(), on this DC and inside area: GDI output on the DC would be lost when the
// pass ends, and passes do not nest. It runs again if the render target has to be recreated.
void onePass(HDC dc,const RECT& area,const std::function<void()>& draw);
// While one exists, label() notes the text and its place here instead of drawing it.
struct LabelLog {
    struct Entry {std::wstring text;RECT area;};
    std::vector<Entry> entries;
    POINT origin{}; // Where the coordinates being drawn in start.
    LabelLog();
    ~LabelLog();
    LabelLog(const LabelLog&)=delete;
    LabelLog& operator=(const LabelLog&)=delete;
    static LabelLog* current();
};
// For drawing into a bitmap of its own that stands for a part of the window.
struct LabelOrigin {
    POINT previous{};
    explicit LabelOrigin(const RECT& part);
    ~LabelOrigin();
    LabelOrigin(const LabelOrigin&)=delete;
    LabelOrigin& operator=(const LabelOrigin&)=delete;
};
// Sizes as label() draws them. textSize wraps at wrapWidth, or measures one line when it is 0.
SIZE textSize(std::wstring_view value,HFONT font,int wrapWidth=0);
int textWidth(std::wstring_view value,HFONT font);
void progress(HDC dc,RECT area,int pct,const Theme& theme,bool knob);
void releaseResources();
}
