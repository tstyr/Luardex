#include "app/tool/settings_layout.h"

#include <algorithm>
#include <cmath>

namespace dx::ui {

void SettingsScrollMotion::push(int current, int movement, int limit, Clock::time_point now) {
    if (!movement) return;
    const bool sameDirection = active() && (target > current ? movement > 0 : movement < 0);
    const int next = std::clamp((sameDirection ? target : current) + movement, 0, limit);
    // Input against a boundary should not restart the trip to that boundary.
    if (sameDirection && next == target) return;
    from = current;
    target = next;
    started = now;
}

int SettingsScrollMotion::advance(Clock::time_point now) {
    const double elapsed = (now - started) / std::chrono::duration<double>(duration);
    const double left = 1.0 - std::clamp(elapsed, 0.0, 1.0);
    const int offset = static_cast<int>(std::lround(target - (target - from) * left * left * left));
    if (offset == target) from = target;
    return offset;
}

SettingsChoicePlacement placeSettingChoices(SettingsCell viewport,SettingsCell anchor,
    int itemCount,int rowHeight,int padding,int gap) {
    const int minimum=rowHeight+2*padding;
    if(viewport.width<=0||viewport.height<minimum||itemCount<=0)return {};
    const int end=viewport.y+viewport.height;
    const int belowStart=std::clamp(anchor.y+anchor.height+gap,viewport.y,end);
    const int aboveEnd=std::clamp(anchor.y-gap,viewport.y,end);
    const int below=end-belowStart,above=aboveEnd-viewport.y;
    const int wanted=itemCount*rowHeight+2*padding;
    const bool opensAbove=below<wanted&&above>below;
    const int room=opensAbove?above:below;
    const int rows=std::clamp((room-2*padding)/rowHeight,1,itemCount);
    const int height=rows*rowHeight+2*padding;
    const int y=std::clamp(opensAbove?aboveEnd-height:belowStart,viewport.y,end-height);
    const int width=std::min(anchor.width,viewport.width);
    const int x=std::clamp(anchor.x,viewport.x,viewport.x+viewport.width-width);
    return {{x-anchor.x,y-anchor.y,width,height},opensAbove};
}

std::vector<SettingsNavPlace> settingsNavPlaces(int pages, int top, int row, int groupGap) {
    std::vector<SettingsNavPlace> places;
    int group = -1;
    for (const auto& entry : settingsNavOrder) {
        if (entry.page >= pages) continue;
        if (group >= 0 && entry.group != group) top += groupGap;
        group = entry.group;
        places.push_back({entry.page, entry.group, top});
        top += row;
    }
    return places;
}

SettingsGrid settingsGrid(const std::function<int(int)>& scale) {
    SettingsGrid g{};
    g.row = scale(48); g.control = scale(28);
    g.padX = scale(16); g.padY = scale(10); g.gap = scale(12); g.buttonGap = scale(8);
    g.lineGap = scale(2);
    g.labelMin = scale(120); g.labelMax = scale(200); g.sliderMin = scale(120); g.sliderValue = scale(68);
    g.toggle = scale(52); g.toggleRing = scale(4); g.listReach = scale(10);
    g.groupGap = scale(28); g.titleGap = scale(8); g.noteGap = scale(8); g.cardGap = scale(12);
    g.top = scale(4); g.bottom = scale(24);
    g.gutter = scale(8); g.galleryPad = scale(16); g.galleryCard = scale(104); g.galleryThree = scale(420);
    g.cardsMin = scale(160); g.cardsHeight = scale(100);
    g.search = scale(settingsFrame::searchHeight); g.badge = scale(20);
    g.tile = scale(48); g.heroTile = scale(64); g.heroPad = scale(20);
    return g;
}

namespace {
// Buttons in their order, in as many lines as they need, each line ending at `right`. Returns the height used.
int placeButtons(std::vector<SettingsCell>& cells, const std::vector<int>& wants, size_t first,
    int left, int right, int top, const SettingsGrid& g) {
    const int room = right - left;
    int y = top;
    for (size_t at = first; at < cells.size();) {
        int used = std::min(wants[at], room);
        size_t end = at + 1;
        while (end < cells.size() && used + g.buttonGap + wants[end] <= room) used += g.buttonGap + wants[end++];
        int x = right - used;
        for (; at < end; ++at) {
            const int width = std::min(wants[at], room);
            cells[at] = {x, y, width, g.control};
            x += width + g.buttonGap;
        }
        if (at < cells.size()) y += g.control + g.buttonGap;
    }
    return y + g.control - top;
}
int buttonsWidth(const std::vector<int>& wants, size_t first, const SettingsGrid& g) {
    int total = 0;
    for (size_t at = first; at < wants.size(); ++at) total += wants[at] + (at > first ? g.buttonGap : 0);
    return total;
}
}

SettingsRowPlan planSettingsRow(const SettingsRowInput& row, int width, const SettingsGrid& g,
    const SettingsTextHeight& textHeight) {
    const auto count = row.wants.size();
    SettingsRowPlan plan{std::max(row.height, g.row), std::vector<SettingsCell>(count)};
    auto& cells = plan.cells;
    const int left = g.padX, right = width - g.padX, room = std::max(1, right - left);
    // What is shorter than the row stands in its middle; a row grows to hold what is taller.
    const auto settle = [&](int content) {
        plan.height = std::max(plan.height, content + 2 * g.padY);
        return (plan.height - content) / 2;
    };
    const auto middle = [&](size_t at, int x, int w) { cells[at] = {x, (plan.height - g.control) / 2, w, g.control}; };
    // A name at the left of what takes `trailing` pixels at the right, or over it when the two do not fit.
    const auto besides = [&](int trailing) {
        return room - trailing - g.gap >= std::min(row.wants[0], g.labelMin);
    };
    const auto name = [&](size_t at, int x, int w) {
        const int high = textHeight(at, w);
        const int top = settle(std::max(high, g.control));
        cells[at] = {x, top + (std::max(high, g.control) - high) / 2, w, high};
    };
    switch (row.kind) {
    case SettingsColumns::title:
    case SettingsColumns::footnote: {
        const int high = textHeight(0, room);
        plan.height = high;
        cells[0] = {left, 0, room, high};
        break;
    }
    case SettingsColumns::text: {
        const int first = textHeight(0, room), second = count > 1 ? textHeight(1, room) : 0;
        const int total = first + (count > 1 ? g.lineGap + second : 0);
        const int top = settle(total);
        cells[0] = {left, top, room, first};
        if (count > 1) cells[1] = {left, top + first + g.lineGap, room, second};
        // A row that asks for more room has a text that changes: it gets all of that room.
        else if (row.height) cells[0] = {left, g.padY, room, plan.height - 2 * g.padY};
        break;
    }
    case SettingsColumns::toggle: {
        const int x = right + g.toggleRing - g.toggle;
        const int w = std::max(1, x - g.gap - left);
        const int first = textHeight(0, w), second = count > 2 ? textHeight(2, w) : 0;
        const int total = first + (count > 2 ? g.lineGap + second : 0);
        const int top = settle(std::max(total, g.control));
        const int text = top + (std::max(total, g.control) - total) / 2;
        cells[0] = {left, text, w, first};
        if (count > 2) cells[2] = {left, text + first + g.lineGap, w, second};
        middle(1, x, g.toggle);
        break;
    }
    case SettingsColumns::command:
    case SettingsColumns::choice:
    case SettingsColumns::value: {
        const int trailing = std::min(row.wants[1], room);
        // The sign of a choice stands inside its field, which is seen under the pointer only: the field reaches
        // over the edge, so that the sign ends where the other controls do.
        const int over = row.kind == SettingsColumns::choice ? g.toggleRing : 0;
        if (besides(trailing)) {
            name(0, left, room - trailing - g.gap);
            middle(1, right + over - trailing, trailing);
            if (row.kind == SettingsColumns::value) {
                const int high = textHeight(1, trailing);
                cells[1].y = (plan.height - high) / 2;
                cells[1].height = high;
            }
        } else {
            const int first = textHeight(0, room);
            const int second = row.kind == SettingsColumns::value ? textHeight(1, room) : g.control;
            const int top = settle(first + g.lineGap * 3 + second);
            cells[0] = {left, top, room, first};
            const int w = row.kind == SettingsColumns::value ? room : trailing;
            cells[1] = {right + over - w, top + first + g.lineGap * 3, w, second};
        }
        break;
    }
    case SettingsColumns::slider: {
        const int value = std::max(row.wants[2], g.sliderValue);
        // The same share for every slider of a page, so that they begin and end together.
        const int label = std::clamp(width * 36 / 100, g.labelMin, g.labelMax);
        const int slider = room - label - value - g.buttonGap;
        if (slider >= g.sliderMin) {
            name(0, left, label - g.buttonGap);
            middle(1, left + label, slider);
            const int high = textHeight(2, value);
            cells[2] = {right - value, (plan.height - high) / 2, value, high};
        } else {
            const int w = std::max(1, room - value - g.gap);
            const int first = textHeight(0, w), second = textHeight(2, value);
            const int line = std::max(first, second);
            const int top = settle(line + g.lineGap + g.control);
            cells[0] = {left, top + (line - first) / 2, w, first};
            cells[2] = {right - value, top + (line - second) / 2, value, second};
            cells[1] = {left, top + line + g.lineGap, room, g.control};
        }
        break;
    }
    case SettingsColumns::segmented: {
        // The first control names the row. The segments touch, so that their pieces of one track join, are
        // equal, and end at the trailing edge.
        const int choices = static_cast<int>(count) - 1;
        int widest = 1;
        for (size_t i = 1; i < count; ++i) widest = std::max(widest, row.wants[i]);
        const int step = std::min(widest, room / choices), track = step * choices;
        int top = (plan.height - g.control) / 2;
        if (besides(track)) {
            name(0, left, room - track - g.gap);
            top = (plan.height - g.control) / 2;
        } else {
            const int first = textHeight(0, room);
            const int start = settle(first + g.lineGap * 3 + g.control);
            cells[0] = {left, start, room, first};
            top = start + first + g.lineGap * 3;
        }
        for (size_t i = 1; i < count; ++i)
            cells[i] = {right - track + step * static_cast<int>(i - 1), top, step, g.control};
        break;
    }
    case SettingsColumns::buttons: {
        std::vector<SettingsCell> measured(count);
        const int used = placeButtons(measured, row.wants, 0, left, right, 0, g);
        const int top = settle(used);
        placeButtons(cells, row.wants, 0, left, right, top, g);
        break;
    }
    case SettingsColumns::named: {
        const int trailing = buttonsWidth(row.wants, 1, g);
        if (besides(trailing)) {
            name(0, left, room - trailing - g.gap);
            placeButtons(cells, row.wants, 1, right - trailing, right, (plan.height - g.control) / 2, g);
        } else {
            std::vector<SettingsCell> measured(count);
            const int used = placeButtons(measured, row.wants, 1, left, right, 0, g);
            const int first = textHeight(0, room);
            const int top = settle(first + g.lineGap * 3 + used);
            cells[0] = {left, top, room, first};
            placeButtons(cells, row.wants, 1, left, right, top + first + g.lineGap * 3, g);
        }
        break;
    }
    case SettingsColumns::search:
    case SettingsColumns::field: {
        const int box = row.kind == SettingsColumns::search ? g.search : g.control;
        const int trailing = buttonsWidth(row.wants, 1, g);
        if (room - trailing - g.buttonGap >= g.labelMin) {
            const int top = settle(box);
            cells[0] = {left, top, room - trailing - g.buttonGap, box};
            placeButtons(cells, row.wants, 1, right - trailing, right, (plan.height - g.control) / 2, g);
        } else {
            std::vector<SettingsCell> measured(count);
            const int used = placeButtons(measured, row.wants, 1, left, right, 0, g);
            const int top = settle(box + g.buttonGap + used);
            cells[0] = {left, top, room, box};
            placeButtons(cells, row.wants, 1, left, right, top + box + g.buttonGap, g);
        }
        break;
    }
    case SettingsColumns::pills: {
        int x = left, y = 0;
        for (size_t at = 0; at < count; ++at) {
            const int w = std::min(row.wants[at], room);
            if (x > left && x + w > right) { x = left; y += g.control + g.buttonGap; }
            cells[at] = {x, y, w, g.control};
            x += w + g.buttonGap;
        }
        const int top = settle(y + g.control);
        for (auto& cell : cells) cell.y += top;
        break;
    }
    case SettingsColumns::store:
    case SettingsColumns::hero: {
        // 0 the name, 1 the tile, 2 the caption, 3 the mark, 4 the text, and from 5 the buttons.
        const bool large = row.kind == SettingsColumns::hero;
        const int padX = large ? g.heroPad : g.padX, padY = large ? g.heroPad : g.padY + g.lineGap;
        const int from = padX, to = std::max(from + 1, width - padX), tile = large ? g.heroTile : g.tile;
        const int x = from + tile + g.gap, trailing = count > 5 ? buttonsWidth(row.wants, 5, g) : 0;
        const int beside = to - x - (trailing ? trailing + g.gap : 0);
        // Where the words would get too little room, the buttons stand under them instead.
        const bool wide = !trailing || beside >= g.labelMin + g.gap;
        const int w = std::max(1, wide ? beside : to - x), all = std::max(1, to - x);
        const int title = textHeight(0, w), caption = textHeight(2, w), words = textHeight(4, all);
        int y = padY;
        const auto put = [&](size_t at, int across, int high) { cells[at] = {x, y, across, high}; y += high; };
        put(0, w, title);
        y += g.lineGap;
        put(2, w, caption);
        y += 2 * g.lineGap;
        put(3, std::min(row.wants[3], all), g.badge);
        y += 4 * g.lineGap;
        put(4, all, words);
        cells[1] = {from, padY, tile, tile};
        if (trailing && wide) placeButtons(cells, row.wants, 5, to - trailing, to, padY + (std::min(title + g.lineGap + caption, tile) - g.control) / 2, g);
        else if (trailing) {
            y += g.buttonGap;
            y += placeButtons(cells, row.wants, 5, x, to, y, g);
        }
        plan.height = std::max({row.height, padY + tile + padY, y + padY});
        break;
    }
    case SettingsColumns::stacked: {
        const int first = textHeight(0, room);
        const int top = settle(first + g.lineGap * 3 + g.control);
        cells[0] = {left, top, room, first};
        cells[1] = {left, top + first + g.lineGap * 3, room, g.control};
        break;
    }
    case SettingsColumns::single: {
        const int high = std::max(g.control, row.height - 2 * g.padY);
        const int top = settle(high);
        if (count) cells[0] = {left - g.listReach, top, room + 2 * g.listReach, high};
        break;
    }
    case SettingsColumns::gallery: {
        const int columns = width >= g.galleryThree ? 3 : 2;
        const int lines = (static_cast<int>(count) + columns - 1) / columns;
        const int inner = width - 2 * g.galleryPad;
        const int w = (inner - (columns - 1) * g.gutter) / columns;
        for (size_t i = 0; i < count; ++i) {
            const int column = static_cast<int>(i) % columns, line = static_cast<int>(i) / columns;
            // Counted from the right, so that the last picture of a line ends at the edge.
            const int x = width - g.galleryPad - (columns - column) * w - (columns - 1 - column) * g.gutter;
            cells[i] = {x, g.galleryPad + line * (g.galleryCard + g.gutter), w, g.galleryCard};
        }
        plan.height = lines * g.galleryCard + std::max(0, lines - 1) * g.gutter + 2 * g.galleryPad;
        break;
    }
    case SettingsColumns::cards: {
        const int columns = std::clamp((width + g.gutter) / g.cardsMin, 1, std::max(1, static_cast<int>(count)));
        const int lines = (static_cast<int>(count) + columns - 1) / columns;
        const int w = (width - (columns - 1) * g.gutter) / columns;
        for (size_t i = 0; i < count; ++i) {
            const int column = static_cast<int>(i) % columns, line = static_cast<int>(i) / columns;
            const int x = column == columns - 1 ? width - w : column * (w + g.gutter);
            cells[i] = {x, line * (g.cardsHeight + g.gutter), w, g.cardsHeight};
        }
        plan.height = lines * g.cardsHeight + std::max(0, lines - 1) * g.gutter;
        break;
    }
    case SettingsColumns::gap:
        plan.height = g.cardGap;
        break;
    }
    return plan;
}

SettingsStack stackSettingsRows(const std::vector<SettingsStackRow>& rows, const SettingsGrid& g) {
    SettingsStack stack;
    int y = g.top;
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        const auto* previous = i ? &rows[i - 1] : nullptr;
        const bool joins = previous && previous->grouped && row.grouped;
        if (previous && !joins) {
            if (row.kind == SettingsColumns::title) y += g.groupGap;
            else if (previous->kind == SettingsColumns::title) y += g.titleGap;
            else if (row.kind == SettingsColumns::footnote) y += g.noteGap;
            else if (row.kind != SettingsColumns::gap && previous->kind != SettingsColumns::gap) y += g.cardGap;
        }
        stack.tops.push_back(y);
        if (row.grouped) {
            if (joins) {
                stack.cards.back().to = y + row.height;
                stack.rules.push_back(y);
            } else {
                stack.cards.push_back({y, y + row.height});
            }
        }
        y += row.height;
    }
    stack.extent = y + g.bottom;
    return stack;
}

SettingsColumn settingsColumn(int left, int right, int margin, int widest) {
    const int width = std::max(1, std::min(widest, right - left - 2 * margin));
    return {left + (right - left - width) / 2, width};
}

SettingsExtent settingsWindowSize(SettingsExtent saved, SettingsExtent work, const std::function<int(int)>& scale,
    SettingsExtent least) {
    const auto fit = [&](int kept, int usual, int lowest, int room) {
        const int low = std::max(1, std::min(scale(lowest), room));
        const int high = std::max(low, room - scale(settingsFrame::screenMargin));
        return std::clamp(scale(kept ? kept : usual), low, high);
    };
    return {fit(saved.width, settingsFrame::width, least.width, work.width),
        fit(saved.height, settingsFrame::height, least.height, work.height)};
}

}
