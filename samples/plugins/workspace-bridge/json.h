#pragma once
// JSON and text that other programs write, for the three bridge samples (this one, everything-search and
// obs-status). Standard C++ only, so that tests/portable builds it on any system. Text for the screen is UTF-16,
// whose units are what the limits of the protocol count.
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace bridge {
inline constexpr int jsonDepth = 64;
inline constexpr std::size_t jsonValues = 100000;

// The code point at `at`, which is moved past it. Nothing, one byte on, for what is not UTF-8.
inline std::optional<char32_t> nextUtf8(std::string_view bytes, std::size_t& at) {
    const auto first = static_cast<unsigned char>(bytes[at++]);
    if (first < 0x80) return first;
    const int more = first >= 0xC2 && first <= 0xDF ? 1 : first >= 0xE0 && first <= 0xEF ? 2
        : first >= 0xF0 && first <= 0xF4 ? 3 : 0;
    if (!more || bytes.size() - at < static_cast<std::size_t>(more)) return std::nullopt;
    char32_t value = first & (0x3Fu >> more);
    for (int i = 0; i < more; ++i) {
        const auto next = static_cast<unsigned char>(bytes[at + static_cast<std::size_t>(i)]);
        if ((next & 0xC0) != 0x80) return std::nullopt;
        value = (value << 6) | (next & 0x3Fu);
    }
    if ((more == 2 && value < 0x800) || (more == 3 && value < 0x10000) || value > 0x10FFFF ||
        (value >= 0xD800 && value <= 0xDFFF)) return std::nullopt;
    at += static_cast<std::size_t>(more);
    return value;
}

inline void appendUtf16(std::u16string& to, char32_t c) {
    if (c < 0x10000) {
        to.push_back(static_cast<char16_t>(c));
        return;
    }
    c -= 0x10000;
    to.push_back(static_cast<char16_t>(0xD800 + (c >> 10)));
    to.push_back(static_cast<char16_t>(0xDC00 + (c & 0x3FF)));
}

// Not shown: control characters, line breaks and what reorders or hides the text around it.
inline bool unseen(char32_t c) {
    return c < 0x20 || (c >= 0x7F && c <= 0x9F) || c == 0x061C || c == 0x200B || c == 0x200E || c == 0x200F ||
        (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x2064) || (c >= 0x2066 && c <= 0x206F) || c == 0xFEFF;
}

// The start of a text in at most limit units, never half of a surrogate pair.
inline std::u16string clipped(std::u16string_view text, std::size_t limit) {
    if (text.size() > limit) {
        text = text.substr(0, limit);
        if (!text.empty() && text.back() >= 0xD800 && text.back() <= 0xDBFF) text.remove_suffix(1);
    }
    return std::u16string(text);
}

// Text from outside as it may be put on screen: without the unseen, and no longer than limit.
inline std::u16string shown(std::string_view utf8, std::size_t limit) {
    std::u16string result;
    for (std::size_t at = 0; at < utf8.size() && result.size() <= limit;) {
        const char32_t c = nextUtf8(utf8, at).value_or(0xFFFD);
        if (!unseen(c)) appendUtf16(result, c);
    }
    return clipped(result, limit);
}

inline std::u16string digits(std::uint64_t value) {
    const std::string plain = std::to_string(value);
    return std::u16string(plain.begin(), plain.end());
}

// A value of JSON. A member that is missing and a value of another type give the fallback, so that reading what
// another program wrote needs no check at every step.
class Json {
public:
    enum class Type { null, boolean, number, string, array, object };

    Type type() const { return type_; }
    const Json& operator[](std::string_view key) const {
        static const Json none{};
        if (type_ == Type::object)
            for (std::size_t i = keys_.size(); i-- > 0;) // The last of a repeated name counts.
                if (keys_[i] == key) return items_[i];
        return none;
    }
    // The values of an array; nothing for any other type.
    const std::vector<Json>& items() const {
        static const std::vector<Json> none{};
        return type_ == Type::array ? items_ : none;
    }
    bool boolean(bool otherwise = false) const { return type_ == Type::boolean ? flag_ : otherwise; }
    double number(double otherwise = 0) const { return type_ == Type::number ? number_ : otherwise; }
    std::string_view text() const { return type_ == Type::string ? std::string_view(text_) : std::string_view(); }

private:
    friend class JsonReader;
    Type type_ = Type::null;
    bool flag_ = false;
    double number_ = 0;
    std::string text_;
    std::vector<std::string> keys_; // Of an object, one for each of items_.
    std::vector<Json> items_;
};

class JsonReader {
public:
    explicit JsonReader(std::string_view bytes) : bytes_(bytes) {
        if (bytes_.substr(0, 3) == "\xEF\xBB\xBF") at_ = 3;
    }
    // Nothing unless the whole text is one value, within the limits above.
    std::optional<Json> read() {
        Json result;
        if (!value(result, 0)) return std::nullopt;
        space();
        if (at_ != bytes_.size()) return std::nullopt;
        return result;
    }

private:
    void space() {
        while (at_ < bytes_.size() && (bytes_[at_] == ' ' || bytes_[at_] == '\t' || bytes_[at_] == '\r' ||
            bytes_[at_] == '\n')) ++at_;
    }
    bool take(char wanted) {
        space();
        if (at_ >= bytes_.size() || bytes_[at_] != wanted) return false;
        ++at_;
        return true;
    }
    bool word(std::string_view wanted) {
        if (bytes_.substr(at_, wanted.size()) != wanted) return false;
        at_ += wanted.size();
        return true;
    }
    bool value(Json& into, int depth) {
        space();
        if (at_ >= bytes_.size() || depth > jsonDepth) return false;
        ++values_;
        if (values_ > jsonValues) return false;
        const char first = bytes_[at_];
        if (first == '{') return object(into, depth);
        if (first == '[') return array(into, depth);
        if (first == '"') {
            into.type_ = Json::Type::string;
            return string(into.text_);
        }
        if (word("null")) return true;
        if (word("true")) {
            into.type_ = Json::Type::boolean;
            into.flag_ = true;
            return true;
        }
        if (word("false")) {
            into.type_ = Json::Type::boolean;
            into.flag_ = false;
            return true;
        }
        return number(into);
    }
    bool object(Json& into, int depth) {
        into.type_ = Json::Type::object;
        ++at_;
        if (take('}')) return true;
        do {
            space();
            std::string key;
            if (at_ >= bytes_.size() || bytes_[at_] != '"' || !string(key) || !take(':')) return false;
            Json item;
            if (!value(item, depth + 1)) return false;
            into.keys_.push_back(std::move(key));
            into.items_.push_back(std::move(item));
        } while (take(','));
        return take('}');
    }
    bool array(Json& into, int depth) {
        into.type_ = Json::Type::array;
        ++at_;
        if (take(']')) return true;
        do {
            Json item;
            if (!value(item, depth + 1)) return false;
            into.items_.push_back(std::move(item));
        } while (take(','));
        return take(']');
    }
    std::optional<char32_t> escapedUnit() {
        if (bytes_.size() - at_ < 4) return std::nullopt;
        unsigned unit = 0;
        const char* from = bytes_.data() + at_;
        const auto read = std::from_chars(from, from + 4, unit, 16);
        if (read.ec != std::errc() || read.ptr != from + 4) return std::nullopt;
        at_ += 4;
        return static_cast<char32_t>(unit);
    }
    static void appendUtf8(std::string& to, char32_t c) {
        const auto put = [&](char32_t byte) { to.push_back(static_cast<char>(byte)); };
        if (c < 0x80) put(c);
        else if (c < 0x800) {
            put(0xC0 | (c >> 6));
            put(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            put(0xE0 | (c >> 12));
            put(0x80 | ((c >> 6) & 0x3F));
            put(0x80 | (c & 0x3F));
        } else {
            put(0xF0 | (c >> 18));
            put(0x80 | ((c >> 12) & 0x3F));
            put(0x80 | ((c >> 6) & 0x3F));
            put(0x80 | (c & 0x3F));
        }
    }
    bool string(std::string& into) {
        ++at_;
        while (at_ < bytes_.size()) {
            const char c = bytes_[at_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                into.push_back(c);
                continue;
            }
            if (at_ >= bytes_.size()) return false;
            const char escape = bytes_[at_++];
            if (escape == '"' || escape == '\\' || escape == '/') into.push_back(escape);
            else if (escape == 'b') into.push_back('\b');
            else if (escape == 'f') into.push_back('\f');
            else if (escape == 'n') into.push_back('\n');
            else if (escape == 'r') into.push_back('\r');
            else if (escape == 't') into.push_back('\t');
            else if (escape == 'u') {
                auto unit = escapedUnit();
                if (!unit) return false;
                if (*unit >= 0xD800 && *unit <= 0xDBFF) {
                    const std::size_t back = at_;
                    std::optional<char32_t> low;
                    if (word("\\u")) low = escapedUnit();
                    if (low && *low >= 0xDC00 && *low <= 0xDFFF)
                        unit = 0x10000 + ((*unit - 0xD800) << 10) + (*low - 0xDC00);
                    else {
                        at_ = back;
                        unit = 0xFFFD;
                    }
                } else if (*unit >= 0xDC00 && *unit <= 0xDFFF) unit = 0xFFFD;
                appendUtf8(into, *unit);
            } else return false;
        }
        return false;
    }
    bool digit() const { return at_ < bytes_.size() && bytes_[at_] >= '0' && bytes_[at_] <= '9'; }
    bool run() {
        if (!digit()) return false;
        while (digit()) ++at_;
        return true;
    }
    bool number(Json& into) {
        const std::size_t from = at_;
        if (at_ < bytes_.size() && bytes_[at_] == '-') ++at_;
        if (at_ < bytes_.size() && bytes_[at_] == '0') ++at_;
        else if (!run()) return false;
        if (at_ < bytes_.size() && bytes_[at_] == '.') {
            ++at_;
            if (!run()) return false;
        }
        if (at_ < bytes_.size() && (bytes_[at_] == 'e' || bytes_[at_] == 'E')) {
            ++at_;
            if (at_ < bytes_.size() && (bytes_[at_] == '+' || bytes_[at_] == '-')) ++at_;
            if (!run()) return false;
        }
        into.type_ = Json::Type::number;
        const auto read = std::from_chars(bytes_.data() + from, bytes_.data() + at_, into.number_);
        return read.ec == std::errc();
    }

    std::string_view bytes_;
    std::size_t at_ = 0;
    std::size_t values_ = 0;
};

inline std::optional<Json> parseJson(std::string_view bytes) { return JsonReader(bytes).read(); }
}
