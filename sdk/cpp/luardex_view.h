#pragma once
// Builds the view a plugin asks the host to draw: {"view": node}. The host checks the same limits.
// The app shows it in the panel a top bar button opens; see docs/plugin-protocol.md.
#include "luardex_wire.h"
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

namespace luardex {
struct Row {
    std::wstring_view id, title, detail = {};
    wchar_t glyph = 0;
};
// One cell of a grid. The text may be empty; tone is as for a badge.
struct Cell {
    std::wstring text;
    std::wstring tone = {};
    bool strong = false;
};

// A container of parts. column(), row(), card() and group() give the container they added, to fill in turn.
// Every call throws std::invalid_argument for what the host would refuse.
class View {
    using Json = winrt::Windows::Data::Json::JsonObject;
    using List = winrt::Windows::Data::Json::JsonArray;
    using Value = winrt::Windows::Data::Json::JsonValue;

public:
    View() : shared_(std::make_shared<Shared>()), children_(), depth_(1) {
        Json root;
        set(root, L"type", L"column");
        root.SetNamedValue(L"children", children_);
        shared_->root = root;
        shared_->nodes = 1;
    }

    View column() { return container(L"column", {}); }
    View row() { return container(L"row", {}); }
    View card() { return container(L"card", {}); }
    View group(std::wstring_view title = {}) { return container(L"group", title); }

    // style: "body", "strong" or "title". color: "#RRGGBB" or empty for the theme's text.
    View& text(std::wstring_view value, std::wstring_view style = {}, std::wstring_view color = {}) {
        require(wire::itemText(value, wire::textUnits), "invalid text");
        require(style.empty() || style == L"body" || style == L"strong" || style == L"title", "invalid style");
        checkColor(color);
        auto node = add(L"text");
        set(node, L"text", value);
        if (!style.empty()) set(node, L"style", style);
        tint(node, color);
        return *this;
    }
    View& label(std::wstring_view value) {
        require(wire::itemText(value, wire::textUnits), "invalid label");
        auto node = add(L"label");
        set(node, L"text", value);
        return *this;
    }
    View& number(double value, std::wstring_view unit = {}, std::wstring_view color = {}) {
        require(finite(value), "number out of range");
        require(unit.empty() || wire::itemText(unit, wire::unitUnits), "invalid unit");
        checkColor(color);
        auto node = add(L"number");
        set(node, L"value", value);
        if (!unit.empty()) set(node, L"unit", unit);
        tint(node, color);
        return *this;
    }
    // label: what a screen reader says for it; an icon without one is decoration.
    View& icon(wchar_t glyph, std::wstring_view color = {}, std::wstring_view label = {}) {
        require(iconGlyph(glyph), "invalid icon glyph");
        require(label.empty() || wire::itemText(label, wire::labelUnits), "invalid icon label");
        checkColor(color);
        auto node = add(L"icon");
        set(node, L"glyph", std::wstring_view(&glyph, 1));
        if (!label.empty()) set(node, L"label", label);
        tint(node, color);
        return *this;
    }
    // tone: "neutral", "accent", "warning" or "danger".
    View& badge(std::wstring_view value, std::wstring_view tone = {}) {
        require(wire::itemText(value, wire::labelUnits), "invalid badge");
        checkTone(tone);
        auto node = add(L"badge");
        set(node, L"text", value);
        if (!tone.empty()) set(node, L"tone", tone);
        return *this;
    }
    View& separator() {
        add(L"separator");
        return *this;
    }
    View& spacer(int size = 8) {
        require(size >= 0 && size <= wire::viewSpacer, "invalid spacer size");
        auto node = add(L"spacer");
        set(node, L"size", static_cast<double>(size));
        return *this;
    }
    // value: 0 to 1.
    View& progress(double value, std::wstring_view label = {}) {
        require(std::isfinite(value) && value >= 0 && value <= 1, "progress is not between 0 and 1");
        require(label.empty() || wire::itemText(label, wire::labelUnits), "invalid progress label");
        auto node = add(L"progress");
        set(node, L"value", value);
        if (!label.empty()) set(node, L"label", label);
        return *this;
    }
    View& button(std::wstring_view id, std::wstring_view label, wchar_t glyph = 0, bool disabled = false) {
        require(!glyph || iconGlyph(glyph), "invalid icon glyph");
        auto node = input(L"button", id, label, disabled);
        if (glyph) set(node, L"glyph", std::wstring_view(&glyph, 1));
        return *this;
    }
    View& toggle(std::wstring_view id, std::wstring_view label, bool value, bool disabled = false) {
        auto node = input(L"toggle", id, label, disabled);
        node.SetNamedValue(L"value", Value::CreateBooleanValue(value));
        return *this;
    }
    // step 0: a hundredth of the range. showValue false leaves out the number beside the label, as where the label
    // says it already; the value a panel's slider gives screen readers is unchanged. "view-slider-value": an older host
    // writes it.
    View& slider(std::wstring_view id, std::wstring_view label, double value, double minimum, double maximum,
        double step = 0, bool disabled = false, bool showValue = true) {
        require(finite(value) && finite(minimum) && finite(maximum) && minimum < maximum && value >= minimum &&
            value <= maximum, "invalid slider range");
        require(step >= 0 && step <= maximum - minimum && (!step || (maximum - minimum) / step <= wire::sliderSteps),
            "invalid slider step");
        auto node = input(L"slider", id, label, disabled);
        set(node, L"value", value);
        set(node, L"min", minimum);
        set(node, L"max", maximum);
        if (step) set(node, L"step", step);
        if (!showValue) node.SetNamedValue(L"showValue", Value::CreateBooleanValue(false));
        return *this;
    }
    View& list(std::wstring_view id, std::wstring_view label, const std::vector<Row>& rows,
        std::wstring_view selected = {}, bool disabled = false) {
        require(rows.size() <= wire::listEntries && shared_->entries + rows.size() <= wire::viewEntries,
            "too many list rows");
        std::set<std::wstring> seen;
        List items;
        for (const auto& row : rows) {
            require(wire::buttonId(row.id) && seen.emplace(row.id).second, "invalid or repeated row id");
            require(wire::itemText(row.title, wire::textUnits), "invalid row title");
            require(row.detail.empty() || wire::itemText(row.detail, wire::textUnits), "invalid row detail");
            require(!row.glyph || iconGlyph(row.glyph), "invalid icon glyph");
            Json item;
            set(item, L"id", row.id);
            set(item, L"title", row.title);
            if (!row.detail.empty()) set(item, L"detail", row.detail);
            if (row.glyph) set(item, L"glyph", std::wstring_view(&row.glyph, 1));
            items.Append(item);
        }
        require(selected.empty() || seen.contains(std::wstring(selected)), "the chosen row is not in the list");
        auto node = input(L"list", id, label, disabled);
        node.SetNamedValue(L"items", items);
        if (!selected.empty()) set(node, L"selected", selected);
        shared_->entries += rows.size();
        return *this;
    }

    // The parts below came with SDK 0.10. An older host refuses the whole view, so check has() of the Host for the
    // feature named with each, or name it in "requires".

    // "view-image". source: L"media.artwork", the art of what plays; a note is drawn while there is none. The host
    // draws it and tells the plugin nothing about it. A square of size, 16 to 320. label: as with icon(). At most 4 in
    // a view.
    View& image(std::wstring_view source = wire::artworkSource, int size = wire::imageSize, std::wstring_view label = {}) {
        require(source == wire::artworkSource, "unknown image source");
        require(size >= wire::imageLow && size <= wire::imageHigh, "invalid image size");
        require(label.empty() || wire::itemText(label, wire::labelUnits), "invalid image label");
        require(shared_->images < wire::viewImages, "too many images");
        auto node = add(L"image");
        ++shared_->images;
        set(node, L"source", source);
        set(node, L"size", static_cast<double>(size));
        if (!label.empty()) set(node, L"label", label);
        return *this;
    }
    // "view-field". A line to type in. Input has the text once Enter is pressed, and with live also each time the
    // typing pauses. value: what it holds; an empty one clears it once an entry has been taken. What is typed and not
    // entered stays until value changes, so to clear a live field give back the text of Input first, then an empty one.
    View& field(std::wstring_view id, std::wstring_view label, std::wstring_view value = {},
        std::wstring_view placeholder = {}, bool live = false, bool disabled = false) {
        require(wire::plainText(value, wire::fieldUnits), "invalid field value");
        require(placeholder.empty() || wire::itemText(placeholder, wire::placeholderUnits), "invalid field placeholder");
        auto node = input(L"field", id, label, disabled);
        if (!value.empty()) set(node, L"value", value);
        if (!placeholder.empty()) set(node, L"placeholder", placeholder);
        if (live) node.SetNamedValue(L"live", Value::CreateBooleanValue(true));
        return *this;
    }
    // "view-grid". Cells row by row, in columns of one width, such as the days of a month.
    // rowHeight: 0 for the usual rows of 26 DIP, or taller ones up to 48. "view-row-height": an older host shows
    // the usual rows, so plan the room for those there.
    View& grid(int columns, const std::vector<Cell>& cells, int rowHeight = 0) {
        require(columns >= 1 && columns <= static_cast<int>(wire::gridColumns), "invalid number of grid columns");
        require(rowHeight == 0 || (rowHeight >= wire::gridRowLow && rowHeight <= wire::gridRowHigh), "invalid row height");
        require(cells.size() <= wire::gridCells && shared_->cells + cells.size() <= wire::viewCells, "too many grid cells");
        List items;
        for (const auto& cell : cells) {
            require(wire::plainText(cell.text, wire::labelUnits), "invalid cell text");
            checkTone(cell.tone);
            Json item;
            set(item, L"text", cell.text);
            if (!cell.tone.empty()) set(item, L"tone", cell.tone);
            if (cell.strong) item.SetNamedValue(L"strong", Value::CreateBooleanValue(true));
            items.Append(item);
        }
        auto node = add(L"grid");
        set(node, L"columns", static_cast<double>(columns));
        node.SetNamedValue(L"cells", items);
        if (rowHeight) set(node, L"rowHeight", static_cast<double>(rowHeight));
        shared_->cells += cells.size();
        return *this;
    }
    // "view-chart". A line through 2 to 120 values of 0 to 1, the oldest first. height: 24 to 160.
    View& chart(const std::vector<double>& values, std::wstring_view label = {}, std::wstring_view color = {},
        int height = wire::chartHeight) {
        require(values.size() >= wire::chartLeast && values.size() <= wire::chartMost, "invalid number of chart values");
        require(label.empty() || wire::itemText(label, wire::labelUnits), "invalid chart label");
        require(height >= wire::chartLow && height <= wire::chartHigh, "invalid chart height");
        checkColor(color);
        List points;
        for (const double value : values) {
            require(std::isfinite(value) && value >= 0 && value <= 1, "a chart value is not between 0 and 1");
            points.Append(Value::CreateNumberValue(value));
        }
        auto node = add(L"chart");
        node.SetNamedValue(L"values", points);
        if (!label.empty()) set(node, L"label", label);
        set(node, L"height", static_cast<double>(height));
        tint(node, color);
        return *this;
    }

    // The render result for the whole tree, from any of its containers.
    Json result() const {
        Json result;
        result.SetNamedValue(L"view", shared_->root);
        return result;
    }

private:
    struct Shared {
        Json root{nullptr};
        std::set<std::wstring> ids;
        size_t nodes{}, entries{}, cells{}, images{};
    };
    View(std::shared_ptr<Shared> shared, List children, int depth)
        : shared_(std::move(shared)), children_(std::move(children)), depth_(depth) {}

    static void require(bool ok, const char* what) {
        if (!ok) throw std::invalid_argument(what);
    }
    static bool finite(double value) { return std::isfinite(value) && std::abs(value) <= wire::viewMagnitude; }
    static bool iconGlyph(wchar_t glyph) { return glyph >= 0xE000 && glyph <= 0xF8FF; }
    static void set(Json& node, const wchar_t* key, std::wstring_view value) {
        node.SetNamedValue(key, Value::CreateStringValue(winrt::hstring(value)));
    }
    static void set(Json& node, const wchar_t* key, double value) {
        node.SetNamedValue(key, Value::CreateNumberValue(value));
    }
    // Checked before a part is added, so that a refused call leaves the view as it was.
    static void checkColor(std::wstring_view color) {
        require(color.empty() || wire::color(color).has_value(), "invalid color");
    }
    static void checkTone(std::wstring_view tone) {
        require(tone.empty() || tone == L"neutral" || tone == L"accent" || tone == L"warning" || tone == L"danger",
            "invalid tone");
    }
    static void tint(Json& node, std::wstring_view color) {
        if (!color.empty()) set(node, L"color", color);
    }
    Json add(const wchar_t* type) {
        require(depth_ < wire::viewDepth, "the view is nested too deeply");
        require(shared_->nodes < wire::viewNodes, "the view has too many parts");
        Json node;
        set(node, L"type", type);
        children_.Append(node);
        ++shared_->nodes;
        return node;
    }
    Json input(const wchar_t* type, std::wstring_view id, std::wstring_view label, bool disabled) {
        require(wire::buttonId(id), "invalid id");
        require(wire::itemText(label, wire::labelUnits), "invalid label");
        require(!shared_->ids.contains(std::wstring(id)), "two parts have the same id");
        auto node = add(type);
        shared_->ids.emplace(id);
        set(node, L"id", id);
        set(node, L"label", label);
        if (disabled) node.SetNamedValue(L"disabled", Value::CreateBooleanValue(true));
        return node;
    }
    View container(const wchar_t* type, std::wstring_view title) {
        require(title.empty() || wire::itemText(title, wire::labelUnits), "invalid group title");
        auto node = add(type);
        if (!title.empty()) set(node, L"title", title);
        List children;
        node.SetNamedValue(L"children", children);
        return View(shared_, children, depth_ + 1);
    }

    std::shared_ptr<Shared> shared_;
    List children_;
    int depth_;
};
}
