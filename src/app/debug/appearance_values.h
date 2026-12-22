#pragma once

#include <cwctype>
#include <optional>
#include <string>
#include <string_view>

namespace dx::debug {

// Colours as the appearance editor of the debug menu shows them: #RRGGBB, in the byte order of COLORREF.
inline std::wstring formatColor(unsigned long color) {
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    std::wstring text = L"#";
    for (unsigned shift : {0u, 8u, 16u}) {
        const auto byte = (color >> shift) & 0xff;
        text += digits[byte >> 4];
        text += digits[byte & 0xf];
    }
    return text;
}

// Accepts #RRGGBB or RRGGBB, with spaces around it, in either case. Anything else is not a colour.
inline std::optional<unsigned long> parseColor(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front())) text.remove_prefix(1);
    while (!text.empty() && std::iswspace(text.back())) text.remove_suffix(1);
    if (!text.empty() && text.front() == L'#') text.remove_prefix(1);
    if (text.size() != 6) return std::nullopt;
    unsigned long rgb = 0;
    for (wchar_t c : text) {
        unsigned digit;
        if (c >= L'0' && c <= L'9') digit = c - L'0';
        else if (c >= L'a' && c <= L'f') digit = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F') digit = c - L'A' + 10;
        else return std::nullopt;
        rgb = rgb << 4 | digit;
    }
    // Text is red first; COLORREF keeps red in the low byte.
    return (rgb >> 16 & 0xff) | (rgb & 0xff00) | (rgb & 0xff) << 16;
}

// RGB(r,g,b) as it would be written in design.h.
inline std::wstring rgbLiteral(unsigned long color) {
    return L"RGB(" + std::to_wstring(color & 0xff) + L"," + std::to_wstring(color >> 8 & 0xff) + L"," +
        std::to_wstring(color >> 16 & 0xff) + L")";
}

// Font weights step by 100 between thin and black, as the editor's slider moves.
inline int snapWeight(int weight) {
    const int snapped = (weight + 50) / 100 * 100;
    return snapped < 100 ? 100 : snapped > 900 ? 900 : snapped;
}

}
