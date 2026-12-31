#pragma once
// The colour that album art lends to the accent: which one a picture gives, how it stays readable, and the change
// from one colour to the next. Only the standard library is used, so the portable tests run exactly this.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace dx::ui {
struct Rgb {
    std::uint8_t r{}, g{}, b{};
    bool operator==(const Rgb&) const = default;
};

// As WCAG 2 defines them: the luminance of an opaque sRGB colour from 0 to 1, and how far two are apart from 1 to 21.
inline double relativeLuminance(Rgb color) {
    const auto linear = [](std::uint8_t channel) {
        const double value = channel / 255.0;
        return value <= .04045 ? value / 12.92 : std::pow((value + .055) / 1.055, 2.4);
    };
    return .2126 * linear(color.r) + .7152 * linear(color.g) + .0722 * linear(color.b);
}
inline double contrastRatio(Rgb first, Rgb second) {
    const double one = relativeLuminance(first), other = relativeLuminance(second);
    return (std::max(one, other) + .05) / (std::min(one, other) + .05);
}

inline Rgb mixRgb(Rgb from, Rgb to, double amount) {
    const double share = std::clamp(amount, 0.0, 1.0);
    const auto channel = [&](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(a + (static_cast<double>(b) - a) * share));
    };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b)};
}

// The accent moved towards white or black, whichever stands out more from the background, and no further than it
// takes to be minRatio apart from it. The hue stays. Text needs 4.5, a filled surface or a symbol 3. A ratio that
// no colour reaches on this background gives the end itself, which is the most there is.
inline Rgb ensureAmbientContrast(Rgb accent, Rgb background, double minRatio = 4.5) {
    if (!(minRatio > 1.0) || contrastRatio(accent, background) >= minRatio) return accent;
    const Rgb white{255, 255, 255}, black{};
    const Rgb end = contrastRatio(white, background) >= contrastRatio(black, background) ? white : black;
    // Every channel only moves towards the end, so once the ratio is reached it stays reached: the first step
    // that has it is found by halving.
    int low = 1, high = 255;
    while (low < high) {
        const int middle = (low + high) / 2;
        if (contrastRatio(mixRgb(accent, end, middle / 255.0), background) >= minRatio) high = middle;
        else low = middle + 1;
    }
    return mixRgb(accent, end, low / 255.0);
}

// The colour that a picture is remembered by: the hue that carries the most vivid, neither dark nor pale area.
// pixels are four bytes each, blue first (or red first without bgra), then green, and the alpha last; a row is
// strideBytes long. At most sampleSide times sampleSide of them are read, in a fixed grid, so that a picture of
// any size costs the same and gives the same answer every time. Empty for a picture without colour, for one
// smaller than four pixels a side, and without pixels.
inline constexpr std::size_t ambientSampleSide = 48;
inline std::optional<Rgb> extractAmbientAccent(const std::uint8_t* pixels, std::size_t width, std::size_t height,
    std::size_t strideBytes, bool bgra = true) {
    constexpr std::size_t hueCount = 24; // Parts of the colour wheel, 15 degrees each.
    if (!pixels || width < 4 || height < 4 || strideBytes / 4 < width) return std::nullopt;
    struct Hue { double weight{}, r{}, g{}, b{}; };
    std::array<Hue, hueCount> hues{};
    const std::size_t columns = std::min(width, ambientSampleSide), rows = std::min(height, ambientSampleSide);
    const std::size_t stepX = width / columns, stepY = height / rows;
    std::size_t opaque = 0;
    for (std::size_t row = 0; row < rows; ++row) {
        const std::uint8_t* line = pixels + (row * stepY + stepY / 2) * strideBytes;
        for (std::size_t column = 0; column < columns; ++column) {
            const std::uint8_t* pixel = line + (column * stepX + stepX / 2) * 4;
            if (pixel[3] < 128) continue; // What shows through is not part of the picture.
            ++opaque;
            const double r = pixel[bgra ? 2 : 0] / 255.0, g = pixel[1] / 255.0, b = pixel[bgra ? 0 : 2] / 255.0;
            const double most = std::max({r, g, b}), least = std::min({r, g, b}), spread = most - least;
            const double lightness = (most + least) / 2;
            // Almost black, almost white, and the greys and browns in between that have no colour to speak of.
            if (most < .16 || lightness > .92 || spread < .12 || spread / most < .28) continue;
            const double hue = most == r ? std::fmod((g - b) / spread + 6.0, 6.0) : most == g ? (b - r) / spread + 2.0 :
                (r - g) / spread + 4.0; // From 0 to 6, red first.
            const auto at = std::min(hueCount - 1, static_cast<std::size_t>(hue * 4.0)); // hueCount / 6 parts each.
            // Saturation times how far the lightness is from both ends: a vivid mid tone counts in full.
            const double weight = spread / most * (1.0 - std::abs(2.0 * lightness - 1.0));
            hues[at].weight += weight;
            hues[at].r += r * weight; hues[at].g += g * weight; hues[at].b += b * weight;
        }
    }
    // A hue seldom falls into one part alone, so each is judged together with its two neighbours. The first of
    // equals wins, which keeps the answer the same from run to run.
    const auto around = [&](std::size_t at) {
        Hue sum;
        for (const std::size_t each : {(at + hueCount - 1) % hueCount, at, (at + 1) % hueCount}) {
            sum.weight += hues[each].weight;
            sum.r += hues[each].r; sum.g += hues[each].g; sum.b += hues[each].b;
        }
        return sum;
    };
    Hue best;
    for (std::size_t at = 0; at < hueCount; ++at)
        if (const auto sum = around(at); sum.weight > best.weight) best = sum;
    // A speck of colour in a grey picture is not what the picture looks like.
    if (!opaque || best.weight < static_cast<double>(opaque) * .02) return std::nullopt;
    const auto channel = [&](double sum) {
        return static_cast<std::uint8_t>(std::lround(std::clamp(sum / best.weight, 0.0, 1.0) * 255.0));
    };
    return Rgb{channel(best.r), channel(best.g), channel(best.b)};
}

// Takes the accent from one colour to the next within a fixed time, fast at first and slower towards the end.
// Once it has arrived active() is false, and whoever draws the frames has no reason to ask for another one.
inline constexpr double ambientTransitionMs = 320.0; // motion::stage: something on the whole screen changes.
class AmbientColorTransition {
public:
    explicit AmbientColorTransition(double durationMs = ambientTransitionMs) : duration_(durationMs) {}
    // Where to go from now on. Without animate, and for the first colour there is, it is there at once. One
    // that is already on its way there goes on as it was; another one starts from where this has got to.
    void retarget(Rgb next, double nowMs, bool animate) {
        if (!animate || !shown_ || !(duration_ > 0)) {
            from_ = now_ = to_ = next;
            shown_ = true;
            active_ = false;
            return;
        }
        if (next == to_) return;
        advance(nowMs);
        from_ = now_;
        to_ = next;
        start_ = nowMs;
        active_ = !(from_ == to_);
    }
    // The colour at that time. A time before the start counts as the start.
    Rgb advance(double nowMs) {
        if (!active_) return now_;
        const double progress = (nowMs - start_) / duration_;
        if (!(progress < 1.0)) return finish(); // Also for a time that is not a number.
        const double left = 1.0 - std::max(0.0, progress);
        now_ = mixRgb(from_, to_, 1.0 - left * left * left);
        return now_;
    }
    // Arrives now, for when no further frame can be had.
    Rgb finish() {
        now_ = to_;
        active_ = false;
        return now_;
    }
    bool active() const { return active_; }
    Rgb current() const { return now_; }
    Rgb target() const { return to_; }

private:
    double duration_, start_{};
    Rgb from_{}, to_{}, now_{};
    bool shown_{}, active_{};
};
}
