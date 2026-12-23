#pragma once

#include <string>
#include <string_view>

// The headings of the list of all apps: symbols and digits, A to Z, the ten rows of the Japanese syllabary,
// names that start with a kanji, and the rest. A kanji has no known reading here, so those stay together.
namespace dx::launcher {

inline constexpr int initialSymbol = 0, initialLatin = 1, initialKana = 27, initialKanji = 37, initialOther = 38;

inline int initialGroup(std::wstring_view name) {
    size_t at = 0;
    while (at < name.size() && (name[at] == L' ' || name[at] == 0x3000)) ++at;
    if (at == name.size()) return initialSymbol;
    wchar_t first = name[at];
    if (first >= 0xFF01 && first <= 0xFF5E) first = static_cast<wchar_t>(first - 0xFEE0); // Fullwidth forms.
    // Halfwidth katakana, and letters with a mark such as É, are read as their plain letter.
    if (first >= 0xFF66 && first <= 0xFF9D) {
        wchar_t wide[4]{};
        if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_FULLWIDTH, &first, 1, wide, 4, nullptr, nullptr, 0) > 0)
            first = wide[0];
    } else if (first >= 0xC0 && first < 0x250) {
        wchar_t parts[8]{};
        if (FoldStringW(MAP_COMPOSITE, &first, 1, parts, 8) > 0) first = parts[0];
    }
    if (first >= L'a' && first <= L'z') return initialLatin + (first - L'a');
    if (first >= L'A' && first <= L'Z') return initialLatin + (first - L'A');
    if (first < 0x80) return initialSymbol;
    if (first >= 0x30A1 && first <= 0x30F6) first = static_cast<wchar_t>(first - 0x60); // Katakana as hiragana.
    if (first >= 0x3041 && first <= 0x3096) {
        if (first == 0x3094) return initialKana;                       // ゔ with the あ row.
        if (first >= 0x3095) return initialKana + 1;                   // ゕ and ゖ with the か row.
        // The first and last kana of each row, small and voiced ones included.
        constexpr wchar_t ends[] = {0x304A, 0x3054, 0x305E, 0x3069, 0x306E, 0x307D, 0x3082, 0x3088, 0x308D, 0x3093};
        for (int row = 0; row < 10; ++row)
            if (first <= ends[row]) return initialKana + row;
    }
    if ((first >= 0x3400 && first <= 0x9FFF) || (first >= 0xF900 && first <= 0xFAFF) || first == 0x3005 ||
        (first >= 0xD840 && first <= 0xD87F)) return initialKanji;
    // Punctuation and symbols outside ASCII.
    if (first < 0x2C0 || (first >= 0x2000 && first < 0x3041)) return initialSymbol;
    return initialOther;
}

inline std::wstring initialTitle(int group) {
    if (group <= initialSymbol) return L"#";
    if (group < initialKana) return std::wstring(1, static_cast<wchar_t>(L'A' + group - initialLatin));
    if (group < initialKanji) {
        constexpr wchar_t rows[] = L"あかさたなはまやらわ";
        return std::wstring(1, rows[group - initialKana]);
    }
    return group == initialKanji ? L"漢字" : L"その他";
}
}
