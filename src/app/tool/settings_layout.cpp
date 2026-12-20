#include "app/tool/settings_layout.h"

#include <algorithm>

namespace dx::ui {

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
    } else if (row.kind == SettingsColumns::action) {
        const int right = std::clamp(cell.width * 43 / 100, metrics.actionMinWidth, metrics.actionMaxWidth);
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
