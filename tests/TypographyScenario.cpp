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
    void draw(std::wstring_view text, RECT area, HFONT font, UINT flags) {
        dx::ui::fill(dc, {0, 0, width, height}, RGB(0, 0, 0));
        dx::ui::label(dc, text, area, font, RGB(255, 255, 255), flags);
        GdiFlush();
    }
    bool inked(int x, int y) const { return (pixels[y * width + x] & 0xff) > 40; }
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
    std::vector<DWORD> columns(int count) const {
        std::vector<DWORD> result;
        for (int y = 0; y < height; ++y)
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
    // Japanese checks need a Japanese face; a build machine without one still checks Latin text.
    const bool japanese = installedFace(L"Yu Gothic UI") == L"Yu Gothic UI";
    if (!japanese) std::puts("No Japanese UI face: Japanese checks skipped.");

    std::vector<std::wstring> lines{L"Luardex settings 0123", L"trailing space ", L"two\r\nlines\tand a tab"};
    if (japanese) lines.push_back(L"\u8a2d\u5b9a Luardex \u3092\u958b\u304f\u3001\u5e38\u6642\u8868\u793a");
    for (const auto& line : lines) {
        const int measured = textWidth(line, font);
        canvas.draw(line, {0, 0, 600, 60}, font, single);
        const auto wide = canvas.extent();
        check(wide.cx > 0 && wide.cx <= measured + 1, "ink stays inside the measured width");
        const auto reference = canvas.columns(measured);
        canvas.draw(line, {0, 0, measured, 60}, font, single);
        check(canvas.columns(measured) == reference, "text given exactly its measured width is not shortened");
    }

    if (japanese) {
        // A line with a fallback face keeps the baseline of a Latin line. Consolas, because its line
        // metrics differ from the Japanese face's; Segoe UI's happen to match.
        const HFONT fixed = make(21, L"Consolas");
        const int letter = textWidth(L"H", fixed);
        canvas.draw(L"H", {0, 0, 600, 60}, fixed, single);
        const auto alone = canvas.columns(letter - 2);
        canvas.draw(L"H\u6f22\u5b57", {0, 0, 600, 60}, fixed, single);
        check(canvas.columns(letter - 2) == alone, "Japanese beside Latin does not move the baseline");
        releaseResources();
        DeleteObject(fixed);
    }

    const int lineHeight = textSize(L"H", font).cy;
    check(lineHeight >= 21, "a line is at least as tall as the face");
    const std::wstring paragraph = japanese
        ? L"\u7a7a\u767d\u306e\u306a\u3044\u65e5\u672c\u8a9e\u306e\u6587\u7ae0\u306f\u3001\u679a\u306e\u5e45\u306b\u5408\u308f\u305b\u3066\u6298\u308a\u8fd4\u3055\u308c\u3001\u5165\u308a\u304d\u3089\u306a\u3044\u884c\u306f\u7701\u7565\u3055\u308c\u307e\u3059\u3002"
        : L"Wrapped text breaks between words and the last line that fits ends with an ellipsis instead of being cut.";
    const SIZE wrapped = textSize(paragraph, font, 150);
    check(wrapped.cx <= 150, "wrapped text fits the width asked for");
    check(wrapped.cy >= lineHeight * 3 && wrapped.cy % lineHeight == 0, "wrapped height is whole lines");
    // Room for two lines and half of a third: the third must not show at all.
    canvas.draw(paragraph, {0, 0, 150, lineHeight * 5 / 2}, font, DT_WORDBREAK | DT_END_ELLIPSIS);
    check(canvas.inkedRows(0, lineHeight) > 0 && canvas.inkedRows(lineHeight, lineHeight * 2) > 0, "two lines are drawn");
    check(canvas.inkedRows(lineHeight * 2, Canvas::height) == 0, "a partial line is not drawn");

    // Drawing and measuring many different strings keeps no GDI objects.
    canvas.draw(L"warm up", {0, 0, 600, 60}, font, single);
    const DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 0; i < 600; ++i) {
        const auto text = L"item " + std::to_wstring(i);
        canvas.draw(text, {0, 0, 200, 60}, font, single);
        textWidth(text, font);
    }
    const DWORD after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    check(after <= before + 2, "GDI object count does not grow");

    releaseResources();
    DeleteObject(font);
    if (!failures) std::puts("typography: ok");
    return failures ? 1 : 0;
}
