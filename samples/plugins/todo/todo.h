#pragma once
// The to-do lists: what is kept of them, what the panel and a widget draw, and what their parts do. One model for
// both; each has its own chosen row. A row is named by the number of its item, not by its place, so that a press
// that arrives after the list changed cannot reach another item. No window and no communication, and nothing of
// the items is logged.
#include "../notes/store.h"
#include "luardex_plugin.h"
#include <algorithm>
#include <array>
#include <set>
#include <vector>

namespace todo {
inline constexpr size_t itemLimit = 40; // Two full lists are still within the rows one view may hold.
// The ids of the widgets in plugin.json. Each is one list with its own file of that name.
inline constexpr std::array<std::wstring_view, 2> listIds{L"list", L"list2"};
inline constexpr std::array<std::wstring_view, 2> listNames{L"やること", L"やること 2"};
// The heights of the host's parts, taken generously: what does not fit in a widget is cut off.
inline constexpr int gap = 8, fieldHeight = 54, captionHeight = 20, rowHeight = 36, buttonHeight = 34;

struct Item {
    unsigned number = 0;
    std::wstring text;
    bool done = false;
};

class List {
public:
    List(const std::filesystem::path& folder, size_t index) : file_(folder, std::wstring(listIds[index])), index_(index) {}
    void keepIn(const std::filesystem::path& folder) { file_.keepIn(folder); }

    // Reads the file once. One that cannot be read is tried again at the next use and is not written over.
    bool ready() {
        if (read_) return true;
        const auto result = file_.load([this](const kept::JsonObject& content) { return take(content); });
        read_ = result != kept::Load::unavailable;
        if (result == kept::Load::setAside) aside_ = true;
        return read_;
    }
    bool readable() const { return read_; }
    std::wstring_view id() const { return listIds[index_]; }
    std::wstring_view name() const { return listNames[index_]; }
    bool hidingDone() const { return hide_; }
    const std::vector<Item>& items() const { return items_; }
    size_t open() const {
        return static_cast<size_t>(std::count_if(items_.begin(), items_.end(), [](const Item& item) { return !item.done; }));
    }
    // What the list shows, in its order.
    std::vector<const Item*> visible() const {
        std::vector<const Item*> shown;
        for (const auto& item : items_)
            if (!hide_ || !item.done) shown.push_back(&item);
        return shown;
    }
    const Item* find(unsigned number) const {
        for (const auto& item : items_)
            if (item.number == number) return &item;
        return nullptr;
    }

    // False when the list is full; then nothing changed.
    bool add(std::wstring_view text) {
        if (items_.size() >= itemLimit || next_ >= numberLimit) return false;
        items_.push_back({next_++, std::wstring(text), false});
        save();
        return true;
    }
    // False when the item is not there or is so already: a press that comes twice before the next drawing does not
    // undo itself.
    bool mark(unsigned number, bool done) {
        for (auto& item : items_)
            if (item.number == number && item.done != done) {
                item.done = done;
                save();
                return true;
            }
        return false;
    }
    bool remove(unsigned number) {
        if (!std::erase_if(items_, [number](const Item& item) { return item.number == number; })) return false;
        save();
        return true;
    }
    // Changes places with the item shown before or after it.
    bool move(unsigned number, bool up) {
        const auto shown = visible();
        for (size_t at = 0; at < shown.size(); ++at) {
            if (shown[at]->number != number) continue;
            if (up ? at == 0 : at + 1 == shown.size()) return false;
            const auto other = shown[up ? at - 1 : at + 1]->number;
            const auto place = [this](unsigned which) {
                return std::find_if(items_.begin(), items_.end(), [which](const Item& item) { return item.number == which; });
            };
            std::iter_swap(place(number), place(other));
            save();
            return true;
        }
        return false;
    }
    void hideDone(bool hide) {
        if (hide == hide_) return;
        hide_ = hide;
        save();
    }
    // Tries once more what could not be saved.
    void flush() {
        if (unsaved_) save();
    }
    std::wstring notice() const {
        if (!read_) return L"読み込めません。今は変えられません";
        if (unsaved_) return L"保存できませんでした";
        if (aside_) return L"壊れたファイルは別名で残しました";
        return {};
    }
    // The same in a few letters, for a widget too low for the sentence.
    std::wstring brief() const { return !read_ ? L"読込失敗" : unsaved_ ? L"未保存" : aside_ ? L"要確認" : L""; }

private:
    static constexpr unsigned numberLimit = 1000000000;

    bool take(const kept::JsonObject& content) {
        if (content.GetNamedNumber(L"version") != 1) return false;
        const double next = content.GetNamedNumber(L"next");
        const auto list = content.GetNamedArray(L"items");
        if (!luardex::wire::integral(next, 1, numberLimit) || list.Size() > itemLimit) return false;
        std::vector<Item> items;
        std::set<unsigned> numbers;
        for (const auto& value : list) {
            const auto one = value.GetObject();
            const double number = one.GetNamedNumber(L"id");
            Item item{0, std::wstring(one.GetNamedString(L"text")), one.GetNamedBoolean(L"done")};
            if (!luardex::wire::integral(number, 1, static_cast<int>(next) - 1) || item.text.empty() ||
                !luardex::wire::plainText(item.text, luardex::wire::textUnits)) return false;
            item.number = static_cast<unsigned>(number);
            if (!numbers.insert(item.number).second) return false;
            items.push_back(std::move(item));
        }
        hide_ = content.GetNamedBoolean(L"hideDone");
        next_ = static_cast<unsigned>(next);
        items_ = std::move(items);
        return true;
    }
    void save() {
        using winrt::Windows::Data::Json::JsonArray;
        using winrt::Windows::Data::Json::JsonValue;
        JsonArray list;
        for (const auto& item : items_) {
            kept::JsonObject one;
            one.SetNamedValue(L"id", JsonValue::CreateNumberValue(item.number));
            one.SetNamedValue(L"text", JsonValue::CreateStringValue(winrt::hstring(item.text)));
            one.SetNamedValue(L"done", JsonValue::CreateBooleanValue(item.done));
            list.Append(one);
        }
        kept::JsonObject content;
        content.SetNamedValue(L"version", JsonValue::CreateNumberValue(1));
        content.SetNamedValue(L"next", JsonValue::CreateNumberValue(next_));
        content.SetNamedValue(L"hideDone", JsonValue::CreateBooleanValue(hide_));
        content.SetNamedValue(L"items", list);
        unsaved_ = !file_.save(content);
    }

    kept::File file_;
    size_t index_;
    std::vector<Item> items_;
    unsigned next_ = 1;
    bool hide_ = false, read_ = false, unsaved_ = false, aside_ = false;
};

// What one screen remembers of one list.
struct Choice {
    unsigned chosen = 0;
    std::wstring refused; // Typed and not added, so that the field keeps it.
    // What the button for that did when it was last drawn: mark as done, or take the mark back. A press that comes
    // twice before the next drawing then does not undo itself, and the button keeps its id, and so the keyboard.
    bool marks = true;
};

// Which parts a widget of this room shows below the field. Buttons stand in columns as wide as their words allow.
struct Parts {
    bool field = false, count = false, list = false, hide = false;
    int columns = 1;
    int actions = 0; // Of done, remove, up and down, in this order.
    size_t rows = 0;
    bool said = true;  // "完了" at the end of a finished row; a narrow widget leaves it to the check mark.
};
inline Parts partsFor(luardex::Size room, int above, size_t shown) {
    Parts parts;
    int left = room.height - above;
    if (left < fieldHeight) return parts;
    parts.said = room.width >= 200;
    parts.field = true;
    left -= fieldHeight;
    parts.columns = room.width >= 240 ? 4 : room.width >= 116 ? 2 : 1;
    const int line = gap + buttonHeight, first = gap + captionHeight + rowHeight;
    if (!shown || left < first + line) { // No list without the button that marks an item as done.
        parts.count = left >= gap + 18;
        parts.hide = !shown && room.width >= 150 && left >= (parts.count ? gap + 18 : 0) + line;
        return parts;
    }
    parts.list = true;
    left -= first + line;
    parts.actions = std::min(parts.columns, 4);
    // The other buttons, a line at a time, then the switch, then more rows.
    while (parts.actions < 4 && left >= line) {
        parts.actions = std::min(4, parts.actions + parts.columns);
        left -= line;
    }
    if (room.width >= 150 && left >= line) {
        parts.hide = true;
        left -= line;
    }
    parts.rows = std::min({shown, static_cast<size_t>(6), static_cast<size_t>(1 + left / rowHeight)});
    return parts;
}

class Todo {
public:
    explicit Todo(const std::filesystem::path& folder) : lists_{List{folder, 0}, List{folder, 1}} {}

    // Both lists with all of their items; the panel scrolls.
    luardex::View panel() {
        luardex::View view;
        for (size_t index = 0; index < lists_.size(); ++index) {
            List& list = lists_[index];
            list.ready();
            auto group = view.group(list.name());
            Parts parts{true, false, false, true, 4, 4, 0};
            const size_t shown = list.visible().size();
            parts.list = shown > 0;
            parts.count = !parts.list;
            parts.rows = shown;
            draw(group, list, panel_[index], parts, notice(list, panel_[index]));
        }
        return view;
    }

    luardex::View widget(std::wstring_view id, luardex::Size room) {
        luardex::View view;
        const size_t index = indexOf(id);
        if (index == lists_.size()) return view;
        List& list = lists_[index];
        list.ready();
        Choice& choice = widget_[index];
        const auto words = notice(list, choice);
        const int above = words.empty() ? 0 : kept::textHeight(words, room.width) + gap;
        const Parts parts = partsFor(room, above, list.visible().size());
        if (!parts.field) { // Too low for the field.
            if (words.empty()) view.label(L"残り " + std::to_wstring(list.open()) + L" 件");
            else view.label(above - gap <= room.height ? words : list.notice().empty() ? L"満杯" : list.brief());
            return view;
        }
        draw(view, list, choice, parts, words);
        return view;
    }

    // True when the host should draw again.
    bool use(const luardex::Input& input) {
        const std::wstring_view id = input.id;
        const size_t dot = id.find(L'.');
        if (dot == std::wstring_view::npos) return false;
        const size_t index = indexOf(id.substr(0, dot));
        const bool onWidget = !input.widget.empty();
        // A widget changes its own list only.
        if (index == lists_.size() || (onWidget && input.widget != lists_[index].id())) return false;
        List& list = lists_[index];
        if (!list.ready()) return false;
        Choice& choice = (onWidget ? widget_ : panel_)[index];
        const auto part = id.substr(dot + 1);
        if (part == L"add") {
            if (!input.text || !input.committed) return false;
            auto text = kept::line(*input.text, luardex::wire::textUnits);
            const size_t begin = text.find_first_not_of(L" \u3000");
            if (begin == std::wstring::npos) { // An empty entry lets go of what could not be added.
                if (choice.refused.empty()) return false;
                choice.refused.clear();
                return true;
            }
            text = text.substr(begin, text.find_last_not_of(L" \u3000") - begin + 1);
            choice.refused = list.add(text) ? std::wstring{} : text;
            return true;
        }
        if (part == L"hide") {
            if (!input.on) return false;
            list.hideDone(*input.on);
            return true;
        }
        if (part == L"items") {
            const auto number = numberOf(input.item);
            if (!list.find(number)) return false;
            choice.chosen = number;
            return true;
        }
        if (part == L"done") return list.mark(choice.chosen, choice.marks);
        if (part == L"up" || part == L"down") return list.move(choice.chosen, part == L"up");
        if (part == L"remove") return list.remove(choice.chosen);
        return false;
    }

    // As File::keepIn.
    void keepIn(const std::filesystem::path& folder) {
        for (auto& list : lists_) list.keepIn(folder);
    }

    void flush() {
        for (auto& list : lists_) list.flush();
    }
    const List& list(size_t index) const { return lists_[index]; }

private:
    size_t indexOf(std::wstring_view id) const {
        for (size_t index = 0; index < lists_.size(); ++index)
            if (lists_[index].id() == id) return index;
        return lists_.size();
    }
    static unsigned numberOf(std::wstring_view row) {
        unsigned number = 0;
        if (row.size() < 2 || row.size() > 10 || row[0] != L'i') return 0;
        for (const wchar_t c : row.substr(1)) {
            if (c < L'0' || c > L'9') return 0;
            number = number * 10 + (c - L'0');
        }
        return number;
    }
    static std::wstring notice(const List& list, const Choice& choice) {
        if (const auto words = list.notice(); !words.empty()) return words;
        if (!choice.refused.empty() && list.items().size() >= itemLimit)
            return L"これ以上は加えられません（" + std::to_wstring(itemLimit) + L" 件まで）";
        return {};
    }

    static void draw(luardex::View& view, const List& list, Choice& choice, const Parts& parts,
        const std::wstring& words) {
        const auto named = [&](const wchar_t* part) { return std::wstring(list.id()) + L"." + part; };
        if (!words.empty()) view.label(words);
        view.field(named(L"add"), L"加える", choice.refused, L"入力して Enter", false, !list.readable());
        const auto shown = list.visible();
        const size_t open = list.open(), hidden = list.items().size() - shown.size();
        if (parts.count && list.readable()) { // Nothing is said about items that could not be read.
            if (list.items().empty()) view.label(L"何もありません");
            else if (shown.empty()) view.label(L"終わり " + std::to_wstring(hidden) + L" 件");
            else view.label(L"残り " + std::to_wstring(open) + L" 件");
        }
        const Item* chosen = list.find(choice.chosen);
        size_t at = shown.size();
        for (size_t index = 0; index < shown.size(); ++index)
            if (shown[index] == chosen) at = index;
        if (parts.list) {
            // The rows of a widget follow the chosen one, so that it can be moved further down.
            const size_t rows = std::min(parts.rows, shown.size());
            const size_t from = at < shown.size() && at >= rows ? at - rows + 1 : 0;
            std::vector<std::wstring> ids;
            for (size_t index = from; index < from + rows; ++index) ids.push_back(L"i" + std::to_wstring(shown[index]->number));
            std::vector<luardex::Row> entries;
            std::wstring_view selected;
            for (size_t index = from; index < from + rows; ++index) {
                const Item& item = *shown[index];
                entries.push_back({ids[index - from], item.text, item.done && parts.said ? L"完了" : L"", item.done ? L'\uE73A' : L'\uE739'});
                if (&item == chosen) selected = ids[index - from];
            }
            auto title = L"残り " + std::to_wstring(open) + L" 件";
            if (rows < shown.size()) title += L"（ほか " + std::to_wstring(shown.size() - rows) + L" 件）";
            view.list(named(L"items"), title, entries, selected);

            const bool off = selected.empty() || !list.readable();
            const bool finished = !off && chosen->done;
            choice.marks = !finished;
            auto line = view.row();
            int inLine = 0;
            for (int action = 0; action < parts.actions; ++action) {
                if (inLine == parts.columns) {
                    line = view.row();
                    inLine = 0;
                }
                if (action == 0) line.button(named(L"done"), finished ? L"戻す" : L"完了", 0, off);
                else if (action == 1) line.button(named(L"remove"), L"消す", 0, off);
                else if (action == 2) line.button(named(L"up"), L"上へ", 0, off || at == 0);
                else line.button(named(L"down"), L"下へ", 0, off || at + 1 == shown.size());
                ++inLine;
            }
        }
        if (parts.hide) view.toggle(named(L"hide"), L"終わりを隠す", list.hidingDone(), !list.readable());
    }

    std::array<List, 2> lists_;
    std::array<Choice, 2> panel_, widget_;
};
}
