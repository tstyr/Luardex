#pragma once
// A title or an artist name can hold control characters, which the host refuses, and can be long: the host
// wraps text onto more lines, which would push the buttons out of the widget.
#include <string>
#include <string_view>

// At most this many columns wide, counting an East Asian character as two; "…" marks a cut.
inline std::wstring shown(std::wstring_view value, size_t columns = 40) {
    std::wstring result;
    size_t used = 0;
    for (size_t index = 0; index < value.size(); ++index) {
        wchar_t character = value[index];
        if (character < 0x20 || character == 0x7F) character = L' ';
        const bool pair = character >= 0xD800 && character <= 0xDBFF && index + 1 < value.size() &&
            value[index + 1] >= 0xDC00 && value[index + 1] <= 0xDFFF;
        const size_t width = pair || character >= 0x1100 ? 2 : 1;
        // Room for the "…" is kept unless this is the end.
        const bool last = index + (pair ? 2 : 1) >= value.size();
        if (used + width > (last ? columns : columns - 1)) {
            result += L'\u2026';
            break;
        }
        used += width;
        result += character;
        if (pair) result += value[++index];
    }
    return result;
}
