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

SettingsRowLayout measureSettingsRow(SettingsColumns kind, int count, bool grouped,
    int width, int rowHeight, const SettingsRowMetrics& metrics) {
    int columns = std::max(1, count);
    if (kind == SettingsColumns::gallery) columns = width >= metrics.galleryThreeColumnWidth ? 3 : 2;
    if (kind == SettingsColumns::equal) {
        const int minimum = grouped ? metrics.equalColumnWidth : metrics.materialCardWidth;
        columns = std::max(1, std::min(count, (width + metrics.gutter) / minimum));
    }
    const int lines = count ? (count + columns - 1) / columns : 1;
    return {kind, width, rowHeight, columns, lines, grouped};
}

SettingsCell settingsCell(const SettingsRowLayout& row, int index, bool isEdit,
    const SettingsRowMetrics& metrics) {
    const int column = index % row.columns;
    const int line = index / row.columns;
    const bool segmented = row.kind == SettingsColumns::segmented;
    const bool grid = segmented || row.kind == SettingsColumns::equal || row.kind == SettingsColumns::gallery;
    // Segments touch, so that their pieces of the track join.
    const int gutter = segmented ? 0 : metrics.gutter;
    // Ungrouped equal rows are material cards, which span the full row width.
    const bool materialCards = !row.grouped && row.kind == SettingsColumns::equal;
    const int padding = materialCards ? 0 :
        row.kind == SettingsColumns::gallery ? metrics.cardPadding : metrics.rowPadding;
    SettingsCell cell{padding, line * row.rowHeight + metrics.topInset,
        row.width - padding * 2, row.rowHeight - metrics.verticalPadding};

    if (grid) {
        const int step = (cell.width + gutter) / row.columns;
        cell.x += step * column;
        cell.width = step - gutter;
    } else if (row.kind == SettingsColumns::action || row.kind == SettingsColumns::wideAction) {
        const int share = row.kind == SettingsColumns::wideAction ? 55 : 43;
        const int right = std::clamp(cell.width * share / 100, metrics.actionMinWidth, metrics.actionMaxWidth);
        if (column == 0) cell.width -= right + metrics.gutter;
        else {
            cell.x += cell.width - right;
            cell.width = right;
        }
    } else if (row.kind == SettingsColumns::slider) {
        const int label = cell.width * 38 / 100;
        const int value = metrics.sliderValueWidth;
        if (column == 0) cell.width = label;
        else if (column == 1) {
            cell.x += label;
            cell.width -= label + value;
        } else {
            cell.x += cell.width - value;
            cell.width = value;
        }
    }
    if (isEdit) {
        cell.y += (cell.height - metrics.editHeight) / 2;
        cell.height = metrics.editHeight;
    }
    return cell;
}

}
