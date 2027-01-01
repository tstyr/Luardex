#include "services/theme_pack.h"
#include "services/desk_pack.h"
#include "services/config.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace dx {
namespace {
// The ranges of the file format. Wider than what this version uses, so that a later one can go further without
// another format; usableThemePack() brings a value to what the settings take.
struct Range { int low, high; };
constexpr Range tintRange{0, 3}, cornerRange{0, 32}, spacingRange{4, 24}, surfaceRange{50, 100}, scaleRange{75, 200},
    widgetRange{35, 100};
constexpr int moduleMost = 9;        // Ids of the items of the top bar start at 1.
constexpr std::size_t lookMost = 32; // Characters of the name of a widget's look.
constexpr int nestingMost = 16;      // Lists and objects inside each other. Deeper is not a theme.

// Not for showing in a question to the user: what moves the cursor or ends a line, and what turns the
// direction of the text around, with which a name could be made to read as something else.
bool showable(char32_t c) {
    if (c < 0x20 || (c >= 0x7F && c <= 0x9F)) return false;
    if (c == 0x200E || c == 0x200F || c == 0x2028 || c == 0x2029 || (c >= 0x202A && c <= 0x202E)) return false;
    if ((c >= 0x2066 && c <= 0x2069) || c == 0xFEFF || (c >= 0xFFF9 && c <= 0xFFFB) || c == 0xFFFE || c == 0xFFFF) return false;
    return c <= 0x10FFFF && !(c >= 0xD800 && c <= 0xDFFF);
}
bool showable(std::u32string_view text, std::size_t most) {
    return text.size() <= most && std::all_of(text.begin(), text.end(), [](char32_t c) { return showable(c); });
}

// wchar_t holds UTF-16 on Windows and whole characters elsewhere. Half of a pair on its own becomes U+0000,
// which is not showable and so never written.
std::u32string characters(std::wstring_view text) {
    std::u32string result;
    result.reserve(text.size());
    for (std::size_t at = 0; at < text.size(); ++at) {
        const auto unit = static_cast<char32_t>(text[at]);
        if (unit < 0xD800 || unit > 0xDFFF) { result.push_back(unit); continue; }
        if constexpr (sizeof(wchar_t) == 2) {
            const auto next = at + 1 < text.size() ? static_cast<char32_t>(text[at + 1]) : U'\0';
            if (unit < 0xDC00 && next >= 0xDC00 && next <= 0xDFFF) {
                result.push_back(0x10000 + ((unit - 0xD800) << 10) + (next - 0xDC00));
                ++at;
                continue;
            }
        }
        result.push_back(U'\0');
    }
    return result;
}
std::wstring wide(std::u32string_view text) {
    std::wstring result;
    result.reserve(text.size());
    for (const char32_t c : text) {
        if constexpr (sizeof(wchar_t) == 2) {
            if (c >= 0x10000) {
                result.push_back(static_cast<wchar_t>(0xD800 + ((c - 0x10000) >> 10)));
                result.push_back(static_cast<wchar_t>(0xDC00 + ((c - 0x10000) & 0x3FF)));
                continue;
            }
        }
        result.push_back(static_cast<wchar_t>(c));
    }
    return result;
}
void appendUtf8(std::string& out, char32_t c) {
    const auto put = [&](char32_t value) { out.push_back(static_cast<char>(static_cast<unsigned char>(value))); };
    if (c < 0x80) put(c);
    else if (c < 0x800) { put(0xC0 | (c >> 6)); put(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { put(0xE0 | (c >> 12)); put(0x80 | ((c >> 6) & 0x3F)); put(0x80 | (c & 0x3F)); }
    else { put(0xF0 | (c >> 18)); put(0x80 | ((c >> 12) & 0x3F)); put(0x80 | ((c >> 6) & 0x3F)); put(0x80 | (c & 0x3F)); }
}

// A JSON value as far as a theme needs it. An object keeps its names beside its values.
struct Json {
    enum class Kind { null, flag, number, text, list, object } kind{Kind::null};
    bool flag{};
    double number{};
    std::u32string text;
    std::vector<std::u32string> names;
    std::vector<Json> values;
    const Json* find(std::u32string_view name, Kind wanted) const {
        if (kind != Kind::object) return nullptr;
        const auto found = std::find(names.begin(), names.end(), name);
        if (found == names.end()) return nullptr;
        const auto& value = values[static_cast<std::size_t>(found - names.begin())];
        return value.kind == wanted ? &value : nullptr;
    }
};

// Reads RFC 8259 and nothing more lenient: no comments, no trailing commas, no name twice in one object, no
// character that is not UTF-8. Whatever is not exactly that is refused, since the file comes from somebody else.
class Reader {
public:
    explicit Reader(std::string_view input) : in_(input) {}
    bool document(Json& out) {
        space();
        if (!value(out, 0)) return false;
        space();
        return at_ == in_.size();
    }

private:
    std::string_view in_;
    std::size_t at_{};

    bool more() const { return at_ < in_.size(); }
    unsigned char peek() const { return static_cast<unsigned char>(in_[at_]); }
    void space() {
        while (more() && (in_[at_] == ' ' || in_[at_] == '\t' || in_[at_] == '\n' || in_[at_] == '\r')) ++at_;
    }
    bool take(char wanted) {
        if (!more() || in_[at_] != wanted) return false;
        ++at_;
        return true;
    }
    bool word(std::string_view wanted) {
        if (in_.substr(at_, wanted.size()) != wanted) return false;
        at_ += wanted.size();
        return true;
    }
    bool value(Json& out, int depth) {
        if (!more()) return false;
        switch (in_[at_]) {
        case '{': return object(out, depth);
        case '[': return list(out, depth);
        case '"': out.kind = Json::Kind::text; return text(out.text);
        case 't': out.kind = Json::Kind::flag; out.flag = true; return word("true");
        case 'f': out.kind = Json::Kind::flag; return word("false");
        case 'n': return word("null");
        default: out.kind = Json::Kind::number; return number(out.number);
        }
    }
    bool object(Json& out, int depth) {
        if (depth >= nestingMost) return false;
        out.kind = Json::Kind::object;
        ++at_;
        space();
        if (take('}')) return true;
        for (;;) {
            std::u32string name;
            if (!more() || in_[at_] != '"' || !text(name)) return false;
            if (std::find(out.names.begin(), out.names.end(), name) != out.names.end()) return false;
            space();
            if (!take(':')) return false;
            space();
            Json member;
            if (!value(member, depth + 1)) return false;
            out.names.push_back(std::move(name));
            out.values.push_back(std::move(member));
            space();
            if (take('}')) return true;
            if (!take(',')) return false;
            space();
        }
    }
    bool list(Json& out, int depth) {
        if (depth >= nestingMost) return false;
        out.kind = Json::Kind::list;
        ++at_;
        space();
        if (take(']')) return true;
        for (;;) {
            Json item;
            if (!value(item, depth + 1)) return false;
            out.values.push_back(std::move(item));
            space();
            if (take(']')) return true;
            if (!take(',')) return false;
            space();
        }
    }
    bool hex4(char32_t& out) {
        if (in_.size() - at_ < 4) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = in_[at_++];
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return false;
            out = out * 16 + static_cast<char32_t>(digit);
        }
        return true;
    }
    // One character of UTF-8 in its shortest form; halves of pairs and what lies beyond Unicode are none.
    bool utf8(char32_t& out) {
        const unsigned char lead = peek();
        const int extra = lead < 0x80 ? 0 : (lead & 0xE0) == 0xC0 ? 1 : (lead & 0xF0) == 0xE0 ? 2 : (lead & 0xF8) == 0xF0 ? 3 : -1;
        if (extra < 0 || in_.size() - at_ <= static_cast<std::size_t>(extra)) return false;
        out = extra == 0 ? lead : extra == 1 ? lead & 0x1Fu : extra == 2 ? lead & 0x0Fu : lead & 0x07u;
        ++at_;
        for (int i = 0; i < extra; ++i) {
            const unsigned char next = peek();
            if ((next & 0xC0) != 0x80) return false;
            out = (out << 6) | (next & 0x3Fu);
            ++at_;
        }
        constexpr std::array<char32_t, 4> least{0, 0x80, 0x800, 0x10000};
        return out >= least[static_cast<std::size_t>(extra)] && out <= 0x10FFFF && !(out >= 0xD800 && out <= 0xDFFF);
    }
    bool text(std::u32string& out) {
        ++at_; // The opening quote.
        while (more()) {
            const unsigned char c = peek();
            if (c == '"') { ++at_; return true; }
            if (c < 0x20) return false;
            if (c != '\\') {
                char32_t one{};
                if (!utf8(one)) return false;
                out.push_back(one);
                continue;
            }
            ++at_;
            if (!more()) return false;
            switch (in_[at_++]) {
            case '"': out.push_back(U'"'); break;
            case '\\': out.push_back(U'\\'); break;
            case '/': out.push_back(U'/'); break;
            case 'b': out.push_back(U'\b'); break;
            case 'f': out.push_back(U'\f'); break;
            case 'n': out.push_back(U'\n'); break;
            case 'r': out.push_back(U'\r'); break;
            case 't': out.push_back(U'\t'); break;
            case 'u': {
                char32_t unit{};
                if (!hex4(unit)) return false;
                if (unit >= 0xDC00 && unit <= 0xDFFF) return false;
                if (unit >= 0xD800 && unit <= 0xDBFF) {
                    char32_t second{};
                    if (!take('\\') || !take('u') || !hex4(second) || second < 0xDC00 || second > 0xDFFF) return false;
                    unit = 0x10000 + ((unit - 0xD800) << 10) + (second - 0xDC00);
                }
                out.push_back(unit);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    // Without the C library, whose reading of a number follows the locale. Exactness beyond a whole number does
    // not matter here, and a number too large to hold is infinite, which every range then cuts down.
    bool number(double& out) {
        const bool negative = take('-');
        if (!more() || peek() < '0' || peek() > '9') return false;
        double result = 0;
        if (!take('0')) while (more() && peek() >= '0' && peek() <= '9') result = result * 10 + (in_[at_++] - '0');
        if (take('.')) {
            if (!more() || peek() < '0' || peek() > '9') return false;
            for (double place = .1; more() && peek() >= '0' && peek() <= '9'; place /= 10) result += (in_[at_++] - '0') * place;
        }
        if (take('e') || take('E')) {
            const bool down = take('-');
            if (!down) take('+');
            if (!more() || peek() < '0' || peek() > '9') return false;
            int power = 0;
            while (more() && peek() >= '0' && peek() <= '9') power = std::min(power * 10 + (in_[at_++] - '0'), 10000);
            result = result == 0 ? 0 : result * std::pow(10.0, down ? -power : power);
        }
        out = std::isnan(result) ? 0 : negative ? -result : result;
        return true;
    }
};

int within(double value, Range range) {
    return static_cast<int>(std::clamp(value, static_cast<double>(range.low), static_cast<double>(range.high)));
}
bool moduleId(double value) {
    return value >= 1 && value <= moduleMost && value != retiredWallpaperModule && std::floor(value) == value;
}
bool knownLook(std::wstring_view name) {
    return std::find(widgetStyleNames.begin(), widgetStyleNames.end(), name) != widgetStyleNames.end();
}

// What is not for showing is dropped and the rest cut to its length, for a text that comes from this PC.
std::wstring shown(std::wstring_view text, std::size_t most) {
    auto all = characters(text);
    std::erase_if(all, [](char32_t c) { return !showable(c); });
    all.resize(std::min(all.size(), most));
    return wide(all);
}

void quote(std::string& out, std::wstring_view text) {
    out.push_back('"');
    for (const char32_t c : characters(text)) {
        if (c == U'"' || c == U'\\') { out.push_back('\\'); out.push_back(static_cast<char>(c)); }
        else if (c >= 0x20) appendUtf8(out, c); // The callers pass only what is showable; nothing else is ever written.
    }
    out.push_back('"');
}

// The looks of a widget by the names of the widgets page, in the order of WidgetLook.
constexpr std::array<std::wstring_view, widgetLookKinds> lookNames{L"ダーク", L"ライト", L"アクセント", L"透過"};
}

static std::optional<ThemePack> readThemePack(std::string_view json, ThemePackError* why, Json& root) {
    const auto refuse = [&](ThemePackError error) {
        if (why) *why = error;
        return std::nullopt;
    };
    if (why) *why = ThemePackError::none;
    if (json.size() > themePackMostBytes) return refuse(ThemePackError::tooLarge);
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3);
    if (!Reader(json).document(root) || root.kind != Json::Kind::object) return refuse(ThemePackError::malformed);
    const auto version = root.find(U"themePackVersion", Json::Kind::number);
    if (!version || version->number != themePackVersion) return refuse(ThemePackError::version);

    ThemePack pack;
    bool texts = true;
    // A text of another kind is left out as any other setting; one that is too long or not for showing means
    // that the file was not made by exportThemePack(), and nothing of it is used.
    const auto text = [&](const Json& in, std::u32string_view name, std::size_t most) -> std::optional<std::wstring> {
        const auto value = in.find(name, Json::Kind::text);
        if (!value) return std::nullopt;
        if (!showable(value->text, most)) { texts = false; return std::nullopt; }
        return wide(value->text);
    };
    pack.info.name = text(root, U"name", themeNameMost).value_or(std::wstring{});
    pack.info.author = text(root, U"author", themeAuthorMost).value_or(std::wstring{});
    pack.info.description = text(root, U"description", themeDescriptionMost).value_or(std::wstring{});
    if (const auto look = root.find(U"appearance", Json::Kind::object)) {
        const auto flag = [&](std::u32string_view name, std::optional<bool>& setting) {
            if (const auto value = look->find(name, Json::Kind::flag)) setting = value->flag;
        };
        const auto number = [&](std::u32string_view name, std::optional<int>& setting, Range range) {
            if (const auto value = look->find(name, Json::Kind::number)) setting = within(value->number, range);
        };
        flag(U"light", pack.light);
        flag(U"glass", pack.glass);
        flag(U"wallAccent", pack.wallAccent);
        flag(U"ambientMedia", pack.ambientMedia);
        flag(U"dockAlways", pack.dockAlways);
        flag(U"dockIndicator", pack.dockIndicator);
        number(U"tint", pack.tint, tintRange);
        number(U"corner", pack.corner, cornerRange);
        number(U"spacing", pack.spacing, spacingRange);
        number(U"surfaceOpacity", pack.surfaceOpacity, surfaceRange);
        number(U"uiScale", pack.uiScale, scaleRange);
        number(U"widgetOpacity", pack.widgetOpacity, widgetRange);
        // An empty text names no face and no look.
        if (auto face = text(*look, U"face", themeFaceMost); face && !face->empty()) pack.face = std::move(face);
        if (auto style = text(*look, U"widgetLook", lookMost); style && !style->empty()) pack.widgetLook = std::move(style);
        if (const auto list = look->find(U"modules", Json::Kind::list)) {
            auto& modules = pack.modules.emplace();
            for (const auto& item : list->values) {
                if (item.kind != Json::Kind::number || !moduleId(item.number)) continue;
                const int id = static_cast<int>(item.number);
                if (std::find(modules.begin(), modules.end(), id) == modules.end()) modules.push_back(id);
            }
        }
    }
    if (!texts) return refuse(ThemePackError::text);
    return pack;
}
std::optional<ThemePack> parseThemePack(std::string_view json, ThemePackError* why) {
    Json root;
    return readThemePack(json, why, root);
}

std::string serializeThemePack(const ThemePack& pack) {
    std::string out = "{\n  \"themePackVersion\": " + std::to_string(themePackVersion);
    const auto info = [&](const char* name, const std::wstring& value, std::size_t most) {
        out += std::string(",\n  \"") + name + "\": ";
        quote(out, showable(characters(value), most) ? std::wstring_view(value) : std::wstring_view{});
    };
    info("name", pack.info.name, themeNameMost);
    info("author", pack.info.author, themeAuthorMost);
    info("description", pack.info.description, themeDescriptionMost);
    out += ",\n  \"appearance\": {";
    bool first = true;
    const auto member = [&](const char* name) {
        out += std::string(first ? "\n" : ",\n") + "    \"" + name + "\": ";
        first = false;
    };
    const auto flag = [&](const char* name, const std::optional<bool>& setting) {
        if (setting) { member(name); out += *setting ? "true" : "false"; }
    };
    const auto number = [&](const char* name, const std::optional<int>& setting, Range range) {
        if (setting) { member(name); out += std::to_string(std::clamp(*setting, range.low, range.high)); }
    };
    const auto text = [&](const char* name, const std::optional<std::wstring>& setting, std::size_t most) {
        if (setting && !setting->empty() && showable(characters(*setting), most)) { member(name); quote(out, *setting); }
    };
    flag("light", pack.light);
    flag("glass", pack.glass);
    number("tint", pack.tint, tintRange);
    flag("wallAccent", pack.wallAccent);
    flag("ambientMedia", pack.ambientMedia);
    text("face", pack.face, themeFaceMost);
    number("uiScale", pack.uiScale, scaleRange);
    number("corner", pack.corner, cornerRange);
    number("spacing", pack.spacing, spacingRange);
    number("surfaceOpacity", pack.surfaceOpacity, surfaceRange);
    if (pack.modules) {
        member("modules");
        out += "[";
        std::vector<int> written;
        for (const int id : *pack.modules) {
            if (!moduleId(id) || std::find(written.begin(), written.end(), id) != written.end()) continue;
            out += (written.empty() ? "" : ", ") + std::to_string(id);
            written.push_back(id);
        }
        out += "]";
    }
    flag("dockAlways", pack.dockAlways);
    flag("dockIndicator", pack.dockIndicator);
    number("widgetOpacity", pack.widgetOpacity, widgetRange);
    text("widgetLook", pack.widgetLook, lookMost);
    out += first ? "}\n}\n" : "\n  }\n}\n";
    return out;
}

ThemePack exportThemePack(const Config& cfg, const ThemePackInfo& info) {
    ThemePack pack;
    pack.info = {shown(info.name, themeNameMost), shown(info.author, themeAuthorMost),
        shown(info.description, themeDescriptionMost)};
    // Every setting that leaves this PC is named here. Config holds paths, places and lists of apps beside
    // them, so nothing is copied as a whole or by going through its members.
    pack.light = cfg.light;
    pack.glass = cfg.glass;
    pack.tint = std::clamp(cfg.tint, tintRange.low, tintRange.high);
    pack.wallAccent = cfg.wallAccent;
    pack.ambientMedia = cfg.ambientMedia;
    if (auto face = shown(cfg.face, themeFaceMost); !face.empty()) pack.face = std::move(face);
    pack.uiScale = std::clamp(cfg.uiScale, scaleRange.low, scaleRange.high);
    pack.corner = std::clamp(cfg.corner, cornerRange.low, cornerRange.high);
    pack.spacing = std::clamp(cfg.spacing, spacingRange.low, spacingRange.high);
    pack.surfaceOpacity = std::clamp(cfg.surfaceOpacity, surfaceRange.low, surfaceRange.high);
    auto& modules = pack.modules.emplace();
    for (const int id : cfg.modules)
        if (moduleId(id) && std::find(modules.begin(), modules.end(), id) == modules.end()) modules.push_back(id);
    pack.dockAlways = cfg.dockAlways;
    pack.dockIndicator = cfg.dockIndicator;
    pack.widgetOpacity = std::clamp(cfg.widgetOpacity, widgetRange.low, widgetRange.high);
    // Of the first clock, as the keys for older versions in settings.json; only its name, never where it stands.
    const auto clock = std::find_if(cfg.widgets.begin(), cfg.widgets.end(),
        [](const WidgetPlacement& each) { return each.kind == BuiltInWidget::clock; });
    if (clock != cfg.widgets.end() && knownLook(clock->style)) pack.widgetLook = clock->style;
    return pack;
}

ThemePack usableThemePack(const ThemePack& pack) {
    ThemePack usable = pack;
    const auto keep = [](std::optional<int>& setting, int low, int high) {
        if (setting) setting = std::clamp(*setting, low, high);
    };
    keep(usable.tint, 0, lookLimits::tintMost);
    keep(usable.corner, lookLimits::cornerLeast, lookLimits::cornerMost);
    keep(usable.spacing, lookLimits::spacingLeast, lookLimits::spacingMost);
    keep(usable.surfaceOpacity, lookLimits::opacityLeast, 100);
    keep(usable.uiScale, lookLimits::scaleLeast, lookLimits::scaleMost);
    keep(usable.widgetOpacity, lookLimits::widgetOpacityLeast, 100);
    if (usable.face) {
        // As many characters as fit a setting, and no half of one.
        auto face = characters(shown(*usable.face, themeFaceMost));
        while (wide(face).size() > lookLimits::faceMost) face.pop_back();
        if (face.empty()) usable.face.reset();
        else usable.face = wide(face);
    }
    if (usable.widgetLook && !knownLook(*usable.widgetLook)) usable.widgetLook.reset();
    if (usable.modules) {
        std::vector<int> modules;
        for (const int id : *usable.modules)
            if (moduleId(id) && std::find(modules.begin(), modules.end(), id) == modules.end()) modules.push_back(id);
        // The settings page does not let the clock and the control centre be taken off the bar: without them
        // there is no way back to the settings from the bar.
        for (const int needed : {5, 7})
            if (std::find(modules.begin(), modules.end(), needed) == modules.end()) modules.push_back(needed);
        usable.modules = std::move(modules);
    }
    return usable;
}

bool themePackEmpty(const ThemePack& pack) {
    auto look = usableThemePack(pack);
    look.info = {};
    return look == ThemePack{};
}

ThemePackUndo applyThemePack(Config& cfg, const ThemePack& given) {
    const auto pack = usableThemePack(given);
    ThemePackUndo undo;
    const auto set = [](auto& setting, const auto& value, auto& before) {
        if (!value) return;
        before = setting;
        setting = *value;
    };
    set(cfg.light, pack.light, undo.before.light);
    if (pack.light) {
        // Otherwise the pack's light or dark would not be seen while the settings follow Windows.
        undo.systemTheme = cfg.systemTheme;
        cfg.systemTheme = false;
    }
    set(cfg.glass, pack.glass, undo.before.glass);
    set(cfg.wallAccent, pack.wallAccent, undo.before.wallAccent);
    set(cfg.ambientMedia, pack.ambientMedia, undo.before.ambientMedia);
    set(cfg.dockAlways, pack.dockAlways, undo.before.dockAlways);
    set(cfg.dockIndicator, pack.dockIndicator, undo.before.dockIndicator);
    set(cfg.tint, pack.tint, undo.before.tint);
    set(cfg.corner, pack.corner, undo.before.corner);
    set(cfg.spacing, pack.spacing, undo.before.spacing);
    set(cfg.surfaceOpacity, pack.surfaceOpacity, undo.before.surfaceOpacity);
    set(cfg.uiScale, pack.uiScale, undo.before.uiScale);
    set(cfg.widgetOpacity, pack.widgetOpacity, undo.before.widgetOpacity);
    set(cfg.face, pack.face, undo.before.face);
    set(cfg.modules, pack.modules, undo.before.modules);
    if (pack.widgetLook)
        for (auto& widget : cfg.widgets) {
            undo.widgetStyles.emplace_back(widget.id, widget.style);
            widget.style = *pack.widgetLook;
        }
    return undo;
}

void revertThemePack(Config& cfg, const ThemePackUndo& undo) {
    const auto back = [](auto& setting, const auto& before) {
        if (before) setting = *before;
    };
    const auto& before = undo.before;
    back(cfg.light, before.light);
    back(cfg.systemTheme, undo.systemTheme);
    back(cfg.glass, before.glass);
    back(cfg.wallAccent, before.wallAccent);
    back(cfg.ambientMedia, before.ambientMedia);
    back(cfg.dockAlways, before.dockAlways);
    back(cfg.dockIndicator, before.dockIndicator);
    back(cfg.tint, before.tint);
    back(cfg.corner, before.corner);
    back(cfg.spacing, before.spacing);
    back(cfg.surfaceOpacity, before.surfaceOpacity);
    back(cfg.uiScale, before.uiScale);
    back(cfg.widgetOpacity, before.widgetOpacity);
    back(cfg.face, before.face);
    back(cfg.modules, before.modules);
    // A widget that was taken away since has no look to get back, and one that was added keeps its own.
    for (const auto& [id, style] : undo.widgetStyles)
        for (auto& widget : cfg.widgets)
            if (widget.id == id) widget.style = style;
}

std::wstring describeThemePack(const ThemePack& given) {
    const auto pack = usableThemePack(given);
    std::wstring text = L"名前: " + (pack.info.name.empty() ? std::wstring(L"(名前なし)") : pack.info.name) + L"\n";
    if (!pack.info.author.empty()) text += L"作者: " + pack.info.author + L"\n";
    if (!pack.info.description.empty()) text += L"説明: " + pack.info.description + L"\n";
    std::wstring lines;
    const auto line = [&](std::wstring_view name, const std::wstring& value) {
        lines += L"・" + std::wstring(name) + L": " + value + L"\n";
    };
    const auto flag = [&](std::wstring_view name, const std::optional<bool>& setting) {
        if (setting) line(name, *setting ? L"オン" : L"オフ");
    };
    const auto number = [&](std::wstring_view name, const std::optional<int>& setting, const wchar_t* unit) {
        if (setting) line(name, std::to_wstring(*setting) + unit);
    };
    if (pack.light) line(L"カラーモード", *pack.light ? L"ライト" : L"ダーク");
    if (pack.glass) line(L"マテリアル", *pack.glass ? L"ガラス" : L"ソフト半透明");
    if (pack.tint) line(L"アクセント", std::wstring(themeTintNames[static_cast<std::size_t>(*pack.tint)]));
    flag(L"壁紙からアクセントを取得", pack.wallAccent);
    flag(L"アルバムアートの色共鳴", pack.ambientMedia);
    if (pack.face) line(L"表示フォント", *pack.face);
    number(L"インターフェイス倍率", pack.uiScale, L"%");
    number(L"角丸", pack.corner, L" DIP");
    number(L"モジュールの余白", pack.spacing, L" DIP");
    number(L"素材の不透明度", pack.surfaceOpacity, L"%");
    if (pack.modules) line(L"トップバーの項目", std::to_wstring(pack.modules->size()) + L" 個とその並び順");
    if (pack.dockAlways) line(L"Dock", *pack.dockAlways ? L"常時表示" : L"自動的に隠す");
    flag(L"Dock の下端のバー", pack.dockIndicator);
    number(L"プラグインのウィジェットの不透明度", pack.widgetOpacity, L"%");
    if (pack.widgetLook) {
        const auto found = std::find(widgetStyleNames.begin(), widgetStyleNames.end(), *pack.widgetLook);
        line(L"ウィジェットのスタイル", std::wstring(lookNames[static_cast<std::size_t>(found - widgetStyleNames.begin())]));
    }
    if (lines.empty()) return text + L"\nこの版で使える外観の設定は入っていません。";
    return text + L"\n変更する設定\n" + lines + L"\n壁紙、ピン留め、地域などの個人の設定は変わりません。";
}

namespace {
// As the ids of plugins and of their widgets are written; anything else names none.
bool deskId(std::wstring_view id) {
    return !id.empty() && id.size() <= deskIdMost && id.front() != L'.' && std::all_of(id.begin(), id.end(), [](wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || c == L'.';
    });
}
constexpr Range deskPlace{-32000, 32000}, deskWidth{120, 480}, deskHeight{48, 480};
constexpr int deskStackMost = static_cast<int>(builtInPlacementLimit + pluginPlacementLimit);

// Of each kind no more than can be placed, each as the settings keep it.
std::vector<DeskPackWidget> readDeskWidgets(const Json& list) {
    std::vector<DeskPackWidget> result;
    std::size_t builtIn = 0, plugins = 0;
    for (const auto& item : list.values) {
        const auto text = [&](std::u32string_view name) {
            const auto value = item.find(name, Json::Kind::text);
            return value && showable(value->text, lookMost) ? wide(value->text) : std::wstring{};
        };
        const auto number = [&](std::u32string_view name, int otherwise, Range range) {
            const auto value = item.find(name, Json::Kind::number);
            return value ? within(value->number, range) : otherwise;
        };
        DeskPackWidget widget;
        if (const auto value = item.find(U"plugin", Json::Kind::text)) {
            const auto part = item.find(U"widget", Json::Kind::text);
            widget.plugin = wide(value->text);
            widget.widget = part ? wide(part->text) : std::wstring{};
            if (!deskId(widget.plugin) || !deskId(widget.widget) || plugins == pluginPlacementLimit) continue;
            if (std::any_of(result.begin(), result.end(), [&](const DeskPackWidget& other) {
                    return other.plugin == widget.plugin && other.widget == widget.widget; })) continue;
            ++plugins;
            widget.width = number(U"width", deskWidth.low, deskWidth);
            widget.height = number(U"height", deskHeight.low, deskHeight);
        } else {
            const auto name = text(U"kind");
            const auto kind = std::find(builtInWidgetNames.begin(), builtInWidgetNames.end(), name);
            if (name.empty() || kind == builtInWidgetNames.end() || builtIn == builtInPlacementLimit) continue;
            ++builtIn;
            widget.kind = static_cast<BuiltInWidget>(kind - builtInWidgetNames.begin());
            widget.size = text(U"size");
            widget.opacity = number(U"opacity", 94, widgetRange);
            const auto automatic = item.find(U"automatic", Json::Kind::flag);
            widget.automatic = automatic && automatic->flag;
            widget.corner = number(U"corner", 0, {0, 3});
        }
        widget.style = text(U"style");
        widget.x = number(U"x", 0, deskPlace);
        widget.y = number(U"y", 0, deskPlace);
        widget.stack = number(U"stack", 0, {0, deskStackMost});
        if (widget.stack) {
            widget.stackOrder = number(U"stackOrder", 0, {0, widgetStackOrderMost});
            const auto front = item.find(U"stackActive", Json::Kind::flag);
            widget.stackActive = !front || front->flag;
        }
        result.push_back(std::move(widget));
    }
    return result;
}
}

std::optional<DeskPack> parseDeskPack(std::string_view json, ThemePackError* why) {
    Json root;
    auto look = readThemePack(json, why, root);
    if (!look) return std::nullopt;
    const auto version = root.find(U"deskVersion", Json::Kind::number);
    const auto desk = root.find(U"desk", Json::Kind::object);
    if (!version || version->number != deskPackVersion || !desk) {
        if (why) *why = ThemePackError::version;
        return std::nullopt;
    }
    DeskPack pack{std::move(*look), {}};
    if (const auto list = desk->find(U"widgets", Json::Kind::list)) pack.widgets = readDeskWidgets(*list);
    return pack;
}

std::string serializeDeskPack(const DeskPack& pack) {
    auto out = serializeThemePack(pack.look);
    out.resize(out.rfind("\n}")); // The end of the whole object: its last member is the look.
    out += ",\n  \"deskVersion\": " + std::to_string(deskPackVersion) + ",\n  \"desk\": {\n    \"widgets\": [";
    bool first = true;
    for (const auto& widget : pack.widgets) {
        out += first ? "\n      {" : ",\n      {";
        first = false;
        bool begun = false;
        const auto member = [&](const char* name) { out += std::string(begun ? ", \"" : "\"") + name + "\": "; begun = true; };
        const auto text = [&](const char* name, std::wstring_view value) {
            if (!value.empty() && showable(characters(value), deskIdMost)) { member(name); quote(out, value); }
        };
        const auto number = [&](const char* name, int value) { member(name); out += std::to_string(value); };
        const auto flag = [&](const char* name, bool value) { member(name); out += value ? "true" : "false"; };
        if (widget.kind) {
            text("kind", builtInWidgetNames[static_cast<std::size_t>(*widget.kind)]);
            text("size", widget.size);
            number("opacity", widget.opacity);
            flag("automatic", widget.automatic);
            number("corner", widget.corner);
        } else {
            text("plugin", widget.plugin);
            text("widget", widget.widget);
            number("width", widget.width);
            number("height", widget.height);
        }
        text("style", widget.style);
        number("x", widget.x);
        number("y", widget.y);
        if (widget.stack) { number("stack", widget.stack); number("stackOrder", widget.stackOrder); flag("stackActive", widget.stackActive); }
        out += "}";
    }
    out += first ? "]\n  }\n}\n" : "\n    ]\n  }\n}\n";
    return out;
}

DeskPack exportDeskPack(const Config& cfg, const ThemePackInfo& info) {
    DeskPack pack{exportThemePack(cfg, info), {}};
    // The ids of stacks are this PC's; the file only numbers them.
    std::vector<std::wstring> stacks;
    const auto stand = [&](DeskPackWidget& widget, const auto& placed) {
        widget.x = std::clamp(placed.x, deskPlace.low, deskPlace.high);
        widget.y = std::clamp(placed.y, deskPlace.low, deskPlace.high);
        widget.style = shown(placed.style, lookMost);
        if (placed.stackId.empty()) return;
        auto at = std::find(stacks.begin(), stacks.end(), placed.stackId);
        if (at == stacks.end()) at = stacks.insert(stacks.end(), placed.stackId);
        widget.stack = static_cast<int>(at - stacks.begin()) + 1;
        widget.stackOrder = std::clamp(placed.stackOrder, 0, widgetStackOrderMost);
        widget.stackActive = placed.stackActive;
    };
    for (const auto& placed : cfg.widgets) {
        if (!placed.shown) continue;
        DeskPackWidget widget;
        widget.kind = placed.kind;
        widget.size = shown(placed.size, lookMost);
        widget.opacity = std::clamp(placed.opacity, widgetRange.low, widgetRange.high);
        widget.automatic = placed.automatic;
        widget.corner = std::clamp(placed.corner, 0, 3);
        stand(widget, placed);
        pack.widgets.push_back(std::move(widget));
    }
    for (const auto& placed : cfg.pluginWidgets) {
        // One of a plugin that is off is not on the desktop.
        if (!placed.visible || !deskId(placed.plugin) || !deskId(placed.widget) ||
            std::find(cfg.plugins.begin(), cfg.plugins.end(), placed.plugin) == cfg.plugins.end()) continue;
        DeskPackWidget widget;
        widget.plugin = placed.plugin;
        widget.widget = placed.widget;
        widget.width = std::clamp(placed.width, deskWidth.low, deskWidth.high);
        widget.height = std::clamp(placed.height, deskHeight.low, deskHeight.high);
        stand(widget, placed);
        pack.widgets.push_back(std::move(widget));
    }
    return pack;
}

std::vector<std::wstring> missingDeskPlugins(const DeskPack& pack, const Config& cfg) {
    std::vector<std::wstring> missing;
    for (const auto& widget : pack.widgets)
        if (!widget.kind && std::find(cfg.plugins.begin(), cfg.plugins.end(), widget.plugin) == cfg.plugins.end() &&
            std::find(missing.begin(), missing.end(), widget.plugin) == missing.end()) missing.push_back(widget.plugin);
    return missing;
}

DeskPackUndo applyDeskPack(Config& cfg, const DeskPack& pack) {
    DeskPackUndo undo{{}, cfg.widgets, cfg.pluginWidgets};
    cfg.widgets.clear();
    for (auto& placed : cfg.pluginWidgets) { placed.visible = false; clearStack(placed); }
    const auto stand = [](auto& placed, const DeskPackWidget& widget) {
        placed.monitor.clear(); // The displays of another PC are not known here.
        placed.x = widget.x;
        placed.y = widget.y;
        if (!widget.style.empty()) placed.style = widget.style;
        if (!widget.stack) return;
        placed.stackId = L"desk-" + std::to_wstring(widget.stack);
        placed.stackOrder = widget.stackOrder;
        placed.stackActive = widget.stackActive;
    };
    for (const auto& widget : pack.widgets) {
        if (widget.kind) {
            WidgetPlacement placed;
            placed.id = newWidgetId(cfg.widgets, *widget.kind);
            placed.kind = *widget.kind;
            placed.shown = true;
            if (!widget.size.empty()) placed.size = widget.size;
            placed.opacity = widget.opacity;
            placed.automatic = widget.automatic;
            placed.corner = widget.corner;
            stand(placed, widget);
            cfg.widgets.push_back(std::move(placed));
            continue;
        }
        if (std::find(cfg.plugins.begin(), cfg.plugins.end(), widget.plugin) == cfg.plugins.end()) continue;
        auto placed = std::find_if(cfg.pluginWidgets.begin(), cfg.pluginWidgets.end(),
            [&](const auto& each) { return each.plugin == widget.plugin && each.widget == widget.widget; });
        if (placed == cfg.pluginWidgets.end()) {
            if (cfg.pluginWidgets.size() >= pluginPlacementLimit) continue;
            PluginWidgetPlacement added;
            added.plugin = widget.plugin;
            added.widget = widget.widget;
            placed = cfg.pluginWidgets.insert(cfg.pluginWidgets.end(), std::move(added));
        }
        placed->width = widget.width;
        placed->height = widget.height;
        placed->visible = true;
        stand(*placed, widget);
    }
    for (std::size_t kind = 0; kind < builtInWidgetCount; ++kind) firstWidget(cfg.widgets, static_cast<BuiltInWidget>(kind));
    // A stack that lost its others, whose plugins are not here, is none.
    const auto members = [&](const std::wstring& id) {
        const auto same = [&](const auto& each) { return each.stackId == id; };
        return std::count_if(cfg.widgets.begin(), cfg.widgets.end(), same) +
            std::count_if(cfg.pluginWidgets.begin(), cfg.pluginWidgets.end(), same);
    };
    for (auto& each : cfg.widgets) if (!each.stackId.empty() && members(each.stackId) < 2) clearStack(each);
    for (auto& each : cfg.pluginWidgets) if (!each.stackId.empty() && members(each.stackId) < 2) clearStack(each);
    undo.look = applyThemePack(cfg, [&] { // The widgets have looks of their own here.
        auto look = pack.look;
        look.widgetLook.reset();
        return look;
    }());
    return undo;
}

void revertDeskPack(Config& cfg, const DeskPackUndo& undo) {
    revertThemePack(cfg, undo.look);
    auto placed = undo.pluginWidgets;
    for (auto& each : placed)
        for (const auto& now : cfg.pluginWidgets)
            if (now.plugin == each.plugin && now.widget == each.widget) each.settings = now.settings;
    cfg.pluginWidgets = std::move(placed);
    cfg.widgets = undo.widgets;
}

std::wstring describeDeskPack(const DeskPack& pack, const Config& cfg) {
    auto text = describeThemePack(pack.look);
    const auto builtIn = std::count_if(pack.widgets.begin(), pack.widgets.end(), [](const auto& each) { return each.kind.has_value(); });
    const auto missing = missingDeskPlugins(pack, cfg);
    std::wstring others;
    for (const auto& widget : pack.widgets)
        if (!widget.kind && std::find(missing.begin(), missing.end(), widget.plugin) == missing.end())
            others += (others.empty() ? L"" : L"、") + widget.plugin;
    text += L"\n\nウィジェットの配置を入れ替えます\n・標準のウィジェット: " + std::to_wstring(builtIn) + L" 個\n";
    if (!others.empty()) text += L"・プラグインのウィジェット: " + others + L"\n";
    if (!missing.empty()) {
        text += L"・使っていないため置かないプラグイン: ";
        for (std::size_t i = 0; i < missing.size(); ++i) text += (i ? L"、" : L"") + missing[i];
        text += L"\n";
    }
    return text;
}
}
