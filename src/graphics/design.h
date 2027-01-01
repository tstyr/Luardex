#pragma once
#include "core/common.h"
#include "graphics/motion.h"
#include <functional>
#include <span>

namespace dx { enum class WeatherCondition; } // services/weather.h

namespace dx::ui {
inline constexpr int capsuleHeight=38;
inline constexpr int topInset=10;
inline constexpr int dockIcon=42;
inline constexpr int dockIconHover=52;
// Distances in DIP, in steps of four. What belongs together is closer than what does not: s inside a control,
// m between a label and its value, l inside a card, xxl between groups and at the edge of a window.
namespace space {inline constexpr int xs=4,s=8,m=12,l=16,xl=20,xxl=24,huge=32;}
// The least size of something to click, and the usual height of a button.
inline constexpr int hitTarget=28,controlHeight=28;
inline constexpr int panelRadius=26;
inline constexpr int cardRadius=14;     // Of a card that lies 12 inside a panel.
inline constexpr int groupRadius=12;    // Of a group of settings.
inline constexpr int rowRadius=10;      // Of a row, or a button about 32 high.
inline constexpr int controlRadius=8;
inline constexpr int dockRadius=22;
inline constexpr int widgetRadius=22;
// The edges of a panel below the bar: its title and texts begin here, and so do its symbols. A row may be wider
// by `rowInset` on both sides, for the plate under the pointer.
inline constexpr int panelInset=space::xl,rowInset=space::s;
// The corner of something that lies inside a rounded surface, at that distance from its edge: both curves
// then have the same centre and the gap between them stays even.
constexpr int innerRadius(int outer,int inset,int least=4) {return std::max(outer-inset,least);}
inline constexpr int dockPreviewInset=8, dockPreviewHeader=36, dockPreviewClose=20, dockPreviewEdge=3;
inline constexpr int widthDuration=motion::morph;
inline constexpr int fadeDuration=motion::change;
inline constexpr int dockDuration=200;
inline constexpr int dockDismissDuration=motion::hover;
inline constexpr int hoverDuration=motion::hover;
inline constexpr int dockReorderDuration=motion::morph;
inline constexpr double dockMakeWayMs=55; // Time constant of the buttons easing aside for a dragged app.
enum class Glyph {
    search, workspaces, music, chart, clock, bell, controls, wallpaper, cloud, grid, wifi, bluetooth, sound,
    brightness, chevron, back, play, pause, previous, next, close, check, palette, settings, shield, info,
    apps, folder, battery, keyboard, pin, trash, plus, heart, monitor, minus, power,
    droplet, ethernet, moon, chevronDown, chevronUp, bug, list, muted, headphones, lock, mouse, phone, gamepad,
    dock, widgets, store
};
struct Theme {
    COLORREF base,card,sidebar,text,quiet,line,accent,hover,raised,focus,track;
};
inline constexpr Theme night{RGB(32,34,40),RGB(43,46,53),RGB(25,27,32),RGB(241,243,246),
    RGB(160,166,176),RGB(59,63,71),RGB(181,230,211),RGB(56,61,71),RGB(48,51,59),RGB(171,223,207),RGB(75,81,93)};
inline constexpr Theme day{RGB(245,246,248),RGB(255,255,255),RGB(236,238,241),RGB(32,36,42),
    RGB(94,101,113),RGB(221,224,229),RGB(22,106,82),RGB(228,231,236),RGB(232,234,238),RGB(30,114,92),RGB(213,218,225)};
// One type ramp for the shell, in DIPs. Selection is shown by colour and surface, never by weight,
// so that a chosen item does not change width.
struct TypeStyle {int size,weight;};
namespace type {
inline constexpr TypeStyle caption{12,FW_NORMAL},body{14,FW_NORMAL},strong{14,FW_SEMIBOLD},headline{13,FW_SEMIBOLD},
    title{20,FW_SEMIBOLD},hero{26,FW_SEMIBOLD},numeral{40,FW_SEMIBOLD},mono{13,FW_MEDIUM};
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
// The font of an EDIT control for that face or pair, `size` pixels high. GDI draws the text there, and takes
// Japanese that the face lacks from a font of its own choice, which it may leave jagged. This font has the
// Japanese itself, so for a pair, or for a face without Japanese, Latin text in the control is drawn with it too.
HFONT createInputFont(const std::wstring& name,int size,int weight);
// Each name once: the preferred ones that are present first, then the rest in the user's sort order.
std::vector<std::wstring> orderFaces(std::vector<std::wstring> found,std::span<const wchar_t* const> preferred);
// Families a setting can name and installedFace() keeps, ordered by orderFaces(). Vertical (@) faces,
// symbol and icon fonts, and raster or vector fonts are left out; a pair is listed when both of its faces are.
// Enumerates on every call; empty if Windows cannot.
std::vector<std::wstring> installedFaces(std::span<const wchar_t* const> preferred);
COLORREF mix(COLORREF a,COLORREF b,double amount);
// How far apart two opaque colours are, from 1 to 21, as WCAG measures it. Text needs 4.5.
double contrast(COLORREF a,COLORREF b);
// The colour moved towards another one, no further than text in it needs to be read on `under`.
COLORREF readable(COLORREF color,COLORREF towards,COLORREF under,double least=4.5);
void fill(HDC dc,RECT area,COLORREF color);
void card(HDC dc,RECT area,int radius,COLORREF background,COLORREF stroke=CLR_INVALID);
// A card whose colour runs from the top to the bottom.
void shadedCard(HDC dc,RECT area,int radius,COLORREF top,COLORREF bottom);
// What the widgets are drawn with. None of these may be used within onePass().
// The face of a widget: a colour that runs from the top to the bottom, a stroke around it, and within that a line of
// light that fades out downwards. In a high-contrast scheme only the top colour and the stroke.
void widgetSurface(HDC dc,RECT area,int radius,COLORREF top,COLORREF bottom,COLORREF border,COLORREF highlight,bool highContrast);
// The colour at the bottom of such a face for the one at its top. It goes away from the text of the theme.
constexpr COLORREF widgetShade(COLORREF top,bool light) {
    const auto part=[&](int channel){return static_cast<BYTE>(channel*(light?246:218)/255);};
    return RGB(part(GetRValue(top)),part(GetGValue(top)),part(GetBValue(top)));
}
// A ring that is filled from the top on, clockwise. A negative fraction is not known: only the track,
// which CLR_INVALID leaves out.
void ringGauge(HDC dc,RECT area,double fraction,COLORREF track,COLORREF fill,float strokeWidth);
// The weather as a filled sign. spark is the colour of the sun, the drops and the lightning; without one all is in color.
void weatherGlyph(HDC dc,WeatherCondition condition,bool isNight,RECT area,COLORREF color,COLORREF spark=CLR_INVALID);
// A sky for the weather, and the inks that can be read all over it.
struct SkyColors {COLORREF top,bottom,text,quiet;};
SkyColors weatherSkyColors(WeatherCondition condition,bool isNight,bool light);
// A bar for the part between two fractions of the whole, at least as wide as it is high. The colours run over that part.
void tempRangeBar(HDC dc,RECT area,double lowFrac,double highFrac,COLORREF track,COLORREF cool,COLORREF warm);
// A line through values from 0 to 1, from the left edge to the right one, over a shade that fades out downwards. It never
// goes beyond the values between which it runs.
void areaSparkline(HDC dc,RECT area,std::span<const double> values,COLORREF line,float strokeWidth,bool shaded=true);
// The colour that can be read on everything between two others.
COLORREF readableOver(COLORREF color,COLORREF towards,COLORREF top,COLORREF bottom,double least=4.5);
// The part of a slider or a switch that the hand moves: a white disc that lies a little above what is under it.
void knob(HDC dc,RECT area,COLORREF under);
// The colour that fills what is turned on. The accent of a dark theme is pale, for text and signs; as a surface
// under a white knob the same hue is stronger. It keeps 3:1 with `under`.
COLORREF strong(COLORREF accent,COLORREF under);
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
