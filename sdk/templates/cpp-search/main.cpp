// Launcher search candidates made from the typed text alone: arithmetic, unit conversion and two commands.
// Nothing is sent anywhere, the text is not logged or kept, and choosing a result only copies it.
#include "luardex_plugin.h"
#include <windows.h>
#include <objbase.h>
#include <cmath>
#include <cwchar>
#include <map>
#include <optional>

namespace {
// Full-width digits and signs, as a Japanese keyboard gives them, are read like their ASCII forms.
std::wstring normalized(std::wstring_view text) {
    std::wstring result;
    for (wchar_t c : text) {
        if (c >= 0xFF01 && c <= 0xFF5E) c = static_cast<wchar_t>(c - 0xFEE0);
        else if (c == 0x3000) c = L' ';
        else if (c == 0x00D7) c = L'*';
        else if (c == 0x00F7) c = L'/';
        result.push_back(static_cast<wchar_t>(towlower(c)));
    }
    return result;
}

// + - * / and parentheses over decimal numbers. Nothing else is evaluated.
class Arithmetic {
public:
    explicit Arithmetic(std::wstring_view text) : text_(text) {}
    // Empty unless the whole text is a sum with at least one operator.
    std::optional<double> value() {
        const double result = sum();
        skip();
        if (failed_ || at_ != text_.size() || !operators_ || !std::isfinite(result)) return std::nullopt;
        return result;
    }

private:
    void skip() {
        while (at_ < text_.size() && text_[at_] == L' ') ++at_;
    }
    bool take(wchar_t wanted) {
        skip();
        if (at_ >= text_.size() || text_[at_] != wanted) return false;
        ++at_;
        return true;
    }
    double sum() {
        double result = product();
        while (!failed_) {
            if (take(L'+')) result += product();
            else if (take(L'-')) result -= product();
            else break;
            ++operators_;
        }
        return result;
    }
    double product() {
        double result = factor();
        while (!failed_) {
            if (take(L'*')) result *= factor();
            else if (take(L'/')) result /= factor();
            else break;
            ++operators_;
        }
        return result;
    }
    double factor() {
        if (failed_) return fail();
        ++depth_;
        if (depth_ > 32) return fail();
        double result = 0;
        if (take(L'-')) result = -factor();
        else if (take(L'+')) result = factor();
        else if (take(L'(')) {
            result = sum();
            if (!take(L')')) return fail();
        } else result = number();
        --depth_;
        return result;
    }
    double number() {
        skip();
        const size_t from = at_;
        while (at_ < text_.size() && (iswdigit(text_[at_]) || text_[at_] == L'.')) ++at_;
        const std::wstring digits{text_.substr(from, at_ - from)};
        wchar_t* end = nullptr;
        const double result = digits.empty() ? 0 : wcstod(digits.c_str(), &end);
        if (digits.empty() || *end) return fail();
        return result;
    }
    double fail() {
        failed_ = true;
        return 0;
    }
    std::wstring_view text_;
    size_t at_{};
    int depth_{}, operators_{};
    bool failed_{};
};

std::wstring shown(double value) {
    wchar_t text[64]{};
    swprintf_s(text, L"%.10g", value);
    return text;
}

struct Unit {
    const wchar_t *from, *to;
    double factor, offset; // to = from * factor + offset
};
constexpr Unit units[]{{L"km", L"mi", 0.621371192, 0}, {L"mi", L"km", 1.609344, 0}, {L"m", L"ft", 3.280839895, 0},
    {L"ft", L"m", 0.3048, 0}, {L"cm", L"in", 0.393700787, 0}, {L"in", L"cm", 2.54, 0}, {L"kg", L"lb", 2.204622622, 0},
    {L"lb", L"kg", 0.45359237, 0}, {L"c", L"f", 1.8, 32}, {L"f", L"c", 1 / 1.8, -32 / 1.8}};

// "12 km", "32f": the value in the other unit.
std::optional<std::pair<std::wstring, std::wstring>> converted(const std::wstring& text) {
    wchar_t* end = nullptr;
    const double value = wcstod(text.c_str(), &end);
    if (end == text.c_str() || !std::isfinite(value)) return std::nullopt;
    std::wstring unit;
    for (; *end; ++end)
        if (*end != L' ') unit.push_back(*end);
    for (const auto& each : units)
        if (unit == each.from)
            return std::pair{shown(value * each.factor + each.offset) + L" " + each.to, shown(value) + L" " + each.from};
    return std::nullopt;
}

std::wstring now() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t text[32]{};
    swprintf_s(text, L"%04u-%02u-%02u %02u:%02u", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute);
    return text;
}

std::wstring uuid() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) return {};
    wchar_t text[40]{};
    swprintf_s(text, L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", id.Data1, id.Data2, id.Data3, id.Data4[0],
        id.Data4[1], id.Data4[2], id.Data4[3], id.Data4[4], id.Data4[5], id.Data4[6], id.Data4[7]);
    return text;
}

// The clipboard needs a window of this process as its owner.
void copy(const std::wstring& text) {
    const HWND owner = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (!owner) return;
    if (OpenClipboard(owner)) {
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        void* target = memory ? GlobalLock(memory) : nullptr;
        bool stored = false;
        if (target) {
            std::memcpy(target, text.c_str(), bytes);
            GlobalUnlock(memory);
            stored = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
        }
        if (!stored && memory) GlobalFree(memory); // Once stored, the clipboard owns it.
        CloseClipboard();
    }
    DestroyWindow(owner);
}
} // namespace

int main() {
    // What each result shown now would copy.
    std::map<std::wstring, std::wstring, std::less<>> offered;
    luardex::Plugin plugin;
    plugin.search = [&](std::wstring_view query) {
        offered.clear();
        luardex::Results results;
        const auto add = [&](const wchar_t* id, const std::wstring& title, const std::wstring& description,
            const wchar_t* category, wchar_t glyph) {
            results.add(id, title, description, category, glyph);
            offered[id] = title;
        };
        const std::wstring text = normalized(query);
        if (const auto sum = Arithmetic(text).value()) add(L"sum", shown(*sum), L"選ぶと結果をコピー", L"計算", 0xE8EF);
        if (const auto other = converted(text))
            add(L"unit", other->first, other->second + L" の換算。選ぶとコピー", L"単位換算", 0xE8EF);
        if (text == L"now" || text == L"日時") add(L"now", now(), L"現在の日時。選ぶとコピー", L"コマンド", 0xE787);
        if (text == L"uuid" || text == L"guid")
            if (const auto made = uuid(); !made.empty())
                add(L"uuid", made, L"新しい UUID。選ぶとコピー", L"コマンド", 0xE8C8);
        return results;
    };
    plugin.activate = [&](std::wstring_view id) {
        if (const auto found = offered.find(id); found != offered.end()) copy(found->second);
    };
    return luardex::run(plugin);
}
