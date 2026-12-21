// Text is measured and drawn by the same path: checks the pixels label() leaves in a bitmap.
#include "graphics/design.h"
#include <cstdio>
#include <string>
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
