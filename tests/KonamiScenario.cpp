// The debug menu unlocks on Up Up Down Down Left Right Left Right B A in the settings window.
#include "app/debug/konami.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {
using dx::debug::KonamiDetector;
constexpr unsigned up = 0x26, down = 0x28, left = 0x25, right = 0x27;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

// Presses every key and reports whether the last one completed the sequence; none before it may.
bool type(KonamiDetector& detector, std::initializer_list<unsigned> keys) {
    bool last = false;
    size_t index = 0;
    for (unsigned key : keys) {
        last = detector.press(key);
        if (++index < keys.size()) require(!last, "the sequence completed before its last key");
    }
    return last;
}
}

int main() {
    KonamiDetector detector;
    require(type(detector, {up, up, down, down, left, right, left, right, 'B', 'A'}), "the sequence unlocks");
    require(!detector.press('A'), "the history is cleared after the sequence");

    detector.reset();
    require(type(detector, {up, up, up, down, down, left, right, left, right, 'B', 'A'}),
        "an extra press before the sequence does not lose it");

    detector.reset();
    require(type(detector, {'X', 'Y', up, up, down, down, left, right, left, right, 'B', 'A'}),
        "keys typed before the sequence are ignored");

    detector.reset();
    require(!type(detector, {up, up, down, down, left, right, left, right, 'A', 'B'}), "B and A must be in order");
    require(!type(detector, {up, down, down, left, right, left, right, 'B', 'A'}), "a short sequence does not unlock");

    detector.reset();
    require(type(detector, {up, up, down, down, left, right, left, right, 'B', 'A'}) &&
        type(detector, {up, up, down, down, left, right, left, right, 'B', 'A'}), "the sequence can be entered again");

    detector.reset();
    require(!detector.expectsLetter('B'), "B is text until the arrows are in");
    for (unsigned key : {up, up, down, down, left, right, left, right}) detector.press(key);
    require(detector.expectsLetter('B') && !detector.expectsLetter('A'), "B follows the arrows");
    detector.press('B');
    require(detector.expectsLetter('A') && !detector.expectsLetter('B'), "A follows B");
    require(detector.press('A'), "the sequence completes on A");
    require(!detector.expectsLetter('A'), "A is text again after the sequence");
    std::puts("konami ok");
}
