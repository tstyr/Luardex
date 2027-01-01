// The view a plugin describes: what the host accepts and refuses, what the SDK builds, and where parts go.
#include "../sdk/cpp/luardex_view.h"
#include "app/tool/settings_layout.h"
#include "plugins/plugin_typing.h"
#include "plugins/plugin_reason.h"
#include "plugins/plugin_state_text.h"
#include "plugins/plugin_view.h"
#include "plugins/widget_idle.h"
#include "plugins/widget_place.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

using namespace dx;
using winrt::Windows::Data::Json::JsonObject;

namespace {
void require(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what.c_str());
    std::exit(1);
}

// False for text Windows cannot read. It can also throw, as for a number too large for a double; the host
// reads plugin lines in a way that catches that (wire::parse).
bool read(const std::wstring& json, JsonObject& object) {
    try {
        return JsonObject::TryParse(json, object);
    } catch (const winrt::hresult_error&) {
        return false;
    }
}

std::optional<ViewNode> parse(const std::wstring& json, std::wstring* error = nullptr) {
    JsonObject object{nullptr};
    if (!read(json, object)) return std::nullopt;
    std::wstring reason;
    auto view = parsePluginView(object, reason);
    require(view.has_value() == reason.empty(), "a view comes with no error and a refusal with one");
    if (error) *error = reason;
    return view;
}
std::wstring column(const std::wstring& children) {
    return L"{\"view\":{\"type\":\"column\",\"children\":[" + children + L"]}}";
}
std::wstring repeated(const std::wstring& item, size_t count) {
    std::wstring result;
    for (size_t i = 0; i < count; ++i) result += (i ? L"," : L"") + item;
    return result;
}
std::wstring rows(size_t count) {
    std::wstring result;
    for (size_t i = 0; i < count; ++i)
        result += (i ? L"," : L"") + std::wstring(L"{\"id\":\"r") + std::to_wstring(i) + L"\",\"title\":\"row\"}";
    return result;
}

luardex::View everything() {
    luardex::View view;
    view.text(L"状態", L"title").label(L"補足").number(42.5, L"ms", L"#20C060").icon(L'\uE76E').badge(L"新着", L"accent")
        .separator().spacer(4).progress(0.25, L"CPU");
    auto row = view.row();
    row.button(L"refresh", L"更新", L'\uE72C').button(L"stop", L"停止", 0, true);
    auto card = view.card();
    card.toggle(L"mute", L"ミュート", true).slider(L"level", L"音量", 30, 0, 100, 5);
    view.group(L"ファイル").list(L"files", L"ファイル一覧", {{L"a", L"A.txt", L"1 KB", L'\uE8A5'}, {L"b", L"B.txt"}}, L"b");
    return view;
}

// The parts that came after the first ones.
luardex::View later() {
    luardex::View view;
    auto row = view.row();
    row.image(L"media.artwork", 96, L"アルバムアート").field(L"entry", L"新しい項目", L"牛乳", L"入力して Enter", true);
    view.image().field(L"note", L"メモ", {}, {}, false, true);
    std::vector<luardex::Cell> days(3);
    for (int day = 1; day <= 30; ++day) days.push_back({std::to_wstring(day), day == 9 ? L"accent" : L"", day == 9});
    view.card().grid(7, days).chart({0, 0.25, 1}, L"CPU", L"#20C060", 64).chart({1, 0});
    return view;
}

size_t count(const ViewNode& node) {
    size_t total = 1;
    for (const auto& child : node.children) total += count(child);
    return total;
}
const ViewNode* find(const ViewNode& node, std::wstring_view id) {
    if (node.id == id) return &node;
    for (const auto& child : node.children)
        if (const auto* found = find(child, id)) return found;
    return nullptr;
}

void checkRoundTrip() {
    const auto built = everything();
    const std::wstring text{built.result().Stringify()};
    require(winrt::to_string(text).size() < luardex::wire::lineBytes, "the sample view fits in one line");
    std::wstring error;
    const auto view = parse(text, &error);
    require(view.has_value(), "the host refused what the SDK built: " + winrt::to_string(error));
    require(view->type == ViewType::column && count(*view) == 17, "every part arrives");
    const auto* level = find(*view, L"level");
    require(level && level->type == ViewType::slider && level->value == 30 && level->minimum == 0 &&
        level->maximum == 100 && level->step == 5 && level->text == L"音量", "slider values");
    const auto* mute = find(*view, L"mute");
    require(mute && mute->on && !mute->disabled, "toggle value");
    const auto* stop = find(*view, L"stop");
    require(stop && stop->disabled, "disabled button");
    const auto* files = find(*view, L"files");
    require(files && files->entries.size() == 2 && files->selected == L"b" && files->entries[0].detail == L"1 KB" &&
        files->entries[0].glyph == 0xE8A5 && files->entries[1].detail.empty(), "list rows");
    require(view->children[2].color == RGB(0x20, 0xC0, 0x60) && view->children[0].style == ViewStyle::title &&
        view->children[4].tone == ViewTone::accent, "styles");
    require(parse(column(L""))->children.empty(), "an empty view");
    require(parse(column(L"{\"type\":\"text\",\"text\":\"a\",\"animation\":{\"x\":1}}")).has_value(),
        "a key this build does not know is skipped");
    const auto plain = parse(column(L"{\"type\":\"slider\",\"id\":\"s\",\"label\":\"l\",\"value\":1,\"min\":0,\"max\":10}"));
    require(plain && plain->children[0].step == 0.1, "the default step is a hundredth of the range");
}

ViewMetrics metrics();

void checkLaterParts() {
    std::wstring error;
    const auto view = parse(std::wstring(later().result().Stringify()), &error);
    require(view.has_value(), "the host refused a newer part of the SDK: " + winrt::to_string(error));
    const auto& art = view->children[0].children[0];
    require(art.type == ViewType::image && art.value == 96 && art.text == L"アルバムアート" && view->children[1].value == 48,
        "an image and its usual size");
    const auto* entry = find(*view, L"entry");
    require(entry && entry->type == ViewType::field && entry->text == L"新しい項目" && entry->typed == L"牛乳" &&
        entry->hint == L"入力して Enter" && entry->live && !entry->disabled, "a field");
    const auto* note = find(*view, L"note");
    require(note && note->typed.empty() && note->hint.empty() && !note->live && note->disabled, "a field without extras");
    require(viewPart(*view, L"entry") == entry, "a field takes input");
    const auto& card = view->children[3];
    const auto& month = card.children[0];
    require(month.columns == 7 && month.cells.size() == 33 && month.cells[0].text.empty() && month.cells[3].text == L"1" &&
        month.cells[11].tone == ViewTone::accent && month.cells[11].strong && !month.cells[12].strong, "the cells of a grid");
    const auto& chart = card.children[1];
    require(chart.points == std::vector<double>{0, 0.25, 1} && chart.text == L"CPU" && chart.value == 64 &&
        chart.color == RGB(0x20, 0xC0, 0x60) && card.children[2].value == 48 && !card.children[2].color, "a chart");

    for (const int width : {0, 10, 90, 320, 1200}) {
        const auto layout = layoutPluginView(*view, width, metrics());
        for (const auto& part : layout.parts)
            require(part.box.left >= 0 && part.box.right <= width && part.box.right >= part.box.left &&
                part.box.bottom <= layout.height && part.box.bottom >= part.box.top,
                "a newer part is inside the view at width " + std::to_string(width));
    }
    const auto sizes = metrics();
    const auto layout = layoutPluginView(*view, 320, sizes);
    const auto box = [&](const ViewNode& node) {
        for (const auto& part : layout.parts) if (part.node == &node) return part.box;
        require(false, "placed newer part");
        return RECT{};
    };
    const RECT square = box(art), typed = box(*entry), days = box(month), line = box(chart);
    require(square.right - square.left == 96 && square.bottom - square.top == 96, "an image is a square");
    require(typed.left == square.right + sizes.gap && typed.right == 320 &&
        typed.bottom - typed.top == sizes.caption + sizes.control, "a field takes what is left of a row");
    require(days.bottom - days.top == 5 * sizes.cell && days.right - days.left == 320 - 2 * sizes.cardPadding,
        "a grid has whole rows and the width of its place");
    require(line.bottom - line.top == sizes.caption + 64, "a chart has its height below its label");
    require(viewHit(layout, {(typed.left + typed.right) / 2, (typed.top + typed.bottom) / 2})->node == entry &&
        !viewHit(layout, {square.left + 1, square.top + 1}), "a point on a field and on an image");
    const auto narrow = layoutPluginView(parse(column(L"{\"type\":\"image\",\"source\":\"media.artwork\",\"size\":320}")).value(), 100, sizes);
    require(narrow.height == 100, "an image is no wider than its place");
    require(widgetPartsRoom(200, 64) == WidgetRoom{172, 36} && widgetPartsRoom(20, 0) == WidgetRoom{0, 0}, "the room of a widget");
    // Saved larger than the screen: the parts get the room of the size it is shown at.
    const RECT fitted = keepWidgetInside({400, 300}, {10, 10, 490, 490});
    require(widgetPartsRoom(fitted.right - fitted.left, fitted.bottom - fitted.top) == WidgetRoom{372, 272}, "a widget made to fit");
}

void checkLaterLimits() {
    const auto cells = [](size_t size) { return repeated(L"{\"text\":\"1\"}", size); };
    const auto grid = [&](size_t size, const std::wstring& columns = L"7") {
        return L"{\"type\":\"grid\",\"columns\":" + columns + L",\"cells\":[" + cells(size) + L"]}";
    };
    const auto chart = [](size_t size) { return L"{\"type\":\"chart\",\"values\":[" + repeated(L"0.5", size) + L"]}"; };
    const auto image = [](const std::wstring& more) { return L"{\"type\":\"image\",\"source\":\"media.artwork\"" + more + L"}"; };
    const auto field = [](const std::wstring& more) { return L"{\"type\":\"field\",\"id\":\"a\",\"label\":\"a\"" + more + L"}"; };
    const std::wstring value128(128, L'a'), hint64(64, L'a'), text32(32, L'a');
    for (const auto& part : {grid(0), grid(84), grid(12, L"1"), grid(12, L"12"), grid(84) + L"," + grid(84), chart(2), chart(120),
             image(L""), image(L",\"size\":16"), image(L",\"size\":320"), field(L""), field(L",\"value\":\"\""),
             field(L",\"value\":\"" + value128 + L"\""), field(L",\"placeholder\":\"" + hint64 + L"\""),
             L"{\"type\":\"grid\",\"columns\":1,\"cells\":[{\"text\":\"" + text32 + L"\"}]}",
             std::wstring(L"{\"type\":\"chart\",\"values\":[0,1],\"height\":160}")})
        require(parse(column(part)).has_value(), "refused: " + winrt::to_string(part));
    for (const auto& part : {grid(85), grid(1, L"0"), grid(1, L"13"), grid(1, L"1.5"), grid(84) + L"," + grid(84) + L"," + grid(1),
             chart(1), chart(121), image(L",\"size\":15"), image(L",\"size\":321"), image(L",\"size\":48.5"), image(L",\"label\":\"\""),
             std::wstring(L"{\"type\":\"image\"}"), std::wstring(L"{\"type\":\"image\",\"source\":\"C:/a.png\"}"),
             std::wstring(L"{\"type\":\"image\",\"source\":\"\"}"),
             field(L",\"value\":\"" + value128 + L"a\""), field(L",\"value\":\"a\\nb\""), field(L",\"value\":1"),
             field(L",\"placeholder\":\"" + hint64 + L"a\""), field(L",\"placeholder\":\"\""), field(L",\"live\":1"),
             std::wstring(L"{\"type\":\"field\",\"id\":\"a\"}"), std::wstring(L"{\"type\":\"field\",\"label\":\"a\"}"),
             field(L"") + L"," + field(L""),
             L"{\"type\":\"grid\",\"columns\":1,\"cells\":[{\"text\":\"" + text32 + L"a\"}]}",
             std::wstring(L"{\"type\":\"grid\",\"columns\":1,\"cells\":[{}]}"), std::wstring(L"{\"type\":\"grid\",\"columns\":1,\"cells\":[1]}"),
             std::wstring(L"{\"type\":\"grid\",\"columns\":1,\"cells\":[{\"text\":\"1\",\"tone\":\"loud\"}]}"),
             std::wstring(L"{\"type\":\"grid\",\"columns\":1,\"cells\":[{\"text\":\"1\",\"strong\":1}]}"),
             std::wstring(L"{\"type\":\"grid\",\"columns\":1}"),
             std::wstring(L"{\"type\":\"chart\",\"values\":[0,1.01]}"), std::wstring(L"{\"type\":\"chart\",\"values\":[0,-0.01]}"),
             std::wstring(L"{\"type\":\"chart\",\"values\":[0,\"1\"]}"), std::wstring(L"{\"type\":\"chart\"}"),
             std::wstring(L"{\"type\":\"chart\",\"values\":[0,1],\"height\":23}"),
             std::wstring(L"{\"type\":\"chart\",\"values\":[0,1],\"height\":161}"),
             std::wstring(L"{\"type\":\"chart\",\"values\":[0,1],\"color\":\"red\"}")}) {
        JsonObject object{nullptr};
        require(read(column(part), object), "test JSON: " + winrt::to_string(part));
        require(!parse(column(part)), "accepted: " + winrt::to_string(part));
    }

    // The SDK holds the same limits, and a call that is refused leaves the view as it was.
    const auto throws = [](const std::function<void(luardex::View&)>& build, const char* what) {
        luardex::View view;
        bool thrown = false;
        try {
            build(view);
        } catch (const std::invalid_argument&) {
            thrown = true;
        }
        require(thrown, std::string("the SDK accepted ") + what);
        require(parse(std::wstring(view.result().Stringify()))->children.empty(), std::string("something was left of ") + what);
    };
    throws([](auto& v) { v.image(L"file"); }, "an unknown image");
    throws([](auto& v) { v.image(L"media.artwork", 15); }, "a small image");
    throws([](auto& v) { v.image(L"media.artwork", 321); }, "a large image");
    throws([](auto& v) { v.field(L"a", L""); }, "a field without a label");
    throws([](auto& v) { v.field(L"a", L"a", std::wstring(129, L'a')); }, "a long value");
    throws([](auto& v) { v.field(L"a", L"a", L"a\nb"); }, "a value of two lines");
    throws([](auto& v) { v.field(L"a", L"a", {}, std::wstring(65, L'a')); }, "a long placeholder");
    throws([](auto& v) { v.grid(0, {{L"1"}}); }, "no columns");
    throws([](auto& v) { v.grid(13, {{L"1"}}); }, "13 columns");
    throws([](auto& v) { v.grid(7, std::vector<luardex::Cell>(85)); }, "85 cells");
    throws([](auto& v) { v.grid(7, {{std::wstring(33, L'a')}}); }, "a long cell");
    throws([](auto& v) { v.grid(7, {{L"1", L"loud"}}); }, "an unknown tone");
    throws([](auto& v) { v.chart({1}); }, "a chart of one value");
    throws([](auto& v) { v.chart(std::vector<double>(121)); }, "a chart of 121 values");
    throws([](auto& v) { v.chart({0, 1.5}); }, "a chart value above 1");
    throws([](auto& v) { v.chart({0, 1}, {}, {}, 200); }, "a tall chart");
    luardex::View full;
    full.grid(7, std::vector<luardex::Cell>(84)).grid(7, std::vector<luardex::Cell>(84));
    bool thrown = false;
    try {
        full.grid(7, {{L"1"}});
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    require(thrown && parse(std::wstring(full.result().Stringify())).has_value(), "168 cells in a view");

    // Images count wherever they are nested.
    const auto images = [&](size_t size) { return L"{\"type\":\"row\",\"children\":[" + repeated(image(L""), size) + L"]}"; };
    require(parse(column(images(4))) && parse(column(images(2) + L"," + image(L"") + L"," + image(L""))), "4 images in a view");
    require(!parse(column(images(5))) && !parse(column(images(4) + L"," + image(L""))), "5 images in a view");
    luardex::View pictures;
    pictures.row().image().image();
    pictures.card().image().image();
    thrown = false;
    try {
        pictures.column().image();
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    require(thrown && parse(std::wstring(pictures.result().Stringify())).has_value(), "the SDK stops at 4 images");
}

// A redraw by the plugin and what the user is typing.
void checkDrafts() {
    const auto drawn = [](std::wstring_view value) {
        luardex::View view;
        view.field(L"a", L"A", value).field(L"b", L"B", L"kept");
        return parse(std::wstring(view.result().Stringify())).value();
    };
    const auto shown = [](const ViewNode& root) { return viewPart(root, L"a")->typed; };
    ViewDrafts drafts;
    auto view = drawn(L"");
    auto& field = const_cast<ViewNode&>(*viewPart(view, L"a"));
    typeInField(field, drafts, L"ty");
    typeInField(field, drafts, L"typed");
    require(field.typed == L"typed" && drafts.size() == 1 && drafts.at(L"a").text == L"typed" && drafts.at(L"a").given.empty(),
        "typing is a draft over what the plugin gave");
    view = drawn(L"");
    keepViewDrafts(view, drafts, {});
    require(shown(view) == L"typed" && viewPart(view, L"b")->typed == L"kept", "a redraw keeps what was typed");
    view = drawn(L"offered");
    keepViewDrafts(view, drafts, L"a");
    require(shown(view) == L"typed" && drafts.at(L"a").given == L"offered", "also a new value while typing goes on");
    view = drawn(L"offered");
    keepViewDrafts(view, drafts, {});
    require(shown(view) == L"typed", "the same value again changes nothing");
    view = drawn(L"");
    keepViewDrafts(view, drafts, {});
    require(shown(view).empty() && drafts.empty(), "the plugin can clear a field that is not typed in");
    // A live field whose text the plugin gives back: the view looks the same then, and the draft has to learn it.
    view = drawn(L"");
    typeInField(const_cast<ViewNode&>(*viewPart(view, L"a")), drafts, L"abc");
    auto next = drawn(L"abc");
    require(!refreshView(view, next, drafts, L"a") && drafts.at(L"a").given == L"abc", "the same text given back changes nothing");
    next = drawn(L"");
    require(refreshView(view, next, drafts, {}) && shown(next).empty() && drafts.empty(), "a live field can be cleared");
    // One that never was given back is not cleared by the empty value it had all along.
    view = drawn(L"");
    typeInField(const_cast<ViewNode&>(*viewPart(view, L"a")), drafts, L"abc");
    next = drawn(L"");
    require(!refreshView(view, next, drafts, {}) && shown(next) == L"abc", "an unchanged empty value clears nothing");
    // Esc puts back what was there when typing began, over an echo the plugin has given since.
    next = drawn(L"abc");
    keepViewDrafts(next, drafts, L"a");
    typeInField(const_cast<ViewNode&>(*viewPart(next, L"a")), drafts, L"before");
    require(shown(next) == L"before", "typing can be taken back");
    next = drawn(L"before");
    keepViewDrafts(next, drafts, {});
    require(shown(next) == L"before" && drafts.empty(), "the plugin follows");
    drafts = {{L"gone", {L"x", L""}}};
    keepViewDrafts(view, drafts, L"gone");
    require(drafts.empty(), "a draft goes with its field");
}

void checkLiveTyping() {
    const auto told = [](const std::vector<PluginPanelInput>& inputs) {
        std::wstring all;
        for (const auto& input : inputs)
            all += input.id + (input.text ? L"=" + *input.text : std::wstring()) + (input.committed ? L"!" : L"") + L" ";
        return all;
    };
    const auto entry = [](std::wstring text) {
        PluginPanelInput input{L"a"};
        input.text = std::move(text);
        input.committed = true;
        return input;
    };
    LiveTyping live;
    require(!live.take() && live.field().empty() && told(live.before({L"go"})) == L"go ", "nothing waits");
    require(!live.typed(L"a", L"ab") && !live.typed(L"a", L"abc") && live.field() == L"a", "text waits for a pause");
    require(told(live.before({L"go"})) == L"a=abc go ", "a button pressed before the pause comes after the text");
    require(!live.take(), "the text is sent once");
    live.typed(L"a", L"abcd");
    require(told(live.before(entry(L"abcd"))) == L"a=abcd! " && !live.take(), "an entry replaces its own waiting text");
    live.typed(L"a", L"one");
    const auto other = live.typed(L"b", L"two");
    require(other && told({*other}) == L"a=one " && told({live.take().value()}) == L"b=two ", "another field sends the first one");
    live.typed(L"a", L"");
    const auto last = live.take();
    require(last && last->text == L"" && !last->committed, "an emptied field is told as it closes");
    live.typed(L"a", L"x");
    live.drop();
    require(!live.take(), "text taken back is not sent");

    // A view that goes away tells what still waits, but nothing that an input method is still composing.
    require(!live.leave(false) && !live.leave(true), "nothing waits as the view goes");
    live.typed(L"a", L"sent");
    auto left = live.leave(false);
    require(left && left->text == L"sent" && !left->committed && !live.leave(false), "what waits goes once");
    live.typed(L"a", L"done");
    live.composes();
    live.typed(L"a", L"donek");
    left = live.leave(true);
    require(left && left->text == L"done" && !live.take(), "only what was confirmed before the composition");
    live.composes();
    live.typed(L"a", L"k");
    require(!live.leave(true) && !live.take(), "nothing when all there is, is being composed");
    live.typed(L"a", L"done");
    live.composes();
    live.typed(L"a", L"donek");
    require(live.leave(false)->text == L"donek", "all of it once the composition is over");
    live.typed(L"a", L"one");
    live.composes();
    const auto first = live.typed(L"b", L"k");
    require(first && first->text == L"one" && !live.leave(true), "what one field confirmed is not given for another");
    // What is kept of a composition goes with what is sent or dropped: it is not told later.
    const auto keptAfter = [&](auto sendOrDrop) {
        live.typed(L"a", L"old");
        live.composes();
        sendOrDrop();
        const bool held = live.holdsText();
        live.typed(L"a", L"k");
        return live.leave(true).has_value() || held;
    };
    require(!keptAfter([&] { live.take(); }), "not after a send");
    require(!keptAfter([&] { live.drop(); }), "not after a drop");
    require(!keptAfter([&] { live.before({L"go"}); }), "not after another part was used");

    // The same order in the queue of what the process has not been sent yet.
    struct Waiting { PluginPanelInput input; bool here = true; };
    std::vector<Waiting> queue;
    const auto put = [&](PluginPanelInput input) {
        dropOvertaken(queue, input, [](const Waiting& each) { return each.here; });
        queue.push_back({std::move(input)});
    };
    const auto text = [](std::wstring value) {
        PluginPanelInput input{L"a"};
        input.text = std::move(value);
        return input;
    };
    const auto queued = [&] {
        std::vector<PluginPanelInput> inputs;
        for (const auto& each : queue) inputs.push_back(each.input);
        return told(inputs);
    };
    put(text(L"x"));
    put(text(L"xy"));
    put({L"go"});
    put(text(L"xyz"));
    put(text(L"new"));
    require(queued() == L"a=xy go a=new ", "text before a button stays before it");
    put(entry(L"done"));
    put(text(L"next"));
    require(queued() == L"a=xy go a=done! a=next ", "an entry is kept");
    queue.assign(1, {text(L"x"), false});
    put(text(L"y"));
    require(queued() == L"a=x a=y ", "another surface is left alone");
    queue.clear();
    put({L"s", 1.0});
    put({L"go"});
    put({L"s", 2.0});
    require(queued() == L"go s ", "a slider keeps its last value only");
}
void checkRefusals() {
    const wchar_t* parts[] = {
        L"1", L"null", L"[]", L"{}", L"{\"type\":1}", L"{\"type\":\"window\"}",
        L"{\"type\":\"text\"}", L"{\"type\":\"text\",\"text\":\"\"}", L"{\"type\":\"text\",\"text\":\"a\\nb\"}",
        L"{\"type\":\"text\",\"text\":\"a\",\"style\":\"huge\"}", L"{\"type\":\"text\",\"text\":\"a\",\"color\":\"red\"}",
        L"{\"type\":\"number\",\"value\":\"1\"}", L"{\"type\":\"number\",\"value\":1e999}",
        L"{\"type\":\"number\",\"value\":2000000000}",
        L"{\"type\":\"icon\",\"glyph\":\"A\"}", L"{\"type\":\"icon\"}",
        L"{\"type\":\"badge\",\"text\":\"a\",\"tone\":\"loud\"}",
        L"{\"type\":\"spacer\",\"size\":65}", L"{\"type\":\"spacer\",\"size\":-1}", L"{\"type\":\"spacer\",\"size\":1.5}",
        L"{\"type\":\"progress\",\"value\":1.5}", L"{\"type\":\"progress\"}",
        L"{\"type\":\"button\",\"label\":\"a\"}", L"{\"type\":\"button\",\"id\":\"A\",\"label\":\"a\"}",
        L"{\"type\":\"button\",\"id\":\"a\"}", L"{\"type\":\"button\",\"id\":\"a\",\"label\":\"a\",\"disabled\":1}",
        L"{\"type\":\"toggle\",\"id\":\"a\",\"label\":\"a\"}",
        L"{\"type\":\"toggle\",\"id\":\"a\",\"label\":\"a\",\"value\":\"on\"}",
        L"{\"type\":\"slider\",\"id\":\"a\",\"label\":\"a\",\"value\":0,\"min\":0,\"max\":0}",
        L"{\"type\":\"slider\",\"id\":\"a\",\"label\":\"a\",\"value\":2,\"min\":0,\"max\":1}",
        L"{\"type\":\"slider\",\"id\":\"a\",\"label\":\"a\",\"value\":0,\"min\":0,\"max\":1,\"step\":0}",
        L"{\"type\":\"slider\",\"id\":\"a\",\"label\":\"a\",\"value\":0,\"min\":0,\"max\":1,\"step\":2}",
        L"{\"type\":\"slider\",\"id\":\"a\",\"label\":\"a\",\"value\":0,\"min\":0,\"max\":100000,\"step\":1}",
        L"{\"type\":\"list\",\"id\":\"a\",\"label\":\"a\"}",
        L"{\"type\":\"list\",\"id\":\"a\",\"label\":\"a\",\"items\":[{\"id\":\"x\"}]}",
        L"{\"type\":\"list\",\"id\":\"a\",\"label\":\"a\",\"items\":[{\"id\":\"x\",\"title\":\"t\"},{\"id\":\"x\",\"title\":\"t\"}]}",
        L"{\"type\":\"list\",\"id\":\"a\",\"label\":\"a\",\"items\":[],\"selected\":\"x\"}",
        L"{\"type\":\"row\"}", L"{\"type\":\"row\",\"children\":{}}",
        L"{\"type\":\"group\",\"title\":1,\"children\":[]}"};
    for (const auto* part : parts) {
        JsonObject object{nullptr};
        require(read(column(part), object) || std::wstring_view(part).find(L"1e999") != std::wstring_view::npos,
            "test JSON: " + winrt::to_string(part));
        require(!parse(column(part)), "accepted: " + winrt::to_string(part));
    }
    require(!parse(L"{}") && !parse(L"{\"view\":[]}") && !parse(L"{\"items\":[]}"), "a result without a view");
    const std::wstring twice = L"{\"type\":\"button\",\"id\":\"a\",\"label\":\"a\"}";
    require(!parse(column(twice + L"," + twice)), "the same id twice");
}

void checkLimits() {
    const std::wstring text = L"{\"type\":\"separator\"}";
    require(parse(column(repeated(text, 63))).has_value() && !parse(column(repeated(text, 64))), "64 parts");
    const auto nested = [](int depth) {
        std::wstring inner = L"{\"type\":\"separator\"}";
        for (int i = 2; i < depth; ++i) inner = L"{\"type\":\"column\",\"children\":[" + inner + L"]}";
        return inner;
    };
    require(parse(column(nested(6))).has_value() && !parse(column(nested(7))), "a depth of 6");
    const auto list = [](const wchar_t* id, size_t size) {
        return std::wstring(L"{\"type\":\"list\",\"id\":\"") + id + L"\",\"label\":\"l\",\"items\":[" + rows(size) + L"]}";
    };
    require(parse(column(list(L"a", 50))).has_value() && !parse(column(list(L"a", 51))), "50 rows in a list");
    require(parse(column(list(L"a", 50) + L"," + list(L"b", 50))).has_value() &&
        !parse(column(list(L"a", 50) + L"," + list(L"b", 50) + L"," + list(L"c", 1))), "100 rows in a view");

    const auto throws = [](const std::function<void(luardex::View&)>& build, const char* what) {
        luardex::View view;
        try {
            build(view);
        } catch (const std::invalid_argument&) {
            return;
        }
        require(false, std::string("the SDK accepted ") + what);
    };
    throws([](auto& v) { for (int i = 0; i < 64; ++i) v.separator(); }, "too many parts");
    throws([](auto& v) { v.row().row().row().row().row().separator(); }, "too deep a view");
    throws([](auto& v) { v.button(L"a", L"a").toggle(L"a", L"b", false); }, "the same id twice");
    throws([](auto& v) { v.slider(L"a", L"a", 5, 0, 1); }, "a value outside the slider");
    throws([](auto& v) { v.progress(-0.1); }, "negative progress");
    throws([](auto& v) { v.text(L""); }, "empty text");
    throws([](auto& v) { v.list(L"a", L"a", {{L"x", L"t"}}, L"y"); }, "a choice outside the list");
    luardex::View kept;
    try {
        kept.text(L"a", {}, L"red");
    } catch (const std::invalid_argument&) {
    }
    require(parse(std::wstring(kept.result().Stringify()))->children.empty(), "a refused call adds nothing");
    luardex::View deep;
    deep.row().row().row().row().separator();
    require(parse(std::wstring(deep.result().Stringify())).has_value(), "the deepest view the SDK builds");
}

ViewMetrics metrics() {
    ViewMetrics result;
    result.measure = [](const ViewNode& node, int width) {
        const int wanted = 8 * static_cast<int>(node.text.size()) + 24;
        return SIZE{std::min(wanted, width), node.type == ViewType::button || node.type == ViewType::toggle ? 32 : 20};
    };
    return result;
}

bool overlaps(const RECT& a, const RECT& b) {
    RECT both;
    return IntersectRect(&both, &a, &b) != FALSE;
}

void checkLayout() {
    const auto view = parse(std::wstring(everything().result().Stringify()));
    require(view.has_value(), "layout view");
    for (const int width : {0, 10, 90, 320, 1200}) {
        const auto layout = layoutPluginView(*view, width, metrics());
        require(layout.parts.size() == 17 && layout.height == layout.parts[0].box.bottom, "every part is placed");
        for (const auto& part : layout.parts) {
            require(part.box.left >= 0 && part.box.right <= width && part.box.right >= part.box.left &&
                part.box.top >= 0 && part.box.bottom <= layout.height && part.box.bottom >= part.box.top,
                "a part is inside the view at width " + std::to_string(width));
        }
        for (size_t a = 0; a < layout.parts.size(); ++a) {
            for (size_t b = a + 1; b < layout.parts.size(); ++b) {
                const auto& first = layout.parts[a];
                const auto& second = layout.parts[b];
                if (viewContainer(first.node->type) || viewContainer(second.node->type)) continue;
                require(!overlaps(first.box, second.box), "parts do not overlap at width " + std::to_string(width));
            }
        }
    }
    const auto layout = layoutPluginView(*view, 320, metrics());
    const auto box = [&](std::wstring_view id) {
        for (const auto& part : layout.parts)
            if (part.node->id == id) return part.box;
        require(false, "placed part");
        return RECT{};
    };
    const RECT refresh = box(L"refresh"), stop = box(L"stop"), mute = box(L"mute");
    require(refresh.top == stop.top && refresh.right < stop.left, "a row places its parts side by side");
    require(mute.left == 12 && mute.right == 308, "a card pads what it holds");
    // A list is its label and then its rows, at most listRows of them.
    const RECT files = box(L"files");
    require(files.bottom - files.top == metrics().caption + 2 * metrics().listRow, "a list makes room for its label");
    { // An icon may be named for screen readers.
        const auto named = [](const std::wstring& label) {
            return parse(column(L"{\"type\":\"icon\",\"glyph\":\"\\uE76E\",\"label\":\"" + label + L"\"}"));
        };
        const auto icon = named(L"Computer");
        require(icon && icon->children[0].text == L"Computer", "an icon label");
        require(named(std::wstring(32, L'a')).has_value() && !named(std::wstring(33, L'a')), "32 characters of label");
        luardex::View built;
        built.icon(L'\uE76E', {}, L"Computer");
        const auto parsed = parse(std::wstring(built.result().Stringify()));
        require(parsed && parsed->children[0].text == L"Computer", "the SDK names an icon");
    }
    const auto middle = [](RECT r) { return POINT{(r.left + r.right) / 2, (r.top + r.bottom) / 2}; };
    const auto* hit = viewHit(layout, middle(refresh));
    require(hit && hit->node->id == L"refresh", "a point on a button");
    require(!viewHit(layout, middle(stop)) && !viewHit(layout, {-1, -1}), "a disabled button takes no input");
    require(viewHit(layout, middle(box(L"files")))->node->id == L"files", "a point on the list");

    ViewMetrics large = metrics();
    large.dpi = 192;
    const auto spaced = parse(column(L"{\"type\":\"spacer\",\"size\":10}"));
    require(layoutPluginView(*spaced, 100, large).height == 20, "a spacer follows the DPI");
}

// Damaged input must be refused or accepted, never crash.
void checkSliderSteps() {
    const auto slider = [](double minimum, double maximum, double value, double step) {
        ViewNode node;
        node.type = ViewType::slider;
        node.minimum = minimum, node.maximum = maximum, node.value = value, node.step = step;
        return node;
    };
    const auto offered = [&](const ViewNode& node) { return viewSliderValue(node, viewSliderPosition(node)); };
    require(viewSliderCount(slider(0, 100, 40, 5)) == 20 && offered(slider(0, 100, 40, 5)) == 40, "whole steps");
    const auto shifted = slider(5, 95, 15, 10);
    require(viewSliderPosition(shifted) == 1 && offered(shifted) == 15, "steps count from the minimum");
    const auto uneven = slider(0, 10, 10, 3);
    require(viewSliderCount(uneven) == 4 && offered(uneven) == 10 && viewSliderValue(uneven, 3) == 9, "the maximum is offered");
    require(viewSliderCount(slider(0, 1, 0, 0.1)) == 10, "a binary fraction adds no step");
    require(viewSliderValue(slider(-0.3, 0.3, 0, 0.1), 3) == 0, "zero stays zero");
    require(viewSliderValue(uneven, -1) == 0 && viewSliderValue(uneven, 99) == 10, "positions outside are clamped");
}

// The number beside a slider's label can be left out; nothing else about the slider changes.
void checkSliderValueShown() {
    luardex::View view;
    view.slider(L"a", L"a", 1, 0, 10).slider(L"b", L"b", 1, 0, 10, 0, false, false);
    const std::wstring text{view.result().Stringify()};
    const auto read = parse(text);
    require(read && read->children.size() == 2 && read->children[0].valueShown && !read->children[1].valueShown,
        "a slider with and without its number");
    require(text.find(L"showValue") == text.rfind(L"showValue") && text.find(L"showValue") != std::wstring::npos,
        "only the one without it says so");
    const std::wstring slider = L"{\"type\":\"slider\",\"id\":\"s\",\"label\":\"l\",\"value\":1,\"min\":0,\"max\":10";
    require(parse(column(slider + L",\"showValue\":true}"))->children[0].valueShown, "shown when asked");
    require(!parse(column(slider + L",\"showValue\":0}")), "showValue that is not true or false");
    const auto sizes = metrics();
    const auto placed = layoutPluginView(*read, 200, sizes);
    for (const size_t i : {size_t{1}, size_t{2}})
        require(placed.parts[i].box.bottom - placed.parts[i].box.top == sizes.caption + sizes.slider, "the same height");
}

// A grid may ask for taller rows. Without the key it is laid out as before, and what follows moves down with it.
void checkGridRowHeight() {
    const std::vector<luardex::Cell> cells(15, {L"1"}); // Three rows of seven, the last with one cell.
    const auto build = [&](int rowHeight) {
        luardex::View view;
        view.grid(7, cells, rowHeight).button(L"next", L"次");
        return std::wstring(view.result().Stringify());
    };
    require(build(0).find(L"rowHeight") == std::wstring::npos, "nothing is said of usual rows");
    const auto usual = parse(build(0)), tall = parse(build(40));
    require(usual && tall && usual->children[0].value == 0 && tall->children[0].value == 40, "the height of a row");
    for (const int dpi : {96, 144}) {
        auto sizes = metrics();
        sizes.dpi = dpi;
        const auto low = layoutPluginView(*usual, 200, sizes), high = layoutPluginView(*tall, 200, sizes);
        require(low.parts[1].box.bottom - low.parts[1].box.top == 3 * sizes.cell, "usual rows as before");
        require(high.parts[1].box.bottom - high.parts[1].box.top == 3 * MulDiv(40, dpi, 96), "taller rows");
        const RECT button = high.parts[2].box;
        require(button.top == high.parts[1].box.bottom + sizes.gap &&
            viewHit(high, {button.left + 1, button.top + 1}) == &high.parts[2], "what follows is under the grid");
    }
    for (const int wrong : {1, 25, 49}) {
        bool thrown = false;
        try {
            build(wrong);
        } catch (const std::exception&) {
            thrown = true;
        }
        require(thrown, "the SDK took a row of " + std::to_string(wrong));
    }
    const std::wstring grid = L"{\"type\":\"grid\",\"columns\":1,\"cells\":[],\"rowHeight\":";
    require(parse(column(grid + L"26}")) && parse(column(grid + L"48}")), "the lowest and the highest row");
    for (const auto* wrong : {L"0", L"25", L"49", L"30.5", L"\"30\""})
        require(!parse(column(grid + wrong + L"}")), "accepted a row of " + winrt::to_string(wrong));
    // A preview in plugin.json is laid out the same way.
    std::wstring error;
    const auto filled = parsePluginPreview(build(40), error);
    require(filled && layoutPluginView(*filled, 200, metrics()).height == 3 * 40 + metrics().gap + metrics().control,
        "a preview with taller rows");
}

void checkDamaged() {
    const std::wstring wholes[]{std::wstring(everything().result().Stringify()), std::wstring(later().result().Stringify())};
    unsigned seed = 7;
    const auto next = [&](size_t below) {
        seed = seed * 1103515245 + 12345;
        return static_cast<size_t>(seed >> 8) % below;
    };
    const std::wstring pieces = L"{}[],:\"0123456789-.truefalsnullidtypechildren";
    for (int round = 0; round < 40000; ++round) {
        std::wstring damaged = wholes[round % 2];
        for (size_t change = 0; change <= next(3); ++change) {
            const size_t at = next(damaged.size());
            if (next(2)) damaged[at] = pieces[next(pieces.size())];
            else damaged.erase(at, 1 + next(20));
            if (damaged.empty()) damaged = L"{}";
        }
        JsonObject object{nullptr};
        if (!read(damaged, object)) continue;
        std::wstring error;
        if (const auto view = parsePluginView(object, error)) layoutPluginView(*view, 300, metrics());
    }
}
}

// Where widgets go on the desktop.
void checkWidgetPlace() {
    using dx::freeWidgetSpot;
    using dx::keepWidgetInside;
    const SIZE work{1000, 600};
    const auto at = [&](SIZE size, const std::vector<RECT>& taken, LONG x, LONG y) {
        const POINT spot = freeWidgetSpot(work, size, taken);
        require(spot.x == x && spot.y == y, "widget spot " + std::to_string(spot.x) + "," + std::to_string(spot.y));
    };
    at({200, 100}, {}, 784, 16);                                     // Top right.
    at({200, 100}, {{784, 16, 984, 116}}, 784, 144);                 // Below the one there, a gap apart, in 16 steps.
    at({200, 100}, {{700, 0, 1000, 600}}, 352, 16);                  // Past a column that is full.
    at({200, 100}, {{0, 0, 1000, 600}}, 784, 16);                    // No room: the corner, overlapping.
    const auto inside = [&](RECT box, const RECT& expected) {
        const RECT kept = keepWidgetInside(work, box);
        require(EqualRect(&kept, &expected) != FALSE, "widget kept inside");
    };
    inside({10, 20, 210, 120}, {10, 20, 210, 120});
    inside({-50, -20, 150, 80}, {0, 0, 200, 100});
    inside({1900, 900, 2100, 1000}, {800, 500, 1000, 600});
    inside({0, 0, 1200, 700}, {0, 0, 1000, 600});                    // Larger than the screen.
}

// Places and sizes chosen on screen.
void checkWidgetGrid() {
    const SIZE work{1000, 600};
    const auto spot = [&](POINT wanted, LONG x, LONG y) {
        const POINT got = dx::snapWidgetSpot(work, {200, 100}, wanted);
        require(got.x == x && got.y == y, "snapped spot " + std::to_string(got.x) + "," + std::to_string(got.y));
    };
    spot({0, 0}, 0, 0);
    spot({23, 25}, 16, 32);
    spot({-40, -3}, 0, 0);
    spot({900, 599}, 800, 500);                                    // Kept inside, off the grid at the edge.
    const auto size = [&](SIZE wanted, SIZE room, LONG wide, LONG tall) {
        const SIZE got = dx::snapWidgetSize(wanted, room);
        require(got.cx == wide && got.cy == tall, "snapped size " + std::to_string(got.cx) + "," + std::to_string(got.cy));
    };
    size({239, 119}, work, 240, 112);
    size({10, 10}, work, 120, 48);
    size({2000, 2000}, work, 480, 480);
    size({400, 400}, {300, 90}, 300, 90);                          // No more than is left of the screen.
    size({400, 400}, {10, 10}, 120, 48);                           // Never under the smallest.
}

// The preview of a manifest: the same view, held to less, since it is drawn before the plugin has ever run.
void checkPreview() {
    const auto preview = [](const std::wstring& json) {
        std::wstring error;
        const auto view = parsePluginPreview(json, error);
        require(view.has_value() == error.empty(), "a preview comes with no error and a refusal with one");
        return error;
    };
    const std::wstring text = L"{\"type\":\"text\",\"text\":\"a\"}";
    require(preview(column(text)).empty(), "a small preview was refused");
    require(preview(column(repeated(text, pluginPreviewParts - 1))).empty(), "the most parts a preview may have");
    require(preview(column(repeated(text, pluginPreviewParts))).find(L"24") != std::wstring::npos, "too many parts");
    // Parts inside parts are counted too.
    require(!preview(column(L"{\"type\":\"row\",\"children\":[" + repeated(text, pluginPreviewParts - 1) + L"]}")).empty(),
        "too many parts, counted inside a row");
    const auto padded = [&](size_t units) {
        const auto start = column(text).substr(0, column(text).size() - 1) + L",\"note\":\"";
        return start + std::wstring(units - start.size() - 2, L'x') + L"\"}";
    };
    require(padded(pluginPreviewUnits).size() == pluginPreviewUnits && preview(padded(pluginPreviewUnits)).empty(),
        "the longest preview");
    require(!preview(padded(pluginPreviewUnits + 1)).empty(), "a preview that is too long");
    const std::wstring image = L"{\"type\":\"image\",\"source\":\"media.artwork\"}";
    // A view may show this one, so it is the preview that refuses it.
    require(preview(column(image)).find(L"cannot show an image") != std::wstring::npos, "a preview with an image");
    require(preview(column(L"{\"type\":\"row\",\"children\":[" + image + L"]}")).find(L"cannot show an image") !=
        std::wstring::npos, "a preview with an image inside a row");
    require(!preview(column(L"{\"type\":\"video\"}")).empty(), "a part that no view has");
    for (const auto* json : {L"", L"\"a text\"", L"[1]", L"null", L"{}", L"{\"view\":1}"})
        require(!preview(json).empty(), "something that is no view was taken for a preview");
}

// The permissions page shows a preview in a box as tall as its parts (settings_pane.cpp). It is shown whole, with
// its last part, not only as much as a small widget holds; only an absurdly tall one is cut, which the box says.
void checkPreviewHeight() {
    ViewMetrics sizes = metrics(); // In DIP, as the application sizes the parts.
    sizes.gap = 8, sizes.cardPadding = 12, sizes.caption = 19, sizes.control = 34, sizes.slider = 30;
    sizes.progress = 6, sizes.listRow = 36, sizes.cell = 26;
    const int pad = widgetPadding, most = dx::ui::settingsFrame::sampleTallest;
    const int inside = dx::ui::settingsFrame::sampleWidest - 2 * pad;
    const auto whole = [&](const std::wstring& json, const char* what) {
        std::wstring error;
        const auto view = parsePluginPreview(json, error);
        require(view.has_value(), std::string("preview height: a legal preview, ") + what + ": " + winrt::to_string(error));
        const auto layout = layoutPluginView(*view, inside, sizes);
        const int height = dx::ui::settingsSampleHeight(layout.height, pad, most);
        require(!dx::ui::settingsSampleCut(layout.height, pad, most) && height == layout.height + 2 * pad,
            std::string("preview height: shown whole, ") + what);
        for (const auto& part : layout.parts)
            require(part.box.bottom + 2 * pad <= height, std::string("preview height: every part is inside, ") + what);
        return layout.height;
    };
    const std::wstring chart = L"{\"type\":\"chart\",\"height\":160,\"values\":[0,1,0.5]}";
    const std::wstring cells = repeated(L"{\"text\":\"1\"}", 42);
    require(whole(column(chart + L"," + chart + L",{\"type\":\"grid\",\"columns\":7,\"cells\":[" + cells + L"]}," +
        L"{\"type\":\"button\",\"id\":\"b\",\"label\":\"b\"}"), "charts, a month and a button") > 320,
        "preview height: taller than a widget is at first");
    // Many rows: a grid of one column and lists in the parts that are left.
    const auto grid = [](size_t count) {
        return L"{\"type\":\"grid\",\"columns\":1,\"cells\":[" + repeated(L"{\"text\":\"\"}", count) + L"]}";
    };
    std::wstring lists;
    for (int i = 0; i < 22; ++i)
        lists += L",{\"type\":\"list\",\"id\":\"l" + std::to_wstring(i) + L"\",\"label\":\"l\",\"items\":[]}";
    whole(column(grid(84) + lists), "a tall grid and many lists");
    // Two such grids are more than the box holds.
    std::wstring error;
    const auto absurd = parsePluginPreview(column(grid(84) + L"," + grid(84) +
        lists.substr(0, lists.rfind(L",{\"type\""))), error);
    require(absurd.has_value(), "preview height: a legal preview, two tall grids: " + winrt::to_string(error));
    const int content = layoutPluginView(*absurd, inside, sizes).height;
    require(dx::ui::settingsSampleCut(content, pad, most) &&
        dx::ui::settingsSampleHeight(content, pad, most) == most, "preview height: an absurd one is cut, and known to be");
    // With the tallest rows one grid is enough to pass the limit: 82 rows are shown whole, 84 are cut.
    const auto tallest = [&](size_t count) {
        std::wstring error;
        const auto view = parsePluginPreview(column(L"{\"type\":\"grid\",\"columns\":1,\"rowHeight\":48,\"cells\":[" +
            repeated(L"{\"text\":\"\"}", count) + L"]}"), error);
        require(view.has_value(), "preview height: a legal preview, tallest rows: " + winrt::to_string(error));
        return layoutPluginView(*view, inside, sizes).height;
    };
    require(tallest(82) == 82 * 48 && !dx::ui::settingsSampleCut(tallest(82), pad, most),
        "preview height: tallest rows within the limit");
    require(tallest(84) == 84 * 48 && dx::ui::settingsSampleCut(tallest(84), pad, most) &&
        dx::ui::settingsSampleHeight(tallest(84), pad, most) == most, "preview height: tallest rows past the limit");
    // A list shows its first rows. Where rows are left out, a preview keeps a line to say how many.
    const auto rowsOf = [&](size_t count, int more) {
        std::wstring error;
        const auto view = parsePluginPreview(column(L"{\"type\":\"list\",\"id\":\"l\",\"label\":\"l\",\"items\":[" +
            rows(count) + L"]}"), error);
        require(view.has_value(), "preview height: a legal list: " + winrt::to_string(error));
        ViewMetrics with = sizes;
        with.listMore = more;
        return layoutPluginView(*view, inside, with).height;
    };
    require(rowsOf(8, 19) == rowsOf(8, 0) + 19 && rowsOf(8, 0) == rowsOf(6, 0), "preview height: a line for rows left out");
    require(rowsOf(6, 19) == rowsOf(6, 0), "preview height: no such line when every row is shown");
    static_assert(dx::ui::settingsFrame::sampleTallest * 500 / 100 * 130 / 100 < 32767,
        "at the largest scale the box is still one a window can be");
}

// What a stopped widget says, at every size a widget can be given. The widths of the text are those of the fonts
// taken generously: 12 and 14 to a Japanese character, and lines of 21.
void checkWidgetNotice() {
    const auto across = [](std::wstring_view text, int japanese, int other) {
        int width = 0;
        for (const wchar_t c : text) width += c >= 0x2000 ? japanese : other;
        return width;
    };
    const auto wide = [&](std::wstring_view text) { return across(text, 12, 7); };
    const int narrowest = widgetPartsRoom(120, 48).width;
    // Whatever a plugin stopped for has a few words of its own that fit the narrowest widget.
    for (int code = 0; code <= static_cast<int>(PluginError::capacity); ++code)
        for (const auto hold : {PluginHold::none, PluginHold::approval, PluginHold::missing, PluginHold::changed,
                 PluginHold::tooMany, PluginHold::budget, PluginHold::scene})
            for (int flags = 0; flags < 4; ++flags) {
                const auto brief = widgetShortReason(static_cast<PluginError>(code), hold, flags & 1, flags & 2);
                require(!brief.empty() && brief != widgetAct && wide(brief) <= narrowest,
                    "the few words for error " + std::to_string(code));
            }

    const std::wstring name = L"付箋メモ";
    struct Stop {
        bool recovering;
        PluginError code;
        PluginHold hold;
        bool byUser, limited;
        const wchar_t *reason, *brief;
    };
    using enum PluginError;
    const Stop stops[]{
        {false, manifest, PluginHold::approval, false, false, L"再承認が必要です。オフにしてからオンにしてください。",
            L"再承認が必要"},
        {false, manifest, PluginHold::changed, false, false,
            L"the manifest changed; verify the plugin and enable it again", L"内容が変更"},
        {false, manifest, PluginHold::missing, false, false, L"the plugin was not found in the plugins folder",
            L"見つかりません"},
        {false, capacity, PluginHold::tooMany, false, false, L"too many plugins are turned on", L"数の超過"},
        {false, none, PluginHold::budget, false, false, L"同時に動かせる数に達しているため、空くまで待っています。",
            L"空き待ち"},
        {false, none, PluginHold::scene, false, false, L"いまの場面が終わるまで休止しています。", L"休止中"},
        {false, capacity, PluginHold::none, false, false, L"the plugin exceeded its input queue budget", L"送りすぎ"},
        {false, none, PluginHold::none, true, false, L"停止中です。「再起動」で再開します。", L"停止中"},
        {false, exited, PluginHold::none, false, false, L"the plugin exited", L"異常終了"},
        {false, exited, PluginHold::none, false, true, L"the plugin exited", L"再開の上限"},
        {false, timeout, PluginHold::none, false, false, L"the plugin did not answer in time", L"応答なし"},
        {false, protocol, PluginHold::none, false, false,
            L"an error of the author's own that goes on for a good while, as some of them do", L"応答が不正"},
        {false, launch, PluginHold::none, false, false, L"the plugin could not be started (5)", L"起動失敗"},
        {false, unsupported, PluginHold::none, false, false, L"this app has nowhere to show the plugin", L"非対応"},
        {true, timeout, PluginHold::none, false, false, L"the plugin did not answer in time", L"応答なし"}};
    std::set<std::wstring> smallest;
    for (const auto& stop : stops) {
        const std::wstring brief = stop.brief;
        require(widgetShortReason(stop.code, stop.hold, stop.byUser, stop.limited) == brief,
            "the few words: " + winrt::to_string(brief));
        const auto message =
            widgetStopMessage(stop.recovering, stop.code, stop.hold, stop.byUser, stop.limited, stop.reason);
        const std::wstring state = message.substr(0, message.find(L'\n'));
        const std::wstring whole = describePluginReason(stop.reason);
        // At the restart limit, what to do goes before the reason, and is told in fewer words where there is
        // less room.
        const bool over = stop.limited && !stop.byUser && !stop.recovering && stop.hold == PluginHold::none;
        const bool approval = stop.hold == PluginHold::approval;
        const std::wstring advice = L"もう自動では再開しません。設定で再起動できます。";
        std::vector<std::wstring> bodies{whole};
        if (over) bodies = {advice + L"\n" + whole, advice, L"設定で再起動できます", L"設定で再起動"};
        if (approval) bodies = {whole, L"設定でオフ→オン", L"オフ→オン"};
        const auto known = [&](const std::wstring& body) {
            return std::find(bodies.begin(), bodies.end(), body) != bodies.end() || (!over && body == brief);
        };
        for (int w = 120; w <= 480; ++w)
            for (int h = 48; h <= 480; ++h) {
                const int width = widgetPartsRoom(w, h).width, height = std::max(0, widgetPartsRoom(w, h).height - 24);
                const auto high = [&](std::wstring_view text) { // Each line of the text wraps by itself.
                    int lines = 0;
                    for (size_t at = 0;;) {
                        const auto end = text.find(L'\n', at);
                        const auto line = text.substr(at, end == text.npos ? end : end - at);
                        lines += (across(line, 14, 8) + width - 1) / width;
                        if (end == text.npos) return 21 * lines;
                        at = end + 1;
                    }
                };
                const auto notice = widgetNotice(name, message, width, height, wide, high);
                const auto check = [&](bool ok, const char* what) {
                    if (ok) return; // The words are put together only for a failure: this runs a million times.
                    require(false, std::string(what) + " at " + std::to_string(w) + "x" + std::to_string(h) + ": " +
                        winrt::to_string(brief));
                };
                // The state is in the line at the top, and is not the part of it that is cut off.
                const bool named = notice.title.starts_with(name + L" · ");
                const std::wstring said = named ? notice.title.substr(name.size() + 3)
                                                : notice.title.substr(0, notice.title.find(L" · "));
                check(said == state || said == brief, "the state in the title");
                check(named ? wide(notice.title) <= width : wide(said) <= width, "the state in sight");
                // Under it a whole text or nothing: a sentence cut short loses what to do, which ends it.
                check(notice.body.empty() || known(notice.body), "a whole text");
                check(notice.body.empty() || high(notice.body) <= height, "a text that fits");
                // Why it stopped is told at every size, unless it is about to start again by itself.
                check(stop.recovering || said == brief || notice.body == brief || notice.body == whole, "why it stopped");
                check(!stop.recovering || said == widgetRecovering, "that it starts again");
                check(high(bodies.front()) > height || notice.body == bodies.front(), "the reason where there is room");
                // Where the shortest of them fits, that it can be started again is there to read.
                check(!over || high(bodies.back()) > height || across(bodies.back(), 14, 8) > width ||
                    notice.body.find(L"再起動") != std::wstring::npos, "that it can be started again");
                check(!over || said == widgetShortReason(stop.code, stop.hold, stop.byUser, stop.limited),
                    "that the limit was reached");
                check(!approval || said == brief, "that reapproval is needed");
                check(!approval || high(bodies.back()) > height ||
                    (notice.body.find(L"オフ") != std::wstring::npos && notice.body.find(L"オン") != std::wstring::npos),
                    "how to approve the plugin again when an instruction fits");
                if (w == 120 && h == 48 && !stop.recovering) smallest.insert(notice.title);
            }
    }
    require(smallest.size() == std::size(stops) - 1, "each stop reads differently in the smallest widget");
    // At the sizes a widget is often given: the limit at the top, and what to do under it.
    const auto limited = widgetStopMessage(false, exited, PluginHold::none, false, true, L"the plugin exited");
    const auto seen = [&](int w, int h) {
        const int width = widgetPartsRoom(w, h).width, height = std::max(0, widgetPartsRoom(w, h).height - 24);
        return widgetNotice(name, limited, width, height, wide,
            [&](std::wstring_view text) { return 21 * ((across(text, 14, 8) + width - 1) / width); });
    };
    require(seen(240, 80).title == name + L" · 再開の上限" && seen(240, 80).body == L"設定で再起動できます",
        "the limit at 240x80");
    require(seen(120, 80).body == L"設定で再起動", "the limit at 120x80");
    require(seen(120, 48).title == L"再開の上限 · " + name && seen(120, 48).body.empty(), "the limit at 120x48");
    // A reason in the plugin's own words is not taken for more than one text.
    require(widgetStopMessage(false, protocol, PluginHold::none, false, false, L"a\fb").find(L'\f') ==
        std::wstring::npos, "a form feed in a reason");
    const auto loading = widgetNotice(name, L"読み込み中…", 212, 60, [](std::wstring_view) { return 0; },
        [](std::wstring_view) { return 21; });
    require(loading.title == name && loading.body == L"読み込み中…", "a widget that is loading as before");
}

// A saved place of a widget, and the line about a plugin on the settings page, where no folder holds the plugin.
void checkPluginGone() {
    std::vector<PluginManifestResult> found(3);
    found[0].manifest.emplace();
    found[0].manifest->id = L"test.here";
    found[1].error = L"plugin.json not found";
    found[1].folder = L"test.broken";
    require(!pluginNotFound(found, L"test.here"), "a plugin that is there");
    require(pluginNotFound(found, L"test.gone") && pluginNotFound({}, L"test.here"), "a plugin that is not there");
    require(pluginNotFound(found, L"test.broken"), "a folder whose plugin.json cannot be read");

    PluginStatus status;
    status.id = L"test.gone";
    status.state = PluginState::failed;
    status.hold = PluginHold::missing;
    status.phase = L"validate";
    status.error = L"the plugin was not found in the plugins folder";
    const auto gone = describePluginRow(true, false, L"", &status, false);
    require(gone.gone && gone.line == L"見つかりません: 使えるプラグインのフォルダーがありません。オフにできます。",
        "the line of a plugin that is gone");
    require(describePluginRow(true, false, L"", &status, true).line ==
        gone.line + L"ウィジェットの配置は残ります。", "that its places are kept");
    // Back since the host looked: it is listed, and can be started again.
    const auto back = describePluginRow(true, true, L"", &status, true);
    require(!back.gone && back.line == L"停止しました: 使えるプラグインのフォルダーが見つかりません。",
        "a folder that is back");
    // Not listed any more while it still runs.
    status.state = PluginState::running;
    status.hold = PluginHold::none;
    status.error.clear();
    const auto running = describePluginRow(true, false, L"", &status, false);
    require(!running.gone && running.line == L"実行中", "one that still runs");
    require(describePluginRow(false, true, L"", nullptr, false).line == L"無効" &&
        describePluginRow(true, true, L"", nullptr, false).line == L"起動中", "off and starting");
    // Waiting is told apart from running, from what the user stopped and from a failure.
    status.state = PluginState::idle;
    const auto waiting = describePluginRow(true, true, L"", &status, false);
    require(waiting.line == L"待機中 (オンデマンド)" && !waiting.stopped && !waiting.limited && !waiting.gone,
        "one that nothing needs");
    for (const auto hold : {PluginHold::budget, PluginHold::scene}) {
        status.hold = hold;
        status.error = describePluginWait(hold);
        const auto held = describePluginRow(true, true, L"", &status, false);
        require(held.line == (hold == PluginHold::budget ? L"待機中 (空き待ち): " : L"休止中: ") + status.error &&
            !held.stopped && !held.limited && !held.gone, "one that waits for a place or for the end of a scene");
        const auto message = widgetStopMessage(false, PluginError::none, hold, false, false, status.error);
        require(message.starts_with(hold == PluginHold::budget ? L"待機中\n" : L"休止中\n"), "a widget says the same");
    }
    status.hold = PluginHold::none;
    status.state = PluginState::failed;
    status.phase = pluginStoppedPhase;
    require(describePluginRow(true, true, L"", &status, false).line == L"停止中（再起動で再開します）", "stopped by the user");
    require(describePluginRow(true, true, L"", &status, false, true).line == L"Stopped (Restart starts it again)" &&
        describePluginRow(false, true, L"", nullptr, false, true).line == L"Off", "the state in English");
}

// A placed widget whose declaration cannot be read for a while, such as with its folder away: what it is asked
// for, and when the manifests are read again.
void checkUnreadWidget() {
    struct Placed { PluginWidgetRequest request; bool hidden{}; uint64_t sent{}, reflected{}; };
    const std::wstring plugin = L"test.here", widget = L"note";
    const auto room = widgetPartsRoom(200, 80), smaller = widgetPartsRoom(180, 60);
    const std::vector<PluginValue> saved{std::wstring(L"changed"), true};
    const auto ask = [](std::vector<std::unique_ptr<Placed>>& desk) {
        return askedWidgets<PluginWidgetRequest>(desk);
    };
    std::vector<std::unique_ptr<Placed>> desk;
    desk.push_back(std::make_unique<Placed>());
    auto& request = desk.front()->request;

    placeRequest(request, plugin, widget, std::nullopt, room);
    require(ask(desk).empty(), "one that never had a declaration asks for nothing");
    placeRequest(request, plugin, widget, saved, room);
    require(ask(desk) == std::vector<PluginWidgetRequest>{{plugin, widget, saved, room}},
        "with its declaration, the saved settings");
    placeRequest(request, plugin, widget, std::nullopt, room);
    require(ask(desk) == std::vector<PluginWidgetRequest>{{plugin, widget, saved, room}},
        "while it cannot be read, the settings it had and not the defaults");
    placeRequest(request, plugin, widget, std::nullopt, smaller);
    require(ask(desk) == std::vector<PluginWidgetRequest>{{plugin, widget, saved, smaller}},
        "in the room it has then");
    placeRequest(request, plugin, widget, std::vector<PluginValue>{}, room);
    require(ask(desk) == std::vector<PluginWidgetRequest>{{plugin, widget, {}, room}},
        "a declaration without settings is one");

    const auto status = [&](PluginState state, uint64_t generation, PluginHold hold = PluginHold::none) {
        PluginStatus each;
        each.id = plugin;
        each.state = state;
        each.generation = generation;
        each.hold = hold;
        return std::vector<PluginStatus>{each};
    };
    const auto missing = status(PluginState::failed, 1, PluginHold::missing);
    require(pluginFoundSince(missing, status(PluginState::running, 2), plugin), "started again and running");
    require(pluginFoundSince(missing, status(PluginState::idle, 2), plugin), "waiting to be used");
    require(pluginFoundSince(missing, status(PluginState::recovering, 2), plugin), "stopped on its own");
    require(pluginFoundSince(missing, status(PluginState::failed, 2, PluginHold::approval), plugin),
        "found and to be approved again");
    require(pluginFoundSince(missing, status(PluginState::failed, 2, PluginHold::changed), plugin),
        "found with another manifest");
    require(pluginFoundSince({}, status(PluginState::running, 1), plugin), "first heard of");
    require(!pluginFoundSince(missing, missing, plugin), "nothing new");
    require(!pluginFoundSince(status(PluginState::running, 2), status(PluginState::running, 2), plugin),
        "still running");
    require(!pluginFoundSince(missing, status(PluginState::starting, 2), plugin), "not looked for yet");
    require(!pluginFoundSince(status(PluginState::starting, 2), status(PluginState::failed, 2, PluginHold::missing),
        plugin), "looked for and not there");
    require(!pluginFoundSince(missing, status(PluginState::failed, 2, PluginHold::tooMany), plugin),
        "one too many is not looked for");
    require(!pluginFoundSince(missing, status(PluginState::running, 2), L"test.gone"), "news of another plugin");
}

void checkCrossVersionCompatibility() {
    struct LegacyCase {
        const char* name;
        const wchar_t* json;
        bool hasImage;
    };
    const LegacyCase legacyCases[]{
        {"minimal text", LR"({"view":{"type":"text","text":"14:05"}})", false},
        {"alpha.8 clock", LR"({"view":{"type":"column","children":[)"
            LR"({"type":"row","children":[{"type":"text","text":"14:05","style":"title"}]},)"
            LR"({"type":"label","text":"2026年12月25日"}]}})", false},
        {"alpha.8 pomodoro", LR"({"view":{"type":"column","children":[)"
            LR"({"type":"row","children":[{"type":"text","text":"作業","style":"strong"},)"
            LR"({"type":"spacer"},{"type":"badge","text":"停止中"}]},)"
            LR"({"type":"text","text":"24:59","style":"title"},)"
            LR"({"type":"progress","value":0.1},)"
            LR"({"type":"row","children":[{"type":"button","id":"toggle","label":"開始"},)"
            LR"({"type":"button","id":"reset","label":"最初から"},)"
            LR"({"type":"button","id":"skip","label":"次へ"}]},)"
            LR"({"type":"label","text":"終えた作業 0 回"}]}})", false},
        {"alpha.8 hydration", LR"({"view":{"type":"column","children":[)"
            LR"({"type":"icon","glyph":"\uEB42"},)"
            LR"({"type":"progress","value":0.375},)"
            LR"({"type":"row","children":[{"type":"button","id":"minus","label":"戻す"},)"
            LR"({"type":"button","id":"plus","label":"1 杯飲んだ"}]},)"
            LR"({"type":"slider","id":"goal","label":"目標（杯）","value":8,"min":4,"max":16}]}})", false},
        {"sdk-0.10 media", LR"({"view":{"type":"column","children":[)"
            LR"({"type":"image","source":"media.artwork"},)"
            LR"({"type":"slider","id":"seek","label":"1:23 / 3:45","value":83,"min":0,"max":225},)"
            LR"({"type":"button","id":"toggle","label":"停止"}]}})", true},
        {"sdk-0.10 calendar grid", LR"({"view":{"type":"grid","columns":7,"cells":[)"
            LR"({"text":"日"},{"text":"月"},{"text":"火"},{"text":"水"},{"text":"木"},{"text":"金"},{"text":"土"},)"
            LR"({"text":"1"},{"text":"2"},{"text":"3"},{"text":"4"},{"text":"5"},{"text":"6"},{"text":"7"}]}})", false},
        {"sdk-0.10 monitor chart", LR"({"view":{"type":"chart","values":[0.2,0.8]}})", false},
    };
    for (const auto& each : legacyCases) {
        std::wstring error;
        const auto view = parse(each.json, &error);
        require(view.has_value(), std::string("legacy view refused: ") + each.name + ": " + winrt::to_string(error));
        if (!each.hasImage) {
            std::wstring previewError;
            require(parsePluginPreview(each.json, previewError).has_value(),
                std::string("legacy preview refused: ") + each.name + ": " + winrt::to_string(previewError));
        }
        if (std::string_view(each.name) == "alpha.8 hydration") {
            const auto* goal = find(*view, L"goal");
            require(goal && goal->valueShown && std::abs(goal->step - 0.12) < 1e-9, "legacy slider defaults");
        } else if (std::string_view(each.name) == "sdk-0.10 media") {
            const auto* seek = find(*view, L"seek");
            require(view->children[0].value == 48 && seek && seek->valueShown, "legacy media defaults");
        } else if (std::string_view(each.name) == "sdk-0.10 calendar grid") {
            require(view->value == 0, "legacy grid rowHeight defaults to 0");
        } else if (std::string_view(each.name) == "sdk-0.10 monitor chart") {
            require(view->value == 48 && !view->color, "legacy chart defaults");
        }
        for (const auto& [w, h] : {std::pair{120, 48}, std::pair{160, 80}, std::pair{240, 112},
                 std::pair{260, 230}, std::pair{320, 280}, std::pair{480, 480}}) {
            const auto room = widgetPartsRoom(w, h);
            for (const int dpi : {96, 120, 168}) {
                auto sizes = metrics();
                sizes.dpi = dpi;
                const int across = MulDiv(room.width, dpi, 96);
                const auto layout = layoutPluginView(*view, across, sizes);
                require(layout.height >= 0, std::string("legacy layout height: ") + each.name);
                if (std::string_view(each.name) == "sdk-0.10 calendar grid")
                    require(layout.parts[0].box.bottom - layout.parts[0].box.top == 2 * sizes.cell,
                        "legacy grid uses default row height");
                for (size_t a = 0; a < layout.parts.size(); ++a) {
                    const auto& first = layout.parts[a];
                    require(first.box.left >= 0 && first.box.right <= across && first.box.left <= first.box.right &&
                        first.box.top >= 0 && first.box.bottom <= layout.height && first.box.top <= first.box.bottom,
                        std::string("legacy part out of bounds: ") + each.name);
                    if (viewInteractive(first.node->type) && !first.node->disabled &&
                        first.box.right > first.box.left && first.box.bottom > first.box.top) {
                        const POINT mid{(first.box.left + first.box.right) / 2, (first.box.top + first.box.bottom) / 2};
                        const auto* hit = viewHit(layout, mid);
                        require(hit && hit->node == first.node, std::string("legacy part hit test: ") + each.name);
                    }
                    if (viewContainer(first.node->type)) continue;
                    for (size_t b = a + 1; b < layout.parts.size(); ++b) {
                        const auto& second = layout.parts[b];
                        if (viewContainer(second.node->type)) continue;
                        require(!overlaps(first.box, second.box), std::string("legacy parts overlap: ") + each.name);
                    }
                }
            }
        }
    }

    // Low re-approval and manifest-changed notices across widget sizes (PR #466 / PR #550).
    const auto across = [](std::wstring_view text, int japanese, int other) {
        int width = 0;
        for (const wchar_t c : text) width += c >= 0x2000 ? japanese : other;
        return width;
    };
    const auto wide = [&](std::wstring_view text) { return across(text, 12, 7); };
    const auto noticeAt = [&](std::wstring_view message, int w, int h) {
        const int width = widgetPartsRoom(w, h).width;
        const int height = std::max(0, widgetPartsRoom(w, h).height - 24);
        const auto high = [across, width](std::wstring_view text) {
            int lines = 0;
            for (size_t at = 0;;) {
                const auto end = text.find(L'\n', at);
                const auto line = text.substr(at, end == text.npos ? end : end - at);
                lines += (across(line, 14, 8) + width - 1) / std::max(1, width);
                if (end == text.npos) return 21 * lines;
                at = end + 1;
            }
        };
        return std::pair{widgetNotice(L"付箋メモ", message, width, height, wide, high),
            std::pair{high, height}};
    };
    const auto approvalMsg = widgetStopMessage(false, PluginError::manifest, PluginHold::approval, false, false,
        L"再承認が必要です。オフにしてからオンにしてください。");
    {
        const auto [n120x48, _1] = noticeAt(approvalMsg, 120, 48);
        require(n120x48.title == L"再承認が必要 · 付箋メモ" && n120x48.body.empty(), "re-approval at 120x48");
        const auto [n120x80, _2] = noticeAt(approvalMsg, 120, 80);
        require(n120x80.title.find(L"再承認が必要") != std::wstring::npos && n120x80.body == L"オフ→オン",
            "re-approval at 120x80");
        const auto [n240x80, _3] = noticeAt(approvalMsg, 240, 80);
        require(n240x80.title == L"付箋メモ · 再承認が必要" && n240x80.body == L"設定でオフ→オン",
            "re-approval at 240x80");
        for (const auto& [w, h] : {std::pair{320, 280}, std::pair{480, 480}}) {
            const auto [n, _4] = noticeAt(approvalMsg, w, h);
            require(n.title == L"付箋メモ · 再承認が必要" &&
                n.body == L"再承認が必要です。オフにしてからオンにしてください。", "re-approval at large size");
        }
    }
    const auto changedMsg = widgetStopMessage(false, PluginError::manifest, PluginHold::changed, false, false,
        L"the manifest changed; verify the plugin and enable it again");
    for (const auto& [w, h] : {std::pair{120, 48}, std::pair{240, 80}, std::pair{320, 280}}) {
        const auto [n, fit] = noticeAt(changedMsg, w, h);
        require(n.title.find(L"付箋メモ") != std::wstring::npos &&
            (n.body.empty() || fit.first(n.body) <= fit.second), "manifest-changed notice fits");
    }

    // Unknown future keys are skipped, and stripping showValue/rowHeight stays valid.
    const std::wstring withExtras =
        LR"({"view":{"type":"column","children":[)"
        LR"({"type":"slider","id":"s","label":"l","value":1,"min":0,"max":10,"showValue":false,"futureOption":{"a":1}},)"
        LR"({"type":"grid","columns":2,"rowHeight":40,"futureGrid":true,"cells":[{"text":"1"},{"text":"2"}]}]}})";
    std::wstring error;
    const auto current = parse(withExtras, &error);
    require(current.has_value() && !current->children[0].valueShown && current->children[1].value == 40,
        "unknown keys skipped alongside new keys: " + winrt::to_string(error));
    require(parsePluginPreview(withExtras, error).has_value(), "preview skips unknown keys");
    std::wstring stripped = withExtras;
    for (const std::wstring_view key : {std::wstring_view(L"\"showValue\":false,"),
             std::wstring_view(L"\"rowHeight\":40,")}) {
        const auto at = stripped.find(key);
        require(at != std::wstring::npos, "strip key present");
        stripped.erase(at, key.size());
    }
    const auto older = parse(stripped, &error);
    require(older.has_value() && older->children[0].valueShown && older->children[1].value == 0,
        "stripped view uses legacy defaults: " + winrt::to_string(error));
    require(older->children[0].id == current->children[0].id &&
        layoutPluginView(*older, 240, metrics()).height >= 0, "stripped view lays out cleanly");
}

int main() {
    checkUnreadWidget();
    checkPluginGone();
    checkWidgetPlace();
    checkPreviewHeight();
    checkWidgetGrid();
    checkWidgetNotice();
    winrt::init_apartment();
    checkRoundTrip();
    checkRefusals();
    checkLimits();
    checkLaterParts();
    checkLaterLimits();
    checkDrafts();
    checkLiveTyping();
    checkLayout();
    checkSliderSteps();
    checkSliderValueShown();
    checkGridRowHeight();
    checkDamaged();
    checkPreview();
    checkCrossVersionCompatibility();
    return 0;
}
