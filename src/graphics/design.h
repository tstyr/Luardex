#pragma once
#include "core/common.h"
#include "graphics/capsule_motion.h"

namespace dx::ui {
inline constexpr int capsuleHeight=38;
inline constexpr int topInset=10;
inline constexpr int dockIcon=42;
inline constexpr int dockIconHover=52;
inline constexpr int panelRadius=26;
inline constexpr int cardRadius=14;
inline constexpr int dockPreviewInset=8, dockPreviewHeader=36, dockPreviewClose=20;
inline constexpr int widthDuration=180;
inline constexpr int fadeDuration=150;
inline constexpr int dockDuration=195;
inline constexpr int dockDismissDuration=115;
inline constexpr int hoverDuration=146;
enum class Glyph {
    search, workspaces, music, chart, clock, bell, controls, wallpaper, cloud, grid, wifi, bluetooth, sound,
    brightness, chevron, back, play, pause, previous, next, close, check, palette, settings, shield, info,
    apps, folder, battery, keyboard, pin, trash, plus, heart, monitor, minus, power,
    droplet, ethernet, moon
};
struct Theme {
    COLORREF base,card,sidebar,text,quiet,line,accent,hover,raised,focus,track;
};
inline constexpr Theme night{RGB(32,34,40),RGB(43,46,53),RGB(25,27,32),RGB(241,243,246),
    RGB(160,166,176),RGB(59,63,71),RGB(181,230,211),RGB(56,61,71),RGB(48,51,59),RGB(171,223,207),RGB(75,81,93)};
inline constexpr Theme day{RGB(245,246,248),RGB(255,255,255),RGB(236,238,241),RGB(32,36,42),
    RGB(103,110,122),RGB(221,224,229),RGB(22,106,82),RGB(228,231,236),RGB(232,234,238),RGB(30,114,92),RGB(213,218,225)};
COLORREF mix(COLORREF a,COLORREF b,double amount);
void fill(HDC dc,RECT area,COLORREF color);
void card(HDC dc,RECT area,int radius,COLORREF background,COLORREF stroke=CLR_INVALID);
void icon(HDC dc,Glyph glyph,RECT area,COLORREF color);
void label(HDC dc,std::wstring_view value,RECT area,HFONT font,COLORREF color,UINT flags);
int textWidth(std::wstring_view value,HFONT font);
void progress(HDC dc,RECT area,int pct,const Theme& theme,bool knob);
void releaseResources();
}
