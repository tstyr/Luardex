#pragma once
// What the panel and the widget draw, and what their parts do. Each of the two is a Screen with its own words and
// its own results, so that what was searched in the panel does not stay on the desktop. No window here, and
// nothing is searched or opened here: those are handed in.
#include "luardex_plugin.h"
#include "opener.h"
#include "search.h"

// What the host has to be told after a part was used.
enum class Redraw {
    none, // Nothing changed.
    now,  // There is something to draw.
    later // A search has begun; its answer asks for the redraw.
};

// The ids of the parts.
inline constexpr std::wstring_view fieldId = L"q", listId = L"found", showId = L"show", openId = L"open";

// The words above the reasons: how the list was found, or what keeps it from being there.
inline std::wstring statusText(const Searcher::Shown& shown) {
    if (shown.searching) return progressText(shown);
    if (shown.unstarted) return L"検索を始められませんでした。Enter を押すと、もう一度試します";
    if (shown.impossible) return L"ファイル名に使えない文字（\\ / : * ? \" < > |）が含まれています";
    if (shown.answered) return sourceText(shown.answer);
    return L"ファイル名の一部を入力してください";
}
inline std::vector<std::wstring> reasonTexts(const Searcher::Shown& shown) {
    std::vector<std::wstring> reasons;
    if (shown.searching || !shown.answered) return reasons;
    const Answer& answer = shown.answer;
    const bool available = answer.fromEverything() || answer.fromIndex();
    for (auto reason : {everythingReason(answer.everything), indexReason(answer.index)})
        if (!reason.empty()) reasons.push_back(std::move(reason));
    if (!available) reasons.push_back(unavailableAdvice());
    else if (answer.items.empty()) reasons.push_back(L"該当するファイルやフォルダーはありません");
    return reasons;
}

// How many rows of the list fit in a widget with this much room for its parts, keeping some of it free below.
// The sizes are those of the host's parts, taken generously: what does not fit in a widget is cut off.
inline size_t widgetRows(luardex::Size room, const std::vector<std::wstring>& above) {
    constexpr int line = 18, gap = 8, field = line + 34, button = 34, row = 36, spare = 8;
    int used = field + (gap + button) + (gap + line) + spare; // The field, the two buttons and the list's label.
    const int across = std::max(1, room.width / 13); // Letters of one line, as if all of them were wide.
    for (const auto& text : above) used += gap + line * ((static_cast<int>(text.size()) + across - 1) / across);
    // A list of a widget draws six rows at most.
    return static_cast<size_t>(std::clamp((room.height - used) / row, 0, 6));
}

class Screen {
public:
    Screen(Searcher::Search search, Opener::Act act, const std::function<void()>& changed)
        : searcher_(std::move(search), changed), opener_(std::move(act), changed) {}

    // room: of a widget. Without it this is the panel, which scrolls and holds every result.
    luardex::View draw(std::optional<luardex::Size> room = {}) const {
        const auto shown = searcher_.shown(); // One moment of it, so that the parts agree.
        const auto notice = opener_.notice();
        std::vector<std::wstring> above{statusText(shown)};
        for (auto& reason : reasonTexts(shown)) above.push_back(std::move(reason));

        luardex::View view;
        // The text goes back as it came, so that the host never changes what is being typed.
        view.field(fieldId, L"ファイル名", typed_, L"名前の一部（空白で区切ると全部を含む）", true);
        for (const auto& text : above) view.label(cut(text, luardex::wire::textUnits));

        const size_t found = shown.answer.items.size();
        if (!found) return view;
        if (!notice.empty()) above.push_back(notice);
        const size_t count = room ? std::min(found, widgetRows(*room, above)) : found;
        if (!count) {
            view.label(L"一覧を出すにはウィジェットを大きくしてください");
            return view;
        }
        // Held here until list() has read them.
        std::vector<std::wstring> ids, titles, details;
        std::wstring_view chosen;
        for (size_t index = 0; index < count; ++index) {
            const Found& item = shown.answer.items[index];
            ids.push_back(rowId(shown.generation, index));
            titles.push_back(titleText(item));
            details.push_back(detailText(item));
        }
        std::vector<luardex::Row> rows;
        for (size_t index = 0; index < count; ++index) {
            const bool folder = shown.answer.items[index].directory;
            rows.push_back({ids[index], titles[index], details[index], folder ? L'\uE8B7' : L'\uE7C3'});
            if (ids[index] == selected_) chosen = ids[index];
        }
        // Above the list: in the panel they stay in sight however long it is. Off while a search is under way:
        // the list is still that of the one before, maybe for other words than those in the field.
        const bool off = chosen.empty() || shown.searching;
        auto buttons = view.row();
        buttons.button(showId, L"フォルダーで表示", 0, off).button(openId, L"開く", 0, off);
        if (!notice.empty()) view.label(notice);
        // The answers hold 50 at most, so there may be more than that.
        const auto total = std::to_wstring(found) + (found >= foundLimit ? L" 件以上" : L" 件");
        const auto title = count < found ? total + L"のうち " + std::to_wstring(count) + L" 件"
            : found >= foundLimit ? std::to_wstring(found) + L" 件まで表示" : total;
        view.list(listId, title, rows, chosen);
        return view;
    }

    Redraw use(const luardex::Input& input) {
        if (input.id == fieldId && input.text) {
            if (!luardex::wire::plainText(*input.text, luardex::wire::fieldUnits)) return Redraw::none;
            typed_ = *input.text;
            opener_.forget();
            searcher_.ask(typed_, input.committed); // Enter asks again for words that were answered.
            return searching() ? Redraw::later : Redraw::now;
        }
        if (input.id == listId) {
            if (!searcher_.pick(input.item)) return Redraw::none;
            selected_ = input.item;
            opener_.forget();
            return Redraw::now;
        }
        if (input.id == showId || input.id == openId) {
            // Only a row of the list as it is now has a path.
            const auto path = searcher_.pick(selected_);
            if (!path) return Redraw::none;
            // The buttons are off while a search is under way, but a widget may not have been drawn since it began.
            if (searching()) return Redraw::now;
            opener_.start(input.id == openId, *path);
            return Redraw::now;
        }
        return Redraw::none;
    }

    bool searching() const { return searcher_.shown().searching; }
    const Opener& opener() const { return opener_; }

private:
    std::wstring typed_, selected_;
    Searcher searcher_;
    Opener opener_;
};

// The two screens of the plugin: which of them what the host sends is for, and when the host is told to draw.
class Screens {
public:
    // redraw asks the host to draw again. startLate begins asking about once a second, and stopLate ends that.
    struct Host {
        std::function<void()> redraw, startLate, stopLate;
    };
    Screens(const Searcher::Search& search, const Opener::Act& act, const std::function<void()>& changed, Host host)
        : panel_(search, act, changed), widget_(search, act, changed), host_(std::move(host)) {}

    luardex::View panel() const { return panel_.draw(); }
    luardex::View widget(luardex::Size room) {
        if (!widget_.searching()) host_.stopLate(); // What is drawn now says so.
        return widget_.draw(room);
    }
    void widgetShown(bool shown) {
        if (!shown) host_.stopLate(); // Nothing runs for what is not on screen.
    }
    // A widget is drawn once a second at most, except right after it was used. A search that has just begun on it
    // is not drawn, so that a quick answer is; the late redraws say that one is still under way when it takes longer.
    void use(const luardex::Input& input) {
        const bool onWidget = !input.widget.empty();
        const Redraw redrawn = (onWidget ? widget_ : panel_).use(input);
        if (redrawn == Redraw::none) return;
        if (onWidget && redrawn == Redraw::later) host_.startLate();
        else host_.redraw();
    }

private:
    Screen panel_, widget_;
    Host host_;
};
