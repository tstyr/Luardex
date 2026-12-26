#pragma once
// Where the track is, worked out from what the player last said, and when what is shown next changes. A player
// reports its position only now and then; between reports it is counted on from the clock.
#include "lrc.h"
#include <chrono>
#include <cmath>
#include <optional>

using SteadyClock = std::chrono::steady_clock;

// What GSMTC says. Times are in its units of 100 ns.
struct Reported {
    long long start = 0, end = 0, position = 0, minSeek = 0, maxSeek = 0;
    long long updated = 0; // When the player said so, since 1601 as for FILETIME.
    bool playing = false;
    double rate = 1;
};

// Times are in milliseconds from the start of the track.
struct Timeline {
    bool known = false;  // The player gives a position.
    bool playing = false;
    double rate = 1;
    long long position = 0; // At takenAt.
    long long length = 0;   // 0 when the player does not say.
    long long minSeek = 0, maxSeek = 0;
    long long start = 0;    // As reported, in 100 ns, for asking to seek.
    SteadyClock::time_point takenAt{};
    Reported said;
};

inline long long positionAt(const Timeline& timeline, SteadyClock::time_point now) {
    double position = static_cast<double>(timeline.position);
    if (timeline.playing && now > timeline.takenAt)
        position += std::chrono::duration<double, std::milli>(now - timeline.takenAt).count() * timeline.rate;
    if (timeline.length > 0) position = std::min(position, static_cast<double>(timeline.length));
    return static_cast<long long>(std::max(0.0, position));
}

// Takes in a report. utcNow is the time of the report's clock. A report that only repeats the last one does not
// move the position back: some players leave it as it was when playing goes on after a pause.
inline void takeReport(Timeline& timeline, const Reported& said, SteadyClock::time_point now, long long utcNow) {
    const double rate = std::isfinite(said.rate) && said.rate > 0 ? said.rate : 1;
    const long long end = std::max(said.start, said.end);
    const bool known = end > said.start || said.position > said.start;
    const bool fresh = timeline.takenAt == SteadyClock::time_point{} || timeline.said.position != said.position ||
        timeline.said.updated != said.updated || timeline.said.start != said.start || timeline.said.end != said.end;
    const long long before = positionAt(timeline, now);
    const bool changed = timeline.playing != said.playing || timeline.rate != rate;

    timeline.known = known;
    timeline.playing = said.playing;
    timeline.rate = rate;
    timeline.start = said.start;
    timeline.length = (end - said.start) / 10000;
    // Some players give no bounds while saying that they can seek.
    const bool bounds = said.minSeek || said.maxSeek;
    timeline.minSeek = (std::clamp(bounds ? said.minSeek : said.start, said.start, end) - said.start) / 10000;
    timeline.maxSeek = (std::clamp(bounds ? said.maxSeek : end, said.start, end) - said.start) / 10000;
    if (fresh) {
        double position = static_cast<double>(std::max(0LL, said.position - said.start));
        if (end > said.start) position = std::min(position, static_cast<double>(end - said.start));
        if (said.playing && said.updated > 0 && utcNow > said.updated)
            position += static_cast<double>(utcNow - said.updated) * rate;
        timeline.position = static_cast<long long>(position / 10000);
        if (timeline.length > 0) timeline.position = std::min(timeline.position, timeline.length);
        timeline.takenAt = now;
    } else if (changed) {
        timeline.position = before;
        timeline.takenAt = now;
    }
    timeline.said = said;
}

// The position the player accepted when it was asked to seek; its own report follows later.
inline void sought(Timeline& timeline, long long position, SteadyClock::time_point now) {
    timeline.position = position;
    timeline.takenAt = now;
}

// The player could not be read: the clock stops where it is until a read succeeds again.
inline void halt(Timeline& timeline, SteadyClock::time_point now) {
    if (timeline.takenAt != SteadyClock::time_point{}) {
        timeline.position = positionAt(timeline, now);
        timeline.takenAt = now;
    } else {
        timeline.known = false; // Another track: what is held is the position and length of the one before it.
    }
    timeline.playing = false;
}

// The timeline of the track that was read last, kept while it is not being read: with no view on screen, or for a
// moment between two subscriptions.
struct Remembered {
    std::wstring app, title, artist;
    Timeline timeline;
};

// Before the first report of a track is taken: goes on from what was known of it, so that a report which only
// repeats an old one is not counted from again, with the pauses since. Not when the player has started or stopped
// meanwhile, for when it did is not known.
inline void recall(Timeline& timeline, const Remembered& kept, std::wstring_view app, std::wstring_view title,
    std::wstring_view artist, bool playing) {
    if (timeline.takenAt == SteadyClock::time_point{} && kept.timeline.playing == playing && kept.app == app &&
        kept.title == title && kept.artist == artist)
        timeline = kept.timeline;
}

// The position to ask the player for, in 100 ns, for a seek that was made while it said `seen` and is due while
// it says `now`. None when the track has another range by then, which means another track, and where it cannot be
// sought.
inline bool sameRange(const Reported& one, const Reported& other) {
    return one.start == other.start && std::max(one.start, one.end) == std::max(other.start, other.end);
}
inline std::optional<long long> seekTarget(const Reported& seen, const Reported& now, long long position) {
    const long long end = std::max(now.start, now.end);
    if (!sameRange(seen, now) || end <= now.start) return std::nullopt;
    const bool bounds = now.minSeek || now.maxSeek;
    const long long low = std::clamp(bounds ? now.minSeek : now.start, now.start, end),
        high = std::clamp(bounds ? now.maxSeek : end, now.start, end);
    if (high <= low) return std::nullopt;
    return std::clamp(now.start + position * 10000, low, high);
}

// Whether the player moved the track, as opposed to the clock moving it on: the views have to be drawn again.
inline bool jumped(const Timeline& before, const Timeline& after, SteadyClock::time_point now) {
    if (before.known != after.known || before.length != after.length) return true;
    const long long apart = std::llabs(positionAt(after, now) - positionAt(before, now));
    return apart > (after.playing ? 1000 : 0);
}

// What one view on screen shows of the position, as it was last drawn.
struct Shown {
    bool position = false; // The time, which changes every second.
    bool lines = false;    // Lyrics that follow the track.
    long long at = 0;      // The position it was drawn with.
    SteadyClock::time_point drawn{};
};

inline constexpr auto redrawSpacing = std::chrono::seconds(1); // No view is asked to be drawn more often.
inline constexpr auto redrawMargin = std::chrono::milliseconds(20); // So as not to wake just before a change.

// When the view has to be drawn again because time has passed; nothing while what it shows stays as it is. asked
// is when a redraw was last asked for.
inline std::optional<SteadyClock::time_point> nextRedraw(const Timeline& timeline, const Lyrics* lyrics,
    const Shown& shown, SteadyClock::time_point asked) {
    if (!timeline.known || !timeline.playing || (!shown.position && !shown.lines)) return std::nullopt;
    if (timeline.length > 0 && shown.at >= timeline.length) return std::nullopt;
    const auto soonest = std::max(shown.drawn, asked) + redrawSpacing;
    const auto reach = [&](long long position) {
        const std::chrono::duration<double, std::milli> wait((position - timeline.position) / timeline.rate);
        return std::max(soonest, timeline.takenAt + std::chrono::duration_cast<SteadyClock::duration>(wait) +
            redrawMargin);
    };
    std::optional<SteadyClock::time_point> line, second;
    if (shown.lines && lyrics && lyrics->synced) {
        const auto at = lineAt(*lyrics, shown.at);
        const size_t next = at ? *at + 1 : 0;
        if (next < lyrics->lines.size() && (timeline.length <= 0 || lyrics->lines[next].at <= timeline.length))
            line = reach(lyrics->lines[next].at);
    }
    if (shown.position) second = reach((shown.at / 1000 + 1) * 1000);
    // A redraw for the time shortly before a line would hold that line back by the spacing, so it waits for it.
    if (line && (!second || *line < *second + redrawSpacing)) return line;
    return second;
}
