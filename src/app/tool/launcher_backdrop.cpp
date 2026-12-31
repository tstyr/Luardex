#include "app/tool/launcher_backdrop.h"

#include "core/background.h"
#include "core/worker_apartment.h"
#include "graphics/design.h"

#include <shobjidl.h>
#include <wincodec.h>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <winrt/base.h>

namespace dx::launcher {
namespace {
// A little more than is asked for, so that rounding never decides.
constexpr double need = backdropContrast + .01, toneNeed = backdropContrast + .12;

double linear(int channel) {
    const double v = channel / 255.;
    return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
}
double luminance(COLORREF color) {
    return .2126 * linear(GetRValue(color)) + .7152 * linear(GetGValue(color)) + .0722 * linear(GetBValue(color));
}
COLORREF colorOf(DWORD pixel) { return RGB(pixel >> 16 & 255, pixel >> 8 & 255, pixel & 255); }
DWORD pixelOf(COLORREF color) { return static_cast<DWORD>(GetRValue(color)) << 16 | static_cast<DWORD>(GetGValue(color)) << 8 | GetBValue(color); }

// The contrast of text on a colour and on the plate over it, from tables: asked once for every pixel of a screen.
struct Guard {
    Guard(const BackdropTone& tone, double least) : base(tone.base) {
        const double text = luminance(tone.text) + .05;
        darker = text / least;
        lighter = text * least;
        constexpr double weights[]{.2126, .7152, .0722};
        const int channels[3]{GetRValue(tone.text), GetGValue(tone.text), GetBValue(tone.text)};
        for (int channel = 0; channel < 3; ++channel)
            for (int value = 0; value < 256; ++value) {
                direct[channel][value] = weights[channel] * linear(value);
                // Rounded as ui::mix rounds, which draws the plate.
                plate[channel][value] = weights[channel] * linear(static_cast<int>(std::lround(value + (channels[channel] - value) * backdropPlate)));
            }
    }
    bool enough(double background) const {
        // Compare against the two luminance thresholds without dividing at every pixel.
        return background + .05 <= darker || background + .05 >= lighter;
    }
    bool readable(int r, int g, int b) const {
        return enough(direct[0][r] + direct[1][g] + direct[2][b]) &&
            enough(plate[0][r] + plate[1][g] + plate[2][b]);
    }
    // Towards the base colour, no further than is needed.
    DWORD fixed(int r, int g, int b) const {
        constexpr int steps = 16;
        const int to[3]{GetRValue(base), GetGValue(base), GetBValue(base)};
        for (int step = 0; step < steps; ++step) {
            if (readable(r, g, b)) break;
            const int left = steps - step;
            r += (to[0] - r) / left; g += (to[1] - g) / left; b += (to[2] - b) / left;
        }
        return static_cast<DWORD>(r) << 16 | static_cast<DWORD>(g) << 8 | static_cast<DWORD>(b);
    }
    COLORREF base;
    double darker, lighter;
    double direct[3][256], plate[3][256];
};

void boxBlur(BackdropPixels& pixels, int width, int height, int radius, bool across) {
    const int length = across ? width : height, lines = across ? height : width;
    if (length < 2 || radius < 1) return;
    std::vector<DWORD> line(static_cast<size_t>(length));
    const int span = 2 * radius + 1;
    for (int at = 0; at < lines; ++at) {
        const auto pixel = [&](int index) -> DWORD& {
            index = std::clamp(index, 0, length - 1);
            return across ? pixels[static_cast<size_t>(at) * width + index] : pixels[static_cast<size_t>(index) * width + at];
        };
        int sum[3]{};
        for (int index = -radius; index <= radius; ++index) {
            const auto value = pixel(index);
            sum[0] += value >> 16 & 255; sum[1] += value >> 8 & 255; sum[2] += value & 255;
        }
        for (int index = 0; index < length; ++index) {
            line[index] = static_cast<DWORD>((sum[0] + span / 2) / span) << 16 | static_cast<DWORD>((sum[1] + span / 2) / span) << 8 |
                static_cast<DWORD>((sum[2] + span / 2) / span);
            const auto gone = pixel(index - radius), next = pixel(index + radius + 1);
            sum[0] += static_cast<int>(next >> 16 & 255) - static_cast<int>(gone >> 16 & 255);
            sum[1] += static_cast<int>(next >> 8 & 255) - static_cast<int>(gone >> 8 & 255);
            sum[2] += static_cast<int>(next & 255) - static_cast<int>(gone & 255);
        }
        for (int index = 0; index < length; ++index) pixel(index) = line[index];
    }
}

HBITMAP canvas(int width, int height, DWORD** bits) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height; info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    void* data{};
    const auto bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &data, nullptr, 0);
    if (bits) *bits = static_cast<DWORD*>(data);
    return bitmap;
}

// The middle of a picture from the shell, at the tiny size.
bool shrink(HBITMAP picture, SIZE size, BackdropPixels& out) {
    BITMAP data{};
    if (!GetObjectW(picture, sizeof(data), &data) || data.bmWidth <= 0 || data.bmHeight <= 0) return false;
    const auto source = CreateCompatibleDC(nullptr), target = CreateCompatibleDC(nullptr);
    DWORD* bits{};
    const auto bitmap = source && target ? canvas(size.cx, size.cy, &bits) : nullptr;
    bool ok = false;
    if (bitmap) {
        const auto oldSource = SelectObject(source, picture), oldTarget = SelectObject(target, bitmap);
        const double wanted = static_cast<double>(size.cx) / size.cy, given = static_cast<double>(data.bmWidth) / data.bmHeight;
        const int wide = given > wanted ? std::max(1, static_cast<int>(data.bmHeight * wanted)) : data.bmWidth;
        const int tall = given < wanted ? std::max(1, static_cast<int>(data.bmWidth / wanted)) : data.bmHeight;
        SetStretchBltMode(target, HALFTONE);
        SetBrushOrgEx(target, 0, 0, nullptr);
        ok = StretchBlt(target, 0, 0, size.cx, size.cy, source, (data.bmWidth - wide) / 2, (data.bmHeight - tall) / 2, wide, tall, SRCCOPY) != FALSE;
        GdiFlush();
        if (ok) {
            out.assign(bits, bits + static_cast<size_t>(size.cx) * size.cy);
            for (auto& pixel : out) pixel &= 0xFFFFFF;
        }
        SelectObject(source, oldSource); SelectObject(target, oldTarget);
        DeleteObject(bitmap);
    }
    if (source) DeleteDC(source);
    if (target) DeleteDC(target);
    return ok;
}

// Explorer can be set to show icons only, and then the shell has no picture. The file is read here then.
bool decode(const std::wstring& file, SIZE size, BackdropPixels& out) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT wide{}, tall{};
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&wide, &tall)) || !wide || !tall) return false;
    const double scale = std::max(static_cast<double>(size.cx) / wide, static_cast<double>(size.cy) / tall);
    const UINT fullWide = std::max<UINT>(size.cx, static_cast<UINT>(std::lround(wide * scale)));
    const UINT fullTall = std::max<UINT>(size.cy, static_cast<UINT>(std::lround(tall * scale)));
    const WICRect middle{static_cast<INT>(fullWide - size.cx) / 2, static_cast<INT>(fullTall - size.cy) / 2, size.cx, size.cy};
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapClipper> clipper;
    ComPtr<IWICFormatConverter> converter;
    out.assign(static_cast<size_t>(size.cx) * size.cy, 0);
    if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(frame.Get(), fullWide, fullTall, WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateBitmapClipper(&clipper)) || FAILED(clipper->Initialize(scaler.Get(), &middle)) ||
        FAILED(factory->CreateFormatConverter(&converter)) || FAILED(converter->Initialize(clipper.Get(), GUID_WICPixelFormat32bppBGR,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(converter->CopyPixels(nullptr, static_cast<UINT>(size.cx) * 4, static_cast<UINT>(out.size() * 4),
            reinterpret_cast<BYTE*>(out.data())))) return false;
    for (auto& pixel : out) pixel &= 0xFFFFFF;
    return true;
}

// The picture that Windows shows on the desktop.
// Empty where the desktop is a plain colour; nothing where Windows does not answer.
std::optional<std::wstring> systemWallpaper() {
    wchar_t path[MAX_PATH]{};
    const bool answered = SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(std::size(path)), path, 0) != FALSE;
    if (answered && path[0]) return path;
    std::optional<std::wstring> found;
    if (answered) found.emplace();
    ComPtr<IDesktopWallpaper> desktop;
    if (SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktop)))) {
        PWSTR value{};
        if (SUCCEEDED(desktop->GetWallpaper(nullptr, &value)) && value) found = value;
        CoTaskMemFree(value);
    }
    return found;
}

// Tells one state of a file from the next: Windows writes a new wallpaper to the same path.
std::wstring stampOf(const std::wstring& file) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data)) return {};
    return file + L'|' + std::to_wstring(data.ftLastWriteTime.dwHighDateTime) + L'.' + std::to_wstring(data.ftLastWriteTime.dwLowDateTime) +
        L'.' + std::to_wstring(data.nFileSizeLow);
}

bool load(const std::wstring& file, SIZE size, BackdropPixels& out) {
    ComPtr<IShellItemImageFactory> shell;
    HBITMAP bitmap{};
    // Twice the size that is kept: HALFTONE averages it down, which a thumbnail at the very size would not allow.
    if (SUCCEEDED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&shell))))
        shell->GetImage({size.cx * 2, size.cy * 2}, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &bitmap);
    if (bitmap) {
        const bool ok = shrink(bitmap, size, out);
        DeleteObject(bitmap);
        if (ok) return true;
    }
    return decode(file, size, out);
}
}

SIZE backdropSmallSize(SIZE screen) {
    const int longer = std::max<int>({screen.cx, screen.cy, 1});
    return {std::clamp(MulDiv(std::max<int>(screen.cx, 1), backdropSide, longer), 16, backdropSide),
        std::clamp(MulDiv(std::max<int>(screen.cy, 1), backdropSide, longer), 16, backdropSide)};
}

double backdropContrastOn(const BackdropTone& tone, COLORREF pixel) {
    return std::min(ui::contrast(tone.text, pixel), ui::contrast(tone.text, ui::mix(pixel, tone.text, backdropPlate)));
}

COLORREF backdropReadable(const BackdropTone& tone, COLORREF pixel) {
    constexpr int steps = 16;
    for (int step = 0; step < steps; ++step) {
        const auto mixed = ui::mix(pixel, tone.base, static_cast<double>(step) / steps);
        if (backdropContrastOn(tone, mixed) >= need) return mixed;
    }
    return tone.base;
}

COLORREF backdropDot(COLORREF under, COLORREF text, double amount) {
    constexpr double step = .04;
    for (amount = std::clamp(amount, 0., 1.); amount < 1; amount += step)
        if (const auto dot = ui::mix(under, text, amount); ui::contrast(dot, under) >= dotContrast + .02) return dot;
    return text;
}

std::vector<std::wstring> backdropSources(const std::wstring& video, const std::optional<std::wstring>& system, const std::wstring& chosen) {
    if (!video.empty()) return {video};
    if (system && system->empty()) return {};
    std::vector<std::wstring> sources;
    if (system) sources.push_back(*system);
    if (!chosen.empty() && chosen != system) sources.push_back(chosen);
    return sources;
}

void blurBackdrop(BackdropPixels& pixels, int width, int height) {
    if (width <= 0 || height <= 0 || pixels.size() < static_cast<size_t>(width) * height) return;
    // Three boxes come close to a Gaussian curve. Its width is a part of the picture, whatever the size.
    const int radius = std::max(1, std::max(width, height) / 26);
    for (int pass = 0; pass < 3; ++pass) {
        boxBlur(pixels, width, height, radius, true);
        boxBlur(pixels, width, height, radius, false);
    }
}

void toneBackdrop(BackdropPixels& pixels, const BackdropTone& tone) {
    const Guard guard(tone, toneNeed);
    const bool dark = luminance(tone.text) > luminance(tone.base);
    // The whole range of the picture goes into the part where text can be read: the dark end of it for light
    // text, the light end for dark text. The curve is steep where the picture is already there and flat towards
    // the other end, so that light and shade stay apart.
    const double limit = dark ? 92 : 96, wash = dark ? .16 : .2;
    const int base[3]{GetRValue(tone.base), GetGValue(tone.base), GetBValue(tone.base)};
    for (auto& pixel : pixels) {
        double channel[3]{static_cast<double>(pixel >> 16 & 255), static_cast<double>(pixel >> 8 & 255), static_cast<double>(pixel & 255)};
        const double luma = .2126 * channel[0] + .7152 * channel[1] + .0722 * channel[2];
        const double from = dark ? luma : 255 - luma;
        const double scale = from > 0 ? limit * (1 - std::exp(-from * .85 / limit)) / from : 0;
        int value[3]{};
        for (int at = 0; at < 3; ++at) {
            const double toned = dark ? channel[at] * scale : 255 - (255 - channel[at]) * scale;
            value[at] = std::clamp(static_cast<int>(std::lround(toned + (base[at] - toned) * wash)), 0, 255);
        }
        pixel = guard.fixed(value[0], value[1], value[2]);
    }
}

void spreadBackdrop(const BackdropPixels& tiny, int smallWidth, int smallHeight, DWORD* out, int width, int height,
    const BackdropTone& tone) {
    if (!out || width <= 0 || height <= 0) return;
    if (smallWidth <= 0 || smallHeight <= 0 || tiny.size() < static_cast<size_t>(smallWidth) * smallHeight) {
        std::fill(out, out + static_cast<size_t>(width) * height, pixelOf(tone.base));
        return;
    }
    const Guard guard(tone, need);
    // A cubic B-spline: every value lies between those of the pixels around it, and the slope has no corners,
    // which a straight line between the pixels would show as a faint grid.
    struct Tap { int at[4]; float weight[4]; };
    const auto taps = [](int count, int source) {
        std::vector<Tap> all(static_cast<size_t>(count));
        for (int index = 0; index < count; ++index) {
            const double place = (index + .5) * source / count - .5;
            const int first = static_cast<int>(std::floor(place));
            const double f = place - first;
            auto& tap = all[index];
            for (int part = 0; part < 4; ++part) tap.at[part] = std::clamp(first - 1 + part, 0, source - 1);
            tap.weight[0] = static_cast<float>((1 - f) * (1 - f) * (1 - f) / 6);
            tap.weight[1] = static_cast<float>((3 * f * f * f - 6 * f * f + 4) / 6);
            tap.weight[2] = static_cast<float>((-3 * f * f * f + 3 * f * f + 3 * f + 1) / 6);
            tap.weight[3] = static_cast<float>(f * f * f / 6);
        }
        return all;
    };
    const auto across = taps(width, smallWidth), down = taps(height, smallHeight);
    // A vertical tap uses at most four consecutive source rows. Their indices have distinct
    // remainders modulo four, even when the first or last row is repeated at the edge.
    const size_t stride = static_cast<size_t>(width) * 3;
    std::vector<float> rows(std::min(4, smallHeight) * stride);
    int loaded[4]{-1, -1, -1, -1};
    const auto row = [&](int y) -> const float* {
        const int slot = y % 4;
        auto* first = rows.data() + slot * stride;
        if (loaded[slot] == y) return first;
        loaded[slot] = y;
        const auto* source = tiny.data() + static_cast<size_t>(y) * smallWidth;
        auto* target = first;
        for (int x = 0; x < width; ++x, target += 3) {
            const auto& tap = across[x];
            float r{}, g{}, b{};
            for (int part = 0; part < 4; ++part) {
                const auto pixel = source[tap.at[part]];
                r += tap.weight[part] * (pixel >> 16 & 255); g += tap.weight[part] * (pixel >> 8 & 255); b += tap.weight[part] * (pixel & 255);
            }
            target[0] = r; target[1] = g; target[2] = b;
        }
        return first;
    };
    unsigned noise = 0x9E3779B9u;
    for (int y = 0; y < height; ++y) {
        const auto& tap = down[y];
        const float* line[4]{};
        for (int part = 0; part < 4; ++part) line[part] = row(tap.at[part]);
        auto* target = out + static_cast<size_t>(y) * width;
        for (int x = 0; x < width; ++x) {
            float value[3]{};
            for (int part = 0; part < 4; ++part) {
                const auto* from = line[part] + static_cast<size_t>(x) * 3;
                value[0] += tap.weight[part] * from[0]; value[1] += tap.weight[part] * from[1]; value[2] += tap.weight[part] * from[2];
            }
            // The part below one step of a colour decides how often the next step is taken. That turns the
            // edges between two steps, which a wide and slow gradient shows as bands, into grain too fine to see.
            noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
            const float grain = (noise >> 8) * (1.f / 16777216.f);
            const int r = std::clamp(static_cast<int>(value[0] + grain), 0, 255), g = std::clamp(static_cast<int>(value[1] + grain), 0, 255),
                b = std::clamp(static_cast<int>(value[2] + grain), 0, 255);
            target[x] = guard.readable(r, g, b) ? static_cast<DWORD>(r) << 16 | static_cast<DWORD>(g) << 8 | static_cast<DWORD>(b)
                : guard.fixed(r, g, b);
        }
    }
}

struct Backdrop::State {
    ~State() { if (ready.bitmap) DeleteObject(ready.bitmap); }
    std::mutex mutex;
    HWND owner{};
    UINT message{};
    std::optional<Request> pending;
    // What was asked for last, and its number.
    Request last;
    unsigned lastNumber{};
    std::chrono::steady_clock::time_point askedAt;
    unsigned latest{}, readyNumber{};
    Picture ready;
    // The last request that was answered, with or without a picture.
    std::condition_variable answered;
    unsigned answeredNumber{};
    BackdropTrouble trouble{};
    bool taken{};
    bool running{};
    // The last wallpaper, tiny and blurred, and what it was made from.
    std::wstring stamp;
    BackdropPixels tiny;
};

Backdrop::Backdrop() : state_(std::make_shared<State>()) {}
Backdrop::~Backdrop() {
    std::lock_guard lock(state_->mutex);
    state_->owner = nullptr;
    state_->pending.reset();
    ++state_->latest;
}
void Backdrop::attach(HWND owner, UINT message) {
    std::lock_guard lock(state_->mutex);
    state_->owner = owner; state_->message = message;
}
void Backdrop::cancel() {
    std::lock_guard lock(state_->mutex);
    state_->pending.reset();
    ++state_->latest;
    if (state_->ready.bitmap) DeleteObject(state_->ready.bitmap);
    state_->ready = {};
    state_->taken = false;
}
std::optional<BackdropTrouble> Backdrop::wait(unsigned number, std::chrono::milliseconds most) {
    std::unique_lock lock(state_->mutex);
    if (!number || !state_->answered.wait_for(lock, most, [&] { return state_->answeredNumber == number; })) return std::nullopt;
    return state_->trouble;
}
Backdrop::Picture Backdrop::take(unsigned number) {
    std::lock_guard lock(state_->mutex);
    if (number && number == state_->answeredNumber && number == state_->latest) state_->taken = true;
    if (number != state_->readyNumber || number != state_->latest) return {};
    const auto picture = state_->ready;
    state_->ready = {};
    return picture;
}
unsigned Backdrop::request(Request request, unsigned opening) {
    if (request.size.cx <= 0 || request.size.cy <= 0) return 0;
    unsigned number{};
    {
        std::lock_guard lock(state_->mutex);
        if (!state_->owner) return 0;
        const auto same = [](const Request& a, const Request& b) {
            return a.video == b.video && a.chosen == b.chosen && a.size.cx == b.size.cx && a.size.cy == b.size.cy &&
                a.tone.base == b.tone.base && a.tone.text == b.tone.text;
        };
        // Building the controls asks again. A fast worker can already have finished
        // (with or without a bitmap) while its message is still queued. Keep that answer
        // only until it is taken for the same opening.
        const bool unclaimed = opening && opening == state_->answeredNumber && opening == state_->latest &&
            !state_->taken;
        if (state_->lastNumber && state_->lastNumber == state_->latest &&
            (state_->answeredNumber != state_->latest || unclaimed) && same(request, state_->last))
            return state_->latest;
        number = ++state_->latest;
        if (!number) number = ++state_->latest; // 0 means that nothing was asked for.
        if (state_->ready.bitmap) DeleteObject(state_->ready.bitmap);
        state_->ready = {};
        state_->taken = false;
        state_->last = request;
        state_->lastNumber = number;
        state_->pending = std::move(request);
        state_->askedAt = std::chrono::steady_clock::now();
        if (state_->running) return number;
        state_->running = true;
    }
    if (!runInBackground(L"launcher backdrop", [state = state_] {
            try {
                const WorkerApartment apartment;
                for (;;) {
                    Request asked;
                    unsigned number{};
                    std::wstring stamp;
                    BackdropPixels tiny;
                    SIZE smallSize{};
                    {
                        std::lock_guard lock(state->mutex);
                        if (!state->owner || !state->pending) { state->running = false; break; }
                        asked = std::move(*state->pending);
                        state->pending.reset();
                        number = state->latest;
                    }
                    Picture picture;
                    auto trouble = BackdropTrouble::noWallpaper;
                    bool fresh = false;
                    try {
                        smallSize = backdropSmallSize(asked.size);
                        // Windows is asked every time: its wallpaper may have been changed outside the app.
                        const auto sources = backdropSources(asked.video, asked.video.empty() ? systemWallpaper() : std::nullopt, asked.chosen);
                        for (const auto& file : sources) {
                            trouble = BackdropTrouble::unreadable;
                            // A file that cannot be told from its next state is read every time.
                            stamp.clear();
                            if (const auto identity = stampOf(file); !identity.empty())
                                stamp = identity + L'|' + std::to_wstring(smallSize.cx) + L'x' + std::to_wstring(smallSize.cy);
                            {
                                std::lock_guard lock(state->mutex);
                                if (!stamp.empty() && stamp == state->stamp) tiny = state->tiny;
                            }
                            if (!tiny.empty()) break;
                            if (load(file, smallSize, tiny)) {
                                blurBackdrop(tiny, smallSize.cx, smallSize.cy);
                                fresh = true;
                                break;
                            }
                            tiny.clear();
                        }
                        if (tiny.size() == static_cast<size_t>(smallSize.cx) * smallSize.cy && !tiny.empty()) {
                            auto toned = tiny;
                            toneBackdrop(toned, asked.tone);
                            picture.bitmap = canvas(asked.size.cx, asked.size.cy, &picture.pixels);
                            trouble = picture.bitmap ? BackdropTrouble::none : BackdropTrouble::noBitmap;
                            if (picture.bitmap) {
                                picture.size = asked.size;
                                spreadBackdrop(toned, smallSize.cx, smallSize.cy, picture.pixels, asked.size.cx, asked.size.cy, asked.tone);
                            }
                        }
                    } catch (...) {
                        // Out of memory, most likely. The owner hears of it and stays with its plain colour.
                        if (picture.bitmap) DeleteObject(picture.bitmap);
                        picture = {};
                        fresh = false;
                        trouble = BackdropTrouble::failed;
                    }
                    std::lock_guard lock(state->mutex);
                    if (fresh && !stamp.empty()) { state->tiny = std::move(tiny); state->stamp = std::move(stamp); }
                    if (number != state->latest || !state->owner) { // Asked again or closed meanwhile.
                        if (picture.bitmap) DeleteObject(picture.bitmap);
                        continue;
                    }
                    if (state->ready.bitmap) DeleteObject(state->ready.bitmap);
                    picture.took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - state->askedAt);
                    picture.read = fresh;
                    state->ready = picture;
                    state->readyNumber = number;
                    // Also without a picture: the owner then stays with its plain colour.
                    state->answeredNumber = number;
                    state->trouble = trouble;
                    state->answered.notify_all();
                    PostMessageW(state->owner, state->message, number, static_cast<LPARAM>(trouble));
                }
            } catch (...) {
                // The thread could not join COM, or could not take the lock.
                try {
                    std::lock_guard lock(state->mutex);
                    state->pending.reset(); state->running = false;
                    state->answeredNumber = state->latest;
                    state->trouble = BackdropTrouble::failed;
                    state->answered.notify_all();
                    if (state->owner) PostMessageW(state->owner, state->message, state->latest, static_cast<LPARAM>(BackdropTrouble::failed));
                } catch (...) {
                    // The lock itself failed: there is nobody left who could be told.
                }
            }
        })) {
        std::lock_guard lock(state_->mutex);
        state_->pending.reset(); state_->running = false;
        state_->lastNumber = 0;
        return 0;
    }
    return number;
}
}
