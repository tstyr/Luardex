#include "app/tool/settings_layout.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace dx::ui;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

void cellIs(SettingsCell cell, int x, int y, int width, int height, const char* message) {
    require(cell.x == x && cell.y == y && cell.width == width && cell.height == height, message);
}
}

int main() {
    const SettingsRowMetrics normal{102, 150, 420, 8, 5, 9, 4, 8, 102, 210, 57, 29};
    auto row = measureSettingsRow(SettingsColumns::gallery, 5, true, 419, 70, normal);
    require(row.columns == 2 && row.height() == 210, "narrow gallery must wrap to two columns");
    cellIs(settingsCell(row, 4, false, normal), 5, 144, 200, 62, "last narrow gallery cell");

    row = measureSettingsRow(SettingsColumns::gallery, 5, true, 420, 70, normal);
    require(row.columns == 3 && row.height() == 140, "gallery threshold must allow three columns");
    cellIs(settingsCell(row, 4, false, normal), 144, 74, 131, 62, "last wide gallery cell");

    row = measureSettingsRow(SettingsColumns::equal, 3, false, 200, 38, normal);
    require(row.columns == 1 && row.height() == 114, "narrow material cards must stack");
    cellIs(settingsCell(row, 2, false, normal), 0, 80, 200, 30, "material cards span the row");
    row = measureSettingsRow(SettingsColumns::equal, 3, false, 292, 38, normal);
    require(row.columns == 2 && row.height() == 76, "material cards need the wider column");
    cellIs(settingsCell(row, 1, false, normal), 150, 4, 142, 30, "second material card");
    row = measureSettingsRow(SettingsColumns::equal, 3, true, 200, 38, normal);
    require(row.columns == 2 && row.height() == 76, "grouped equal row must wrap");
    cellIs(settingsCell(row, 1, false, normal), 104, 4, 87, 30, "grouped row padding");

    row = measureSettingsRow(SettingsColumns::single, 0, true, 200, 34, normal);
    require(row.height() == 34, "an empty row must still contribute its height");
    row = measureSettingsRow(SettingsColumns::action, 2, true, 200, 38, normal);
    cellIs(settingsCell(row, 0, true, normal), 9, 4, 72, 29, "edit and minimum action width");
    cellIs(settingsCell(row, 1, false, normal), 89, 4, 102, 30, "right action cell");
    row = measureSettingsRow(SettingsColumns::action, 2, true, 740, 38, normal);
    cellIs(settingsCell(row, 1, false, normal), 521, 4, 210, 30, "maximum action width");

    row = measureSettingsRow(SettingsColumns::segmented, 3, true, 200, 38, normal);
    require(row.columns == 3 && row.height() == 38, "segments stay on one line");
    const auto first = settingsCell(row, 0, false, normal), last = settingsCell(row, 2, false, normal);
    cellIs(first, 9, 4, 60, 30, "first segment");
    require(last.x == first.x + 2 * first.width && last.width == first.width, "segments touch and are equal");

    require(segmentPosition(0, 2, 0) == 0 && segmentPosition(0, 2, segmentSlideMs) == 2 &&
        segmentPosition(0, 2, 100000) == 2, "a slide starts and ends on its choices");
    double previous = 0;
    for (unsigned long long at = 8; at <= segmentSlideMs; at += 8) {
        const double now = segmentPosition(0, 2, at);
        require(now >= previous && now <= 2, "a slide moves one way without overshoot");
        previous = now;
    }
    // Turning back part of the way starts from where the selection is.
    const double part = segmentPosition(0, 2, 40);
    require(segmentPosition(part, 0, 0) == part, "an interrupted slide does not jump");

    // A toggle's knob uses the same curve between off (0) and on (1), in both directions.
    require(segmentPosition(0, 1, 0) == 0 && segmentPosition(1, 0, 0) == 1 &&
        segmentPosition(1, 0, segmentSlideMs) == 0, "a toggle starts and ends on its states");
    double knob = 0;
    for (unsigned long long at = 8; at <= segmentSlideMs; at += 8) {
        const double now = segmentPosition(0, 1, at);
        require(now >= knob && now <= 1, "a toggle knob moves one way without overshoot");
        knob = now;
    }
    const double halfway = segmentPosition(0, 1, 50);
    require(halfway > 0 && halfway < 1 && segmentPosition(halfway, 0, 0) == halfway,
        "a toggle pressed again mid-slide turns back from where the knob is");

    // At 150%, p(9) rounds to 14, p(29) to 44, and p(57) to 86.
    const SettingsRowMetrics scaled{153, 225, 630, 12, 8, 14, 6, 12, 153, 315, 86, 44};
    row = measureSettingsRow(SettingsColumns::slider, 3, true, 600, 60, scaled);
    cellIs(settingsCell(row, 0, false, scaled), 14, 6, 217, 48, "scaled slider label");
    cellIs(settingsCell(row, 1, true, scaled), 231, 8, 269, 44, "scaled slider edit");
    cellIs(settingsCell(row, 2, false, scaled), 500, 6, 86, 48, "scaled slider value");

    const SettingsCell viewport{3,3,540,360};
    const auto below=placeSettingChoices(viewport,{380,50,145,30},6,30,5,4);
    require(!below.above,"place the list below when all choices fit");
    cellIs(below.bounds,380,84,145,190,"below the field");

    const auto above=placeSettingChoices(viewport,{380,300,145,30},6,30,5,4);
    require(above.above,"flip up near the bottom edge");
    cellIs(above.bounds,380,106,145,190,"above the field");

    const auto scrolled=placeSettingChoices(viewport,{380,-80,145,30},6,30,5,4);
    require(!scrolled.above,"keep the list open at the top when the field scrolls out");
    cellIs(scrolled.bounds,380,3,145,190,"anchored at the top edge");

    const auto scrolledBelow=placeSettingChoices(viewport,{380,450,145,30},6,30,5,4);
    require(scrolledBelow.above,"keep the list open at the bottom when the field scrolls out");
    cellIs(scrolledBelow.bounds,380,173,145,190,"anchored at the bottom edge");

    const auto clipped=placeSettingChoices({3,3,150,120},{70,52,145,30},6,30,5,4);
    require(clipped.above,"use the larger side when neither fits all the options");
    cellIs(clipped.bounds,8,8,145,40,"fit one whole row and clamp the right edge");
}
