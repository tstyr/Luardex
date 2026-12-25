#pragma once
// What was last read from the player. It stays while nothing is on screen, so that a view which comes back — a
// widget is hidden behind a maximized window — has it to show until the player has been read again.
#include "view.h"

struct Latest {
    Playing playing;
    Timeline timeline;
    bool fresh = false; // Read since the listening began.

    // Takes in what was read. True when the views have to be drawn again.
    bool publish(const Playing& next, const Timeline& track, SteadyClock::time_point now) {
        // The timeline is taken even where nothing looks different: the schedule counts from it.
        const bool changed = next != playing || jumped(timeline, track, now);
        playing = next;
        timeline = track;
        fresh = true;
        return changed;
    }
    // The listening has ended.
    void rest() {
        fresh = false;
        if (playing.unavailable) {
            playing = {};
            timeline = {};
        }
    }
};

// The names could not be read. The first time they are to be read once more; after that none are shown, rather
// than those of a track that may be over. True: read again.
inline bool namesUnread(Playing& playing, bool& tried) {
    if (!tried) return tried = true;
    playing.title.clear();
    playing.artist.clear();
    return tried = false;
}
