#pragma once

#include "app/tool/launcher_layout.h"
#include "graphics/motion.h"

#include <cmath>
#include <optional>
#include <vector>

// The launcher that covers the screen: where its parts stand, which page an item is on, and how the wheel, the
// keys and a dragging hand turn the pages. Nothing here needs a window, so that all of it can be tested.
namespace dx::launcher {

// Sizes in DIP (docs/design/hig-refresh.md).
inline constexpr int screenFieldWidth = 420, screenFieldHeight = 40, screenFieldTop = 28;
inline constexpr int screenSide = 64;                  // The least room beside the grid.
inline constexpr int screenColumns = 7, screenRows = 5;
inline constexpr int folderColumns = 5, folderRows = 3;
inline constexpr int dotSize = 7, dotPitch = 20, dotHit = 28, dotLimit = 10;
inline constexpr int screenIconPercent = 180;          // Of the icon size chosen in the settings.
inline constexpr int resultsWidth = 668;               // The card of the search results, as wide as the search window.
// A tile is the icon with its name. The room around it within its cell is empty: a click there closes.
inline constexpr int tilePadX = 28, tilePadTop = 10, tileLabelGap = 8, tileLabel = 20, tilePadBottom = 8;

inline int screenIcon(int chosen) { return MulDiv(chosen, screenIconPercent, 100); }

// One page of tiles and the pages that follow it. Places are pixels inside `grid`, which is given in the
// coordinates of the window.
struct Pages {
    RECT grid{};
    int columns{1}, rows{1};
    int cellWidth{1}, cellHeight{1}, tileWidth{1}, tileHeight{1};
    int icon{1};
    size_t count{};

    size_t perPage() const { return static_cast<size_t>(columns) * rows; }
    int pages() const { return std::max(1, static_cast<int>((count + perPage() - 1) / perPage())); }
    int pageOf(size_t item) const { return static_cast<int>(item / perPage()); }
    int page(int wanted) const { return std::clamp(wanted, 0, pages() - 1); }
    size_t first(int at) const { return std::min(count, static_cast<size_t>(page(at)) * perPage()); }
    size_t last(int at) const { return std::min(count, first(at) + perPage()); } // One past it.
    // A page with fewer items than columns keeps them in the middle; every other page fills from the left.
    int inset(int at) const {
        const auto held = last(at) - first(at);
        return pages() == 1 && held && held < static_cast<size_t>(columns)
            ? (columns - static_cast<int>(held)) * cellWidth / 2 : 0;
    }
    RECT cell(size_t item) const {
        const auto slot = static_cast<int>(item % perPage());
        const int left = inset(pageOf(item)) + slot % columns * cellWidth, top = slot / columns * cellHeight;
        return {left, top, left + cellWidth, top + cellHeight};
    }
    RECT bounds(size_t item) const {
        const auto room = cell(item);
        const int left = room.left + (cellWidth - tileWidth) / 2, top = room.top + (cellHeight - tileHeight) / 2;
        return {left, top, left + tileWidth, top + tileHeight};
    }
    // The item of page `at` whose tile holds the point; nothing on the room between the tiles.
    std::optional<size_t> itemAt(int at, POINT point) const {
        for (auto item = first(at); item < last(at); ++item)
            if (const auto box = bounds(item); PtInRect(&box, point)) return item;
        return std::nullopt;
    }
    // The item that a key leads to from `item`. Left and right go on to the same row of the page beside, up and
    // down stay on the page. Nothing where there is no such item: the caller decides what the key means then.
    std::optional<size_t> move(size_t item, WPARAM key) const {
        if (!count || item >= count) return std::nullopt;
        const int at = pageOf(item), slot = static_cast<int>(item - first(at));
        const int column = slot % columns, row = slot / columns;
        const auto held = static_cast<int>(last(at) - first(at));
        // The place in that row of another page, or in its last row when the page is shorter.
        const auto onPage = [&](int other, bool end) {
            const auto start = first(other);
            const auto there = static_cast<int>(last(other) - start);
            const int line = std::min(row, (there - 1) / columns);
            return start + static_cast<size_t>(end ? std::min(there - 1, line * columns + columns - 1) : line * columns);
        };
        switch (key) {
        case VK_LEFT:
            if (column > 0) return item - 1;
            if (at > 0) return onPage(at - 1, true);
            return std::nullopt;
        case VK_RIGHT:
            if (column < columns - 1 && slot + 1 < held) return item + 1;
            if (at + 1 < pages()) return onPage(at + 1, false);
            return std::nullopt;
        case VK_UP:
            if (row > 0) return item - columns;
            return std::nullopt;
        case VK_DOWN:
            if (slot + columns < held) return item + columns;
            // A last row that is shorter takes its last item.
            if (row < (held - 1) / columns) return first(at) + static_cast<size_t>(held - 1);
            return std::nullopt;
        case VK_PRIOR:
            if (at > 0) return std::min(last(at - 1) - 1, first(at - 1) + static_cast<size_t>(slot));
            return std::nullopt;
        case VK_NEXT:
            if (at + 1 < pages()) return std::min(last(at + 1) - 1, first(at + 1) + static_cast<size_t>(slot));
            return std::nullopt;
        case VK_HOME: return size_t{};
        case VK_END: return count - 1;
        default: return std::nullopt;
        }
    }
};

// Fits a grid of at most so many columns and rows into `area` and puts it in the middle. Small or highly
// scaled screens get fewer of both; a tile is never wider or taller than the area.
inline Pages measurePages(RECT area, int dpi, int icon, size_t count, int mostColumns = screenColumns, int mostRows = screenRows) {
    const auto p = [dpi](int value) { return MulDiv(value, dpi, 96); };
    const int wide = std::max(1, static_cast<int>(area.right - area.left)), tall = std::max(1, static_cast<int>(area.bottom - area.top));
    Pages pages;
    pages.count = count;
    pages.icon = std::max(1, std::min({p(icon), wide, tall - p(tilePadTop + tileLabelGap + tileLabel + tilePadBottom)}));
    pages.tileWidth = std::min(wide, pages.icon + p(2 * tilePadX));
    pages.tileHeight = std::min(tall, pages.icon + p(tilePadTop + tileLabelGap + tileLabel + tilePadBottom));
    // The cells: at least a little wider than the tile, and no further apart than reads as one grid. On a large
    // screen the rows spread first; the columns follow them, so that the grid does not turn into a wide band.
    const int leastWidth = pages.tileWidth + p(8), leastHeight = pages.tileHeight + p(4);
    const int mostHeight = pages.tileHeight + p(72);
    pages.columns = std::clamp(wide / leastWidth, 1, std::max(1, mostColumns));
    pages.rows = std::clamp(tall / leastHeight, 1, std::max(1, mostRows));
    pages.cellHeight = std::clamp(tall / pages.rows, pages.tileHeight, std::max(pages.tileHeight, mostHeight));
    const int mostWidth = std::max(pages.tileWidth + p(64), pages.cellHeight * 5 / 4);
    pages.cellWidth = std::clamp(wide / pages.columns, pages.tileWidth, std::max(pages.tileWidth, mostWidth));
    const int gridWidth = pages.columns * pages.cellWidth, gridHeight = pages.rows * pages.cellHeight;
    pages.grid.left = area.left + (wide - gridWidth) / 2;
    pages.grid.top = area.top + (tall - gridHeight) / 2;
    pages.grid.right = pages.grid.left + gridWidth;
    pages.grid.bottom = pages.grid.top + gridHeight;
    return pages;
}

// The dots that stand for the pages, or one text ("3 / 14") when there are more than ten of them. Each dot is
// pressed in a box as wide as the distance to the next and as high as the least size of something to press:
// boxes of 28 would overlap at a distance of 20.
struct Dots {
    RECT row{};
    int count{}, pitch{};
    bool text{};
    bool shown() const { return count > 1; }
    int boxes() const { return !shown() ? 0 : text ? 1 : count; }
    RECT box(int index) const {
        if (text) return row;
        return {row.left + index * pitch, row.top, row.left + (index + 1) * pitch, row.bottom};
    }
};
inline Dots measureDots(int centre, int bottom, int dpi, int pages) {
    const auto p = [dpi](int value) { return MulDiv(value, dpi, 96); };
    Dots dots;
    dots.count = std::max(1, pages);
    dots.text = dots.count > dotLimit;
    dots.pitch = p(dotPitch);
    const int wide = dots.text ? p(96) : dots.count * dots.pitch;
    dots.row = {centre - wide / 2, bottom - p(dotHit), centre - wide / 2 + wide, bottom};
    return dots;
}
inline std::wstring pageName(int page, int pages) {
    return std::to_wstring(page + 1) + L" ページ目、全 " + std::to_wstring(pages) + L" ページ";
}
inline std::wstring pageText(int page, int pages) { return std::to_wstring(page + 1) + L" / " + std::to_wstring(pages); }

// The launcher on the whole screen. `content` is what the bar and the Dock leave free, in the window.
struct Screen {
    Chrome chrome;     // back and mode are empty: the folder has its own back button, and there is no list.
    RECT area{};       // The room for the grid.
    Dots dots;
    RECT results{};    // The card with the search results, below the field. Its height is that of a full list.
};
inline Screen measureScreen(RECT content, int dpi, bool caption, int pages) {
    const auto p = [dpi](int value) { return MulDiv(value, dpi, 96); };
    const int wide = std::max(1, static_cast<int>(content.right - content.left)), tall = std::max(1, static_cast<int>(content.bottom - content.top));
    const int centre = content.left + wide / 2;
    // A low screen gives the grid the room that the field would otherwise keep above itself.
    const int top = content.top + p(tall < p(520) ? 12 : screenFieldTop);
    const int action = p(36), gap = p(8), compact = p(28), glyph = p(18);
    const int field = std::max(p(120), std::min(p(screenFieldWidth), wide - 2 * (p(16) + action + gap)));
    Screen screen;
    auto& c = screen.chrome;
    c.field = {centre - field / 2, top, centre - field / 2 + field, top + p(screenFieldHeight)};
    const int actionTop = top + (p(screenFieldHeight) - action) / 2;
    c.options = {c.field.right + gap, actionTop, c.field.right + gap + action, actionTop + action};
    c.icon = {c.field.left + p(13), top + (p(screenFieldHeight) - glyph) / 2, c.field.left + p(13) + glyph,
        top + (p(screenFieldHeight) - glyph) / 2 + glyph};
    const int clearTop = top + (p(screenFieldHeight) - compact) / 2;
    c.clear = {c.field.right - p(6) - compact, clearTop, c.field.right - p(6), clearTop + compact};
    c.editLeft = c.icon.right + p(9);
    c.editRight = std::max(c.editLeft + 1, static_cast<int>(c.clear.left) - p(4));
    int next = c.field.bottom;
    if (caption) {
        c.captionTop = next + p(8);
        next = c.captionBottom = c.captionTop + p(20);
    }
    screen.dots = measureDots(centre, content.bottom - p(8), dpi, pages);
    c.listTop = next + p(tall < p(520) ? 10 : 20);
    c.listBottom = std::max(c.listTop + 1, static_cast<int>(screen.dots.row.top) - p(4));
    const int side = std::min(p(screenSide), wide / 8);
    screen.area = {content.left + side, c.listTop, content.right - side, c.listBottom};
    const int card = std::min(p(resultsWidth), wide - 2 * p(16));
    screen.results = {centre - card / 2, next + p(12), centre - card / 2 + card, content.bottom - p(12)};
    return screen;
}

// A folder that is open: a card in the middle of `content` with the folder's name above its own pages.
struct Folder {
    RECT card{}, back{}, title{};
    Pages pages;
    Dots dots;
};
inline Folder measureFolder(RECT content, int dpi, int icon, size_t count) {
    const auto p = [dpi](int value) { return MulDiv(value, dpi, 96); };
    const int wide = std::max(1, static_cast<int>(content.right - content.left)), tall = std::max(1, static_cast<int>(content.bottom - content.top));
    const int edge = p(20), head = p(52), foot = p(36);
    // As large as the card may get, to learn how many tiles fit; then the card closes around the tiles it has.
    const RECT most{0, 0, std::max(1, wide - 2 * p(32) - 2 * edge), std::max(1, tall - 2 * p(24) - head - foot)};
    Folder folder;
    auto probe = measurePages(most, dpi, icon, count, folderColumns, folderRows);
    const int columns = std::clamp(static_cast<int>(std::min<size_t>(count, static_cast<size_t>(probe.columns))), std::min(3, probe.columns), probe.columns);
    const int rows = std::clamp(static_cast<int>((count + columns - 1) / std::max(1, columns)), 1, probe.rows);
    const int gridWidth = columns * probe.cellWidth, gridHeight = rows * probe.cellHeight;
    const int cardWidth = gridWidth + 2 * edge, cardHeight = head + gridHeight + foot;
    folder.card.left = content.left + (wide - cardWidth) / 2;
    folder.card.top = content.top + std::max(0, (tall - cardHeight) / 2);
    folder.card.right = folder.card.left + cardWidth;
    folder.card.bottom = folder.card.top + cardHeight;
    probe.columns = columns;
    probe.rows = rows;
    probe.grid = {folder.card.left + edge, folder.card.top + head, folder.card.left + edge + gridWidth, folder.card.top + head + gridHeight};
    folder.pages = probe;
    const int button = p(32);
    folder.back = {folder.card.left + p(12), folder.card.top + (head - button) / 2, folder.card.left + p(12) + button,
        folder.card.top + (head - button) / 2 + button};
    folder.title = {folder.back.right + p(8), folder.card.top, folder.card.right - p(12) - button - p(8), folder.card.top + head};
    folder.dots = measureDots(folder.card.left + cardWidth / 2, folder.card.bottom - p(4), dpi, probe.pages());
    return folder;
}

// Turns the wheel into pages. A notch of a wheel is one page. A touchpad sends many small parts and goes on
// sending them after the fingers have left, which would run through every page: one stroke is one page, and the
// next page needs a new stroke, a pause or the other direction.
struct WheelPager {
    static constexpr int notch = 120, enough = 60; // WHEEL_DELTA, and the part of it that a stroke has to reach.
    static constexpr unsigned pause = 160, hold = 120; // Milliseconds.
    int rest{}, direction{}, peak{}, low{};
    unsigned last{}, turned{};
    bool spent{};   // This stroke has turned its page.
    bool notched{}; // The last page was turned by a whole notch.

    // forward: the amount towards the next page (a wheel turned down, or to the right). time: of the message.
    // Returns how many pages to go on by; negative is back.
    int feed(int forward, unsigned time) {
        if (!forward) return 0;
        const int towards = forward > 0 ? 1 : -1;
        const unsigned since = time - last;
        last = time;
        if (towards != direction || since > pause) { rest = 0; spent = notched = false; direction = towards; }
        const int size = std::abs(forward);
        if (spent) {
            // What the pad sends by itself grows ever weaker. Once it has faded, a push that is clearly
            // stronger again is a new stroke; one that only grows was the same hand getting faster.
            if (size > peak) peak = low = size;
            else low = std::min(low, size);
            if (time - turned < hold || low * 2 > peak || size < low * 2 + 16) return 0;
            spent = false; rest = 0;
        }
        if (!rest && size % notch == 0) {
            notched = true; turned = time;
            return towards * (size / notch);
        }
        // Parts of a notch right after a whole one: a pad whose first step happened to be a whole notch.
        if (notched) { notched = false; spent = true; peak = low = size; return 0; }
        rest += forward;
        if (std::abs(rest) < enough) return 0;
        rest = 0; spent = true; peak = low = size; turned = time;
        return towards;
    }
    void reset() { *this = {}; }
};

// Where the pages stand, counted in pages, while a hand holds them: with the hand between the first and the
// last page, and less and less beyond them. moved: how far the hand went to the right, in the units of pitch.
inline double dragPosition(double start, double moved, double pitch, int pages) {
    if (pitch <= 0) return start;
    const double at = start - moved / pitch, last = std::max(0, pages - 1);
    if (at < 0) return ui::motion::beyond(at * pitch, pitch) / pitch;
    if (at > last) return last + ui::motion::beyond((at - last) * pitch, pitch) / pitch;
    return at;
}
// The page on which a release ends. speed: towards later pages, in DIP per millisecond. A flick goes on to the
// next page in its direction; anything slower settles on the nearest.
inline constexpr double flickSpeed = .35;
inline int releasePage(double position, double speed, int pages) {
    const double last = std::max(0, pages - 1);
    const double page = std::abs(speed) < flickSpeed ? std::round(position) :
        speed > 0 ? std::floor(position) + 1 : std::ceil(position) - 1;
    return static_cast<int>(std::clamp(page, 0.0, last));
}
// The speed the spring may start with so that it does not pass its target: the pictures end there.
inline double releaseSpeed(double position, double target, double speed, double rate) {
    const double most = rate * std::abs(target - position);
    return std::clamp(speed, -most, most);
}

// A press while the picture of a page is still on its way to where the tiles are. The spring takes about as
// long for its last pixels as for the way before them, and a press in that time must not be lost. It counts
// where the picture is close to its place and shows the same under the pointer as the tiles do there: the same
// tile, or the room between tiles. shift: how far the picture stands to the right of its place, in pixels.
// point: in the coordinates of the grid.
inline constexpr int pressNear = 16; // DIP. Less than the room beside an icon within its tile (tilePadX).
inline bool pressMeetsPicture(const Pages& pages, int sheet, POINT point, double shift, int dpi) {
    if (!std::isfinite(shift) || std::abs(shift) * 96 > static_cast<double>(pressNear) * dpi) return false;
    const POINT seen{point.x - static_cast<LONG>(std::lround(shift)), point.y};
    return pages.itemAt(sheet, point) == pages.itemAt(sheet, seen);
}

// The pictures of pages that slide past, side by side. A slot holds one page; the place is counted in slots.
// Aiming at another page on the way keeps the pictures in view where they are and their speed, so that a new
// key or notch never has to wait for the movement before it.
struct PageStrip {
    std::vector<int> pages;
    ui::motion::Spring at;
    int target{};

    bool empty() const { return pages.empty(); }
    void clear() { pages.clear(); at.rest(0); target = 0; }
    int slotOf(int page) const {
        for (size_t slot = 0; slot < pages.size(); ++slot) if (pages[slot] == page) return static_cast<int>(slot);
        return -1;
    }
    int nearest() const {
        return pages.empty() ? 0 : std::clamp(static_cast<int>(std::lround(at.position)), 0, static_cast<int>(pages.size()) - 1);
    }
    // The page that the strip is going to, and the one that is most in view.
    int aimed() const { return pages.empty() ? 0 : pages[std::clamp(target, 0, static_cast<int>(pages.size()) - 1)]; }
    int shown() const { return pages.empty() ? 0 : pages[nearest()]; }
    void rest(int page) { pages = {page}; at.rest(0); target = 0; }
    void aim(int page) {
        if (pages.empty()) { rest(page); return; }
        if (const int slot = slotOf(page); slot >= 0) { target = slot; return; }
        // Only the two pictures in view stay; the new one goes on the side that its number says.
        const int size = static_cast<int>(pages.size());
        const int left = std::clamp(static_cast<int>(std::floor(at.position)), 0, size - 1), right = std::min(left + 1, size - 1);
        const bool after = page > shown();
        std::vector<int> kept{pages[left]};
        if (right != left) kept.push_back(pages[right]);
        at.position -= left;
        if (after) { kept.push_back(page); target = static_cast<int>(kept.size()) - 1; }
        else { kept.insert(kept.begin(), page); at.position += 1; target = 0; }
        pages = std::move(kept);
    }
    // For a hand: the pages before and after those in the strip join it, so that they can be pulled in.
    void surround(int count) {
        if (pages.empty()) return;
        if (pages.front() > 0 && slotOf(pages.front() - 1) < 0) {
            pages.insert(pages.begin(), pages.front() - 1);
            at.position += 1; ++target;
        }
        if (pages.back() + 1 < count && slotOf(pages.back() + 1) < 0) pages.push_back(pages.back() + 1);
    }
    bool moving() const { return at.active || (!pages.empty() && at.position != target); }
};
}
