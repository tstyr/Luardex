// Text is measured and drawn by the same path: checks the pixels label() leaves in a bitmap.
#include "graphics/design.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAILED: %s\n", what); ++failures; }
}

struct Canvas {
    static constexpr int width = 640, height = 200;
    HDC dc{};
    HBITMAP bitmap{};
    DWORD* pixels{};
    Canvas() {
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
        SelectObject(dc, bitmap);
    }
    ~Canvas() { DeleteDC(dc); DeleteObject(bitmap); }
    void draw(std::wstring_view text, RECT area, HFONT font, UINT flags,
        COLORREF background = RGB(0, 0, 0), COLORREF foreground = RGB(255, 255, 255)) {
        dx::ui::fill(dc, {0, 0, width, height}, background);
        dx::ui::label(dc, text, area, font, foreground, flags);
        GdiFlush();
        paper = GetBValue(background);
    }
    int paper{};
    bool inked(int x, int y) const {
        return std::abs(static_cast<int>(pixels[y * width + x] & 0xff) - paper) > 40;
    }
    // One past the last inked column and row.
    SIZE extent() const {
        SIZE result{};
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                if (inked(x, y)) { result.cx = std::max<LONG>(result.cx, x + 1); result.cy = y + 1; }
        return result;
    }
    int inkedRows(int top, int bottom) const {
        int count = 0;
        for (int y = top; y < bottom; ++y)
            for (int x = 0; x < width; ++x)
                if (inked(x, y)) { ++count; break; }
        return count;
    }
    std::vector<DWORD> columns(int count, int rows = height) const {
        std::vector<DWORD> result;
        for (int y = 0; y < rows; ++y)
            result.insert(result.end(), pixels + y * width, pixels + y * width + count);
        return result;
    }
};

HFONT make(int size, const wchar_t* face) {
    return CreateFontW(-size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
}
}

int main() {
    using namespace dx::ui;
    check(installedFace(L"Segoe UI") == L"Segoe UI", "an installed face is kept");
    check(installedFace(L"No Such Face 4821") == L"Segoe UI", "a missing face falls back");
    check(installedFace(L"") == L"Segoe UI", "an empty face falls back");

    constexpr std::array<const wchar_t*, 3> preferred{L"Segoe UI", L"Yu Gothic UI", L"Meiryo UI"};
    const std::vector<std::wstring> ordered = orderFaces(
        {L"zeta", L"Meiryo UI", L"Alpha", L"beta", L"Segoe UI", L"Alpha", L"Face 10", L"Face 9"}, preferred);
    check(ordered == std::vector<std::wstring>{L"Segoe UI", L"Meiryo UI", L"Alpha", L"beta", L"Face 9", L"Face 10", L"zeta"},
        "present preferred faces lead, the rest follow in natural order once each");
    check(orderFaces({}, preferred).empty(), "a missing preferred face is not invented");

    const auto listStarted = std::chrono::steady_clock::now();
    const auto faces = installedFaces(preferred);
    const auto listMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - listStarted).count();
    std::printf("Installed faces: %zu in %.1f ms\n", faces.size(), listMs);
    check(!faces.empty() && faces.front() == L"Segoe UI", "Segoe UI leads the installed faces");
    // A saved recommended face must match its entry, or it would be listed twice under two names.
    size_t next = 1;
    for (const auto name : {L"Yu Gothic UI", L"Meiryo UI"}) {
        if (installedFace(name) != name) continue;
        check(next < faces.size() && faces[next] == name, "an installed recommended face keeps its place and name");
        ++next;
    }
    check(std::ranges::find(faces, L"Segoe Fluent Icons") == faces.end() &&
        std::ranges::find(faces, L"Segoe MDL2 Assets") == faces.end(), "icon fonts are not offered");
    bool drawable = true, named = true;
    for (const auto& name : faces) {
        if (!installedPair(name) && installedFace(name) != name) {
            drawable = false;
            std::fprintf(stderr, "Listed face would fall back: %ls\n", name.c_str());
        }
        if (name.empty() || name.front() == L'@' || name.size() >= LF_FACESIZE) named = false;
    }
    check(drawable, "every listed face is kept as named");
    check(named, "listed faces fit a setting and are not vertical variants");
    check(std::ranges::find(faces, L"Marlett") == faces.end() && std::ranges::find(faces, L"Wingdings") == faces.end(),
        "symbol fonts are not offered");
    check(std::ranges::find(faces, L"Courier") == faces.end() && std::ranges::find(faces, L"Modern") == faces.end(),
        "raster and vector fonts are not offered");
    auto unique = faces;
    std::ranges::sort(unique);
    check(std::ranges::adjacent_find(unique) == unique.end(), "each face is listed once");

    const std::wstring pair = robotoNoto.name;
    const bool latinInstalled = installedFace(robotoNoto.latin) == robotoNoto.latin;
    const bool japaneseInstalled = installedFace(robotoNoto.japanese) == robotoNoto.japanese;
    check(installedFace(pair) == (latinInstalled ? robotoNoto.latin : L"Segoe UI"), "a pair names its Latin face for fonts");
    check((installedPair(pair) != nullptr) == (latinInstalled && japaneseInstalled), "a pair needs both of its faces");
    check(!installedPair(L"Segoe UI"), "a single face is not a pair");
    const std::array<const wchar_t*, 2> withPair{L"Segoe UI", robotoNoto.name};
    const auto pairFaces = installedFaces(withPair);
    const auto listed = std::ranges::find(pairFaces, pair);
    check(installedPair(pair) ? listed == pairFaces.begin() + 1 : listed == pairFaces.end(),
        "a pair is listed in its place only when both of its faces are installed");

    Canvas canvas;
    const HFONT font = make(21, L"Segoe UI");
    constexpr UINT single = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS;
    const wchar_t* japaneseFace = nullptr;
    for (const auto candidate : {L"Yu Gothic UI", L"Meiryo UI"}) {
        if (installedFace(candidate) == candidate) { japaneseFace = candidate; break; }
    }
    if (!japaneseFace) std::puts("No Japanese UI face: Japanese checks skipped.");

    std::vector<std::wstring> lines{L"Luardex settings 0123", L"trailing space ", L"two\r\nlines\tand a tab"};
    if (japaneseFace) lines.push_back(L"\u8a2d\u5b9a Luardex \u3092\u958b\u304f\u3001\u5e38\u6642\u8868\u793a");
    for (const auto& line : lines) {
        const int measured = textWidth(line, font);
        canvas.draw(line, {0, 0, 600, 60}, font, single);
        const auto wide = canvas.extent();
        check(wide.cx > 0 && wide.cx <= measured + 1, "ink stays inside the measured width");
        const auto reference = canvas.columns(measured);
        canvas.draw(line, {0, 0, measured, 60}, font, single);
        check(canvas.columns(measured) == reference, "text given exactly its measured width is not shortened");
    }

    if (japaneseFace) {
        const auto sample = L"\u304b\u306a\u6f22\u5b57";
        const HFONT fallback = make(21, japaneseFace);
        canvas.draw(sample, {0, 0, 300, 60}, fallback, single);
        const auto expected = canvas.columns(300);
        canvas.draw(sample, {0, 0, 300, 60}, font, single);
        check(canvas.columns(300) == expected, "Japanese uses the preferred installed fallback");
        check(textWidth(sample, font) == textWidth(sample, fallback), "measurement uses the same Japanese fallback");
        DeleteObject(fallback);
    }

    // Kana, kanji and full-width punctuation follow the chosen pair; Latin text and other choices do not change.
    const auto drawn = [&](const wchar_t* text, HFONT with) {
        canvas.draw(text, {0, 0, 300, 60}, with, single);
        return canvas.columns(300);
    };
    const auto kana = L"\u8a2d\u5b9a\u3092\u958b\u304f\uff08\uff01\uff09\u3001";
    const auto usualKana = drawn(kana, font), usualLatin = drawn(L"Ag 0123", font);
    const int usualWidth = textWidth(kana, font);
    useJapaneseFace(pair);
    check(drawn(L"Ag 0123", font) == usualLatin, "a pair leaves Latin text to the font");
    if (japaneseInstalled) {
        const HFONT japanese = make(21, robotoNoto.japanese);
        const auto expected = drawn(kana, japanese);
        check(drawn(kana, font) == expected && (!japaneseFace || expected != usualKana), "a pair draws Japanese with its own face");
        check(textWidth(kana, font) == textWidth(kana, japanese), "measurement uses the pair's Japanese face");
        DeleteObject(japanese);
    } else {
        check(drawn(kana, font) == usualKana, "a pair without its Japanese face keeps the default order");
        std::puts("No Noto Sans JP: the pair's Japanese checks skipped.");
    }
    useJapaneseFace(L"Segoe UI");
    check(drawn(kana, font) == usualKana && textWidth(kana, font) == usualWidth, "another choice restores the default order");

    // GDI draws the text of an EDIT control. Without grey levels between ink and paper its edges are jagged.
    if (japaneseFace) {
        const auto smooth = [&](std::wstring_view text, HFONT with) {
            fill(canvas.dc, {0, 0, Canvas::width, Canvas::height}, RGB(0, 0, 0));
            const auto previous = SelectObject(canvas.dc, with);
            SetTextColor(canvas.dc, RGB(255, 255, 255));
            SetBkMode(canvas.dc, TRANSPARENT);
            TextOutW(canvas.dc, 4, 4, text.data(), static_cast<int>(text.size()));
            GdiFlush();
            SelectObject(canvas.dc, previous);
            auto levels = canvas.columns(Canvas::width);
            std::ranges::sort(levels);
            levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
            return levels.size() > 4;
        };
        for (const auto name : {L"Segoe UI", L"Yu Gothic UI", L"Meiryo UI", robotoNoto.name, robotoNoto.latin, L"No Such Face 4821"})
            for (const UINT dpi : {96, 120, 144, 192}) {
                const int size = dx::dip(14, dpi);
                const HFONT input = createInputFont(name, size, FW_NORMAL);
                const bool japanese = smooth(kana, input), latin = smooth(L"Ag 0123", input);
                if (!japanese || !latin) std::fprintf(stderr, "Jagged input text: %ls at %d px\n", name, size);
                check(japanese && latin, "text in an input field is smoothed");
                DeleteObject(input);
            }
    }

    const HFONT missing = make(21, L"No Such Face 4821");
    canvas.draw(lines.back(), {0, 0, 300, 60}, missing, single);
    const auto missingFaceInk = canvas.columns(300);
    canvas.draw(lines.back(), {0, 0, 300, 60}, font, single);
    check(canvas.columns(300) == missingFaceInk, "a missing primary family draws with Segoe UI");
    DeleteObject(missing);

    const std::wstring line = japaneseFace ? L"Ag\u304b\u6f22\u5b57\u30fc" : L"Ag plain";
    const std::wstring paragraph = japaneseFace
        ? L"\u7a7a\u767d\u306e\u306a\u3044\u65e5\u672c\u8a9e\u306e\u6587\u7ae0\u306f\u3001\u679a\u306e\u5e45\u306b\u5408\u308f\u305b\u3066\u6298\u308a\u8fd4\u3055\u308c\u3001\u5165\u308a\u304d\u3089\u306a\u3044\u884c\u306f\u7701\u7565\u3055\u308c\u307e\u3059\u3002"
        : L"Wrapped text breaks between words and the last line that fits ends with an ellipsis instead of being cut.";
    const SIZE wrapped = textSize(paragraph, font, 150);
    check(wrapped.cx <= 150 && wrapped.cy > textSize(paragraph, font).cy, "the paragraph wraps to the requested width");

    constexpr UINT wrap = DT_WORDBREAK | DT_END_ELLIPSIS;
    const int partialHeight = wrapped.cy / 2;
    canvas.draw(paragraph, {0, 0, 150, partialHeight}, font, DT_WORDBREAK);
    const auto withoutEllipsis = canvas.columns(150);
    canvas.draw(paragraph, {0, 0, 150, partialHeight}, font, wrap);
    check(canvas.columns(150) != withoutEllipsis, "a wrapped paragraph shows an ellipsis when it overflows");
    for (const UINT dpi : {96, 120, 144, 192}) {
        // Consolas has tighter line metrics than the Japanese UI faces.
        const HFONT scaled = make(dx::dip(14, dpi), L"Consolas");
        const int wrapWidth = dx::dip(120, dpi);
        const SIZE one = textSize(line, scaled);
        const auto twoLines = line + L"\n" + line;
        const auto threeLines = twoLines + L"\n" + line;
        const SIZE two = textSize(twoLines, scaled, wrapWidth);
        check(one.cy >= dx::dip(14, dpi) && two.cy > one.cy, "text height includes whole lines");
        check(two.cx <= wrapWidth && textSize(threeLines, scaled, wrapWidth).cy > two.cy, "wrapped text fits the width");
        for (const auto* theme : {&night, &day}) {
            canvas.draw(twoLines, {0, 0, wrapWidth, Canvas::height}, scaled, wrap, theme->base, theme->text);
            const auto roomy = canvas.columns(wrapWidth);
            const auto firstLine = canvas.columns(wrapWidth, one.cy);
            canvas.draw(line, {0, 0, wrapWidth, one.cy}, scaled, DT_SINGLELINE, theme->base, theme->text);
            check(canvas.columns(wrapWidth, one.cy) == firstLine, "single and wrapped text place mixed glyphs on the same baseline");
            canvas.draw(twoLines, {0, 0, wrapWidth, two.cy}, scaled, wrap, theme->base, theme->text);
            check(canvas.columns(wrapWidth) == roomy, "the measured height preserves all ink");
            check(canvas.inkedRows(0, one.cy) > 0 && canvas.inkedRows(one.cy, two.cy) > 0, "two lines are drawn");
            canvas.draw(threeLines, {0, 0, wrapWidth, two.cy + one.cy / 2}, scaled, wrap, theme->base, theme->text);
            check(canvas.inkedRows(one.cy, two.cy) > 0, "the last full line is drawn");
            check(canvas.inkedRows(two.cy, Canvas::height) == 0, "a partial line is not drawn");
            canvas.draw(threeLines, {0, 0, wrapWidth, two.cy + one.cy / 2}, scaled, DT_WORDBREAK, theme->base, theme->text);
            check(canvas.inkedRows(two.cy, Canvas::height) == 0, "wrapped text without an ellipsis also draws only full lines");
            canvas.draw(threeLines, {0, 0, wrapWidth, one.cy / 2}, scaled, wrap, theme->base, theme->text);
            check(canvas.extent().cy == 0, "a wrapped label with no room for a full line draws no partial text");
        }
        DeleteObject(scaled);
    }

    // Parts drawn in one pass look as they do in a pass each. Text leaves the same pixels. A curve away from the
    // corner of the pass can round an edge pixel differently, as its coordinates are no longer the same numbers.
    for (const auto* theme : {&night, &day}) {
        for (const UINT dpi : {96, 144, 192}) {
            const HFONT ramp = make(dx::dip(12, dpi), L"Segoe UI");
            const auto unit = [dpi](int value) { return dx::dip(value, dpi); };
            const RECT area{0, 0, unit(99), unit(38)};
            const auto texts = [&] {
                label(canvas.dc, L"CPU", {unit(36), unit(3), unit(91), unit(19)}, ramp, theme->quiet, single);
                label(canvas.dc, L"100%", {unit(36), unit(3), unit(91), unit(19)}, ramp, theme->text, single | DT_RIGHT);
                // Cut by its own area, as when Direct2D is bound to it alone.
                label(canvas.dc, L"a line wider than its area", {unit(36), unit(19), unit(60), unit(35)}, ramp,
                    theme->text, DT_SINGLELINE);
            };
            const auto icons = [&] {
                icon(canvas.dc, Glyph::chart, {unit(9), unit(9), unit(29), unit(29)}, theme->text);
                icon(canvas.dc, Glyph::wifi, {unit(70), unit(18), unit(90), unit(38)}, theme->accent);
            };
            const auto drawnBy = [&](const std::function<void()>& paint) {
                fill(canvas.dc, {0, 0, Canvas::width, Canvas::height}, theme->card);
                fill(canvas.dc, area, theme->base);
                paint();
                GdiFlush();
                return canvas.columns(Canvas::width);
            };
            // Pixels that differ, or all of them when one differs by more than an edge's rounding.
            const auto apart = [](const std::vector<DWORD>& a, const std::vector<DWORD>& b) {
                size_t count = 0;
                for (size_t i = 0; i < a.size(); ++i) {
                    for (int shift = 0; shift < 24; shift += 8)
                        if (std::abs(static_cast<int>(a[i] >> shift & 0xff) - static_cast<int>(b[i] >> shift & 0xff)) > 24)
                            return a.size();
                    if ((a[i] & 0xffffff) != (b[i] & 0xffffff)) ++count;
                }
                return count;
            };
            const auto blank = drawnBy([] {});
            const auto separate = drawnBy(texts);
            check(separate != blank, "the texts draw");
            check(drawnBy([&] { onePass(canvas.dc, area, texts); }) == separate, "one pass draws text to the same pixels");
            const auto drawnIcons = drawnBy(icons);
            check(drawnIcons != blank, "the icons draw");
            check(apart(drawnBy([&] { onePass(canvas.dc, area, icons); }), drawnIcons) <= 8,
                "one pass draws icons alike");
            check(drawnBy(texts) == separate, "drawing after a pass is unchanged");
            DeleteObject(ramp);
        }
    }

    // Drawing and measuring many different strings keeps no GDI objects.
    canvas.draw(L"warm up", {0, 0, 600, 60}, font, single);
    const DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    check(before > 0, "GDI object count is available");
    for (int batch = 0; batch < 3; ++batch) {
        for (int i = 0; i < 200; ++i) {
            const auto text = line + L" " + std::to_wstring(batch * 200 + i);
            canvas.draw(text, {0, 0, 200, 60}, font, single);
            textWidth(text, font);
        }
        const DWORD after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        check(after == before, "GDI object count stays stable across layout cache evictions");
        std::printf("GDI objects after %d strings: %lu (initially %lu)\n", (batch + 1) * 200, after, before);
    }

    releaseResources();
    DeleteObject(font);
    if (!failures) std::puts("typography: ok");
    return failures ? 1 : 0;
}
