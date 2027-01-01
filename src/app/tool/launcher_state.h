#pragma once
// What the launcher keeps between two messages: the list in its window, and the pages that cover the screen.
#include "app/tool/launcher_backdrop.h"
#include "app/tool/launcher_icons.h"
#include "app/tool/launcher_layout.h"
#include "app/tool/launcher_pages.h"
#include "core/common.h"
#include "graphics/crossfade.h"
#include "graphics/motion.h"
#include "graphics/motion_stage.h"
#include "services/app_catalog.h"
#include "services/launcher_usage.h"
#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dx {
struct GridFolder {
    AppItem item;
    int parentOffset{};
    std::wstring parentQuery;
};
// The sections of the list; empty without headings. kind is set where a heading of launcher::SectionKind
// starts, letter where a group of the list of all apps does.
struct GridSection {
    size_t first{},count{};
    int kind{-1};
    std::wstring letter;
};
// Tiles cut off by the edge of the list show another strip in every frame. While it moves they are drawn
// once and copied from there.
struct GridPicture {
    HBITMAP bitmap{};
    UINT state{};
    double level{};
    GridPicture()=default;
    GridPicture(const GridPicture&)=delete;
    GridPicture& operator=(const GridPicture&)=delete;
    ~GridPicture(){if(bitmap)DeleteObject(bitmap);}
};
// Hover and press levels, and the focus of the search field, for the controls that are away from rest.
struct ControlFade {
    double level{}, target{};
    std::chrono::steady_clock::time_point last;
};
// A press that may become a drag of the pages. from is the tile under it, or nothing on empty ground.
// inert: on a card, where letting go closes nothing.
struct ScreenPress { bool held{},dragging{},inert{}; HWND from{}; POINT start{},last{}; DWORD lastTime{}; double speed{},origin{}; };
struct ScreenPicture { RECT area{}; ui::MotionStage::Paint paint; };
// The icon and the name of a tile as a picture with transparency, by the target of its item. Kept only
// while the launcher covers the screen, and for no more than the pages around the one on screen.
// used: when it was last asked for, by screenTileUse.
// face: what a folder was painted with, which follows the picture behind the launcher.
struct ScreenTile { HBITMAP bitmap{}; DWORD* pixels{}; AppItem item; unsigned long long used{}; COLORREF face{CLR_INVALID}; };
// What the pictures were painted for. They are all painted anew when any of it changes.
struct ScreenTileStamp {
    int width{},height{},icon{};
    COLORREF text{},card{},accent{},quiet{};
    HFONT font{};
    bool operator==(const ScreenTileStamp&) const=default;
};

// grid: the list or the pages and their tiles, in either look. screen: only what covers the screen. backdrop: the
// picture behind that.
struct LauncherUi {
    RECT browserBounds{}; // Where the launcher stands again after a search.
    std::vector<AppItem> visibleGrid;
    bool moved{}; // The display changed under an open launcher: the next tick places it once more.
    HWND gridViewport{},gridScroll{},gridTooltip{};
    int gridThumbGrab{-1}; // Where the pointer holds the scroll thumb, while it is dragged.
    bool gridScrollHover{};
    std::vector<HWND> gridButtons;
    std::vector<AppItem> gridMatches; // The items of the list, without those of folded sections.
    std::vector<GridSection> gridSections;
    std::array<HWND,launcher::sectionKinds> gridHeadings{};
    // How often and when apps were opened from the launcher. Nothing is read or written in safe mode.
    std::vector<LauncherUse> uses;
    bool usesRead{};
    LauncherUsageFile usesFile{}; // What the last reading made of the file.
    std::vector<GridFolder> gridFolders;
    std::unordered_map<std::wstring,std::vector<std::wstring>> gridFolderIcons;
    launcher::Layout gridLayout;
    launcher::Filter gridFilter{};
    launcher::Order gridOrder{};
    size_t gridFirst{};
    int gridOffset{},gridScrollTarget{},gridWheelRemainder{};
    // Runs with the frame clock of App::animate().
    launcher::ScrollMotion gridScrollMotion;
    std::chrono::steady_clock::time_point gridScrollFrame;
    std::unordered_map<HWND,GridPicture> gridPictures;
    std::unordered_map<HWND,ControlFade> fades;
    // The old content of the list fades out over the new one, in a window that lets the mouse through.
    ui::Crossfade gridFade;
    std::optional<std::chrono::steady_clock::time_point> gridFadeStarted; // Empty until its first frame.
    int gridFadeOffset{};
    // The scroll bar shows while it is used and then fades away.
    double gridBarLevel{},gridBarTarget{};
    std::chrono::steady_clock::time_point gridBarFrame;
    bool gridBarStays{}; // Windows or high contrast asks for scroll bars that do not hide.
    bool gridBindingsDirty{}, gridMenuOpen{};
    // The launcher fades with the frame clock of App::animate(); nothing here means that it is at rest.
    std::optional<ui::motion::Clock> started;
    double alpha{1.0},alphaFrom{1.0};
    std::wstring gridTooltipText;
    // The launcher that covers the screen (Config::launcherStyle 0): pages of tiles on a blurred picture of the
    // wallpaper. gridOffset is the number of the page there, and gridFirst the first item on it.
    bool full{}; // Decided when the launcher opens; a change of the setting applies from the next time.
    launcher::Pages gridPages; // Of the root, or of the folder that is open.
    launcher::Folder screenFolder;
    launcher::Dots screenDots;
    RECT screenContent{};        // What the bar and the Dock left free when it was laid out, in the window.
    size_t screenKeep{SIZE_MAX}; // The item whose page is shown again after a new layout.
    std::vector<HWND> gridDots;
    launcher::WheelPager gridWheel;
    ScreenPress screenPress;
    // A press that met pictures on their way was dropped. The next press on a tile then comes as the second of
    // a double click, and the button going up after a dropped press of the right button opens no menu.
    bool screenPressDropped{},screenMenuDropped{};
    // The picture behind it. The large one lives only while the launcher is open.
    launcher::Backdrop backdropLoader;
    launcher::Backdrop::Picture backdropPicture;
    HDC backdropDc{};
    HGDIOBJ backdropOld{};
    unsigned backdropAsked{};
    launcher::BackdropTone backdropTone{};
    std::chrono::steady_clock::time_point backdropAskedAt;
    launcher::BackdropPatience backdropPatience;
    ui::Crossfade backdropFade; // A picture that comes after the launcher is shown lets the plain look through.
    std::optional<std::chrono::steady_clock::time_point> backdropFadeStarted;
    // Movement there: pictures on a stage above the window, which has its final look underneath and shows
    // nothing of what the pictures stand for until they are at rest.
    ui::MotionStage screenStage;
    struct PageSlide {
        launcher::PageStrip strip;
        std::vector<std::pair<int,int>> layers; // A page and the number of its picture.
        ui::motion::Clock clock;
        bool active{};
    } pageSlide;
    bool gridBlank{}; // The tiles show nothing: pictures of the pages move above them.
    struct ScreenSwap {
        // The launcher that opens has a picture for every row of its page, the one that closes a single one.
        // lift: how far below its place it is; shown: how much of it can be seen. from: where it turned round.
        struct Row { int layer; RECT area; double lift{},shown{},liftFrom{},shownFrom{}; };
        std::vector<Row> rows;
        int lift{}; // How far below its place the content starts, or ends when it leaves.
        bool leaving{},turned{},whole{}; // turned: it comes back from where it was. whole: one picture.
        bool prepared{},active{};
        int out{-1},in{-1};
        RECT outArea{},inArea{};
        double outScale{1},inScale{1};
        POINT focus{};
        int duration{1};
        ui::motion::Clock clock;
    } screenSwap;
    bool screenVeil{}; // Nothing between the field and the dots is shown: pictures of it change places.
    unsigned long long screenTileUse{};
    size_t screenTileReach{}; // The most tiles a page has had since the pictures were last thrown away.
    ScreenTileStamp screenTileStamp;
    std::unordered_map<std::wstring,ScreenTile> screenTiles;
    launcher::HeldIcons heldIcons;
    // Icons above the size that is kept (DockImages::keptSide), loaded for the tiles that are drawn larger.
    launcher::SharpIcons sharpIcons;
    std::unordered_set<std::wstring> sharpAsked;
    // The icons of the launcher that covers the screen, at the size of its tiles. When it has been closed for a
    // while, they are packed, and the icons that the app keeps at 128 pixels are let go.
    launcher::IconShelf shelf;
    struct ShelfRest {
        std::vector<launcher::IconShelf::Want> first; // What the first page showed last.
        int side{};                                   // The size of its icons and the room for them.
        size_t budget{};
    } shelfRest;
    // Until the launcher has all that it shows first, also where it has not been opened yet.
    launcher::IconsAhead ahead;
    bool opened{}; // It has covered the screen since the start.
    std::unordered_set<std::wstring> gridImagesAsked;     // Asked for since the page on screen was shown.
    int restTries{};                                      // Since the launcher closed, with icons still on their way.
    // The names under the icons, 13 DIP: between the small and the normal text of the app.
    struct ScreenLabel { HFONT face{},from{}; int size{}; } screenLabel;
};
} // namespace dx
