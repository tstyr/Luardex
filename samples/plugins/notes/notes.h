#pragma once
// The memo sheets: what is kept of them, what the panel and a widget draw, and what typing changes. The panel and
// the widgets share one model, so that what is typed in one shows in the other. No window and no communication.
// A sheet is a fixed number of lines, as a field is one line: a line never moves, so what is typed cannot land on
// another one. What is typed goes to the files only; it is never logged.
#include "luardex_plugin.h"
#include "store.h"
#include <algorithm>
#include <array>

namespace notes {
inline constexpr size_t lineCount = 12;
// The ids of the widgets in plugin.json. Each is one sheet with its own file of that name.
inline constexpr std::array<std::wstring_view, 2> sheetIds{L"note", L"note2"};
inline constexpr std::array<std::wstring_view, 2> sheetNames{L"メモ", L"メモ 2"};
// The heights of the host's parts, taken generously: what does not fit in a widget is cut off.
inline constexpr int gap = 8, fieldHeight = 54;

// How many lines fit in this height.
inline size_t linesThatFit(int height) {
    return static_cast<size_t>(std::clamp((height + gap) / (fieldHeight + gap), 0, static_cast<int>(lineCount)));
}

class Sheet {
public:
    Sheet(const std::filesystem::path& folder, size_t index) : file_(folder, std::wstring(sheetIds[index])), index_(index) {}
    void keepIn(const std::filesystem::path& folder) { file_.keepIn(folder); }

    // Reads the file once. One that cannot be read is tried again at the next use and is not written over.
    bool ready() {
        if (read_) return true;
        const auto result = file_.load([this](const kept::JsonObject& content) { return take(content); });
        read_ = result != kept::Load::unavailable;
        if (result == kept::Load::setAside) aside_ = true;
        return read_;
    }
    const std::wstring& line(size_t at) const { return lines_[at]; }
    size_t written(size_t from = 0) const {
        size_t count = 0;
        for (size_t at = from; at < lineCount; ++at) count += !lines_[at].empty();
        return count;
    }
    // True when there is something else to draw.
    bool write(size_t at, std::wstring_view text) {
        if (at >= lineCount || !ready()) return false;
        auto next = kept::line(text);
        const bool changed = next != lines_[at];
        const bool failed = unsaved_;
        if (changed) lines_[at] = std::move(next);
        if (changed || unsaved_) save();
        return changed || failed != unsaved_;
    }
    // Tries once more what could not be saved.
    void flush() {
        if (unsaved_) save();
    }
    std::wstring notice() const {
        if (!read_) return L"読み込めません。今は書けません";
        if (unsaved_) return L"保存できませんでした";
        if (aside_) return L"壊れたファイルは別名で残しました";
        return {};
    }
    // The same in a few letters, for a widget too low for the sentence.
    std::wstring brief() const { return !read_ ? L"読込失敗" : unsaved_ ? L"未保存" : aside_ ? L"要確認" : L""; }
    std::wstring_view id() const { return sheetIds[index_]; }
    std::wstring_view name() const { return sheetNames[index_]; }

    // The field of one line. Its id names the sheet and the line.
    void field(luardex::View& view, size_t at) const {
        const auto id = std::wstring(sheetIds[index_]) + L"." + std::to_wstring(at);
        const auto label = at ? std::to_wstring(at + 1) + L" 行目" : std::wstring(sheetNames[index_]);
        // The text goes back as it came, so that the host never changes what is being typed.
        view.field(id, label, lines_[at], at ? L"" : L"ここに書くと自動で保存します", true, !read_);
    }

private:
    bool take(const kept::JsonObject& content) {
        if (content.GetNamedNumber(L"version") != 1) return false;
        const auto list = content.GetNamedArray(L"lines");
        if (list.Size() > lineCount) return false;
        std::array<std::wstring, lineCount> lines;
        for (uint32_t at = 0; at < list.Size(); ++at) {
            lines[at] = list.GetStringAt(at);
            if (!luardex::wire::plainText(lines[at], luardex::wire::fieldUnits)) return false;
        }
        lines_ = std::move(lines);
        return true;
    }
    void save() {
        using winrt::Windows::Data::Json::JsonArray;
        using winrt::Windows::Data::Json::JsonValue;
        size_t used = lineCount;
        while (used && lines_[used - 1].empty()) --used;
        JsonArray list;
        for (size_t at = 0; at < used; ++at) list.Append(JsonValue::CreateStringValue(winrt::hstring(lines_[at])));
        kept::JsonObject content;
        content.SetNamedValue(L"version", JsonValue::CreateNumberValue(1));
        content.SetNamedValue(L"lines", list);
        unsaved_ = !file_.save(content);
    }

    kept::File file_;
    size_t index_;
    std::array<std::wstring, lineCount> lines_;
    bool read_ = false, unsaved_ = false, aside_ = false;
};

class Notes {
public:
    explicit Notes(const std::filesystem::path& folder) : sheets_{Sheet{folder, 0}, Sheet{folder, 1}} {}

    // Both sheets with all of their lines; the panel scrolls.
    luardex::View panel() {
        luardex::View view;
        for (auto& sheet : sheets_) {
            sheet.ready();
            auto group = view.group(sheet.name());
            if (const auto notice = sheet.notice(); !notice.empty()) group.label(notice);
            for (size_t at = 0; at < lineCount; ++at) sheet.field(group, at);
        }
        return view;
    }

    // As many lines from the top as this room holds.
    luardex::View widget(std::wstring_view id, luardex::Size room) {
        luardex::View view;
        Sheet* sheet = find(id);
        if (!sheet) return view;
        sheet->ready();
        const auto notice = sheet->notice();
        const int above = notice.empty() ? 0 : kept::textHeight(notice, room.width) + gap;
        size_t lines = linesThatFit(room.height - above);
        if (!lines) { // Too low for a field.
            if (notice.empty()) view.label(std::wstring(sheet->name()) + L" " + std::to_wstring(sheet->written()) + L" 行");
            else view.label(kept::textHeight(notice, room.width) <= room.height ? notice : sheet->brief());
            return view;
        }
        std::wstring more;
        const auto rest = [&](size_t shown) {
            const size_t hidden = sheet->written(shown);
            return hidden ? L"ほかに " + std::to_wstring(hidden) + L" 行" : std::wstring{};
        };
        if (!rest(lines).empty()) {
            // Room for the words that say so, unless that would leave no line at all.
            const size_t fewer = linesThatFit(room.height - above - gap - kept::textHeight(rest(lines), room.width));
            if (fewer) {
                lines = fewer;
                more = rest(lines);
            }
        }
        if (!notice.empty()) view.label(notice);
        for (size_t at = 0; at < lines; ++at) sheet->field(view, at);
        if (!more.empty()) view.label(more);
        return view;
    }

    // True when the host should draw again.
    bool use(const luardex::Input& input) {
        const std::wstring_view id = input.id;
        const size_t dot = id.find(L'.');
        if (dot == std::wstring_view::npos || !input.text) return false;
        Sheet* sheet = find(id.substr(0, dot));
        // A widget writes on its own sheet only.
        if (!sheet || (!input.widget.empty() && input.widget != sheet->id())) return false;
        const auto number = id.substr(dot + 1);
        for (size_t at = 0; at < lineCount; ++at)
            if (number == std::to_wstring(at)) return sheet->write(at, *input.text);
        return false;
    }

    // As File::keepIn.
    void keepIn(const std::filesystem::path& folder) {
        for (auto& sheet : sheets_) sheet.keepIn(folder);
    }

    void flush() {
        for (auto& sheet : sheets_) sheet.flush();
    }

private:
    Sheet* find(std::wstring_view id) {
        for (auto& sheet : sheets_)
            if (sheet.id() == id) return &sheet;
        return nullptr;
    }
    std::array<Sheet, 2> sheets_;
};
}
