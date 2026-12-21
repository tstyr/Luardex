#pragma once

#include <array>
#include <cstddef>

namespace dx::debug {

// Up Up Down Down Left Right Left Right B A, as Win32 virtual-key codes.
inline constexpr std::array<unsigned, 10> konamiSequence{0x26, 0x26, 0x28, 0x28, 0x25, 0x27, 0x25, 0x27, 'B', 'A'};

// Keeps the last keys pressed and says when they spell the sequence. A ring of the recent keys is
// compared as a whole, so that extra presses before the code (Up Up Up Down ...) still unlock it.
class KonamiDetector {
public:
    // Returns true on the key that completes the sequence; the history is then cleared.
    bool press(unsigned key) {
        recent[next] = key;
        next = (next + 1) % recent.size();
        if (count < recent.size()) ++count;
        if (count < recent.size()) return false;
        for (size_t i = 0; i < recent.size(); ++i)
            if (recent[(next + i) % recent.size()] != konamiSequence[i]) return false;
        reset();
        return true;
    }
    // Whether the key would continue a sequence whose arrows are already in: the B or A that an edit
    // box would otherwise receive as text.
    bool expectsLetter(unsigned key) const {
        const size_t arrows = 8;
        for (size_t tail : {size_t{0}, size_t{1}}) {
            if (key != konamiSequence[arrows + tail] || count < arrows + tail) continue;
            bool matches = true;
            for (size_t i = 0; i < arrows + tail && matches; ++i)
                matches = recent[(next + recent.size() - (arrows + tail) + i) % recent.size()] == konamiSequence[i];
            if (matches) return true;
        }
        return false;
    }
    void reset() {
        recent.fill(0);
        next = 0;
        count = 0;
    }

private:
    std::array<unsigned, konamiSequence.size()> recent{};
    size_t next{}, count{};
};

}
