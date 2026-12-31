// The music sample (samples/plugins/media-control) without a player or a screen: reading .lrc files, finding them
// without leaving the chosen folder, when the views are drawn again, and what they show in each size of widget,
// checked and laid out the way the host does it.
#include "../samples/plugins/media-control/latest.h"
#include "../samples/plugins/media-control/loader.h"
#include "../samples/plugins/media-control/timing.h"
#include "../samples/plugins/media-control/view.h"
#include "../samples/plugins/media-control/work.h"
#include "plugins/plugin_view.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

namespace {
using namespace std::chrono_literals;
namespace fs = std::filesystem;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}

void checkDecoding() {
    require(decodeLyrics("abc") == L"abc", "UTF-8 without a mark");
    require(decodeLyrics("\xEF\xBB\xBF\xE3\x81\x82") == L"\u3042", "UTF-8 with a mark");
    require(decodeLyrics(std::string_view("\xFF\xFE\x42\x30", 4)) == L"\u3042", "UTF-16, little end first");
    require(decodeLyrics(std::string_view("\xFE\xFF\x30\x42", 4)) == L"\u3042", "UTF-16, big end first");
    require(decodeLyrics("") == L"", "an empty file is text");
    require(!decodeLyrics(std::string_view("\xFF\xFE\x42", 3)), "half a UTF-16 unit");
    require(!decodeLyrics("\x82\xA0\x82\xA2"), "another encoding is not guessed at");
    require(!decodeLyrics(std::string_view("a\0b\0", 4)), "UTF-16 without its mark is not read as UTF-8");
}

std::vector<LyricLine> linesOf(std::wstring_view text) { return parseLrc(text).lines; }

void checkParsing() {
    const auto basic = parseLrc(L"[ti:Test]\r\n[ar:Nobody]\r\n[00:01.50]mo\r\n[00:03.250]mu\n[01:00]me\r[00:05.5]ma\n"
                                L"[00:07:25]mi");
    require(basic.synced && basic.lines == std::vector<LyricLine>{{1500, L"mo"}, {3250, L"mu"}, {5500, L"ma"},
        {7250, L"mi"}, {60000, L"me"}}, "times with every kind of fraction, every line end, sorted");
    require(linesOf(L"[00:05.00][00:01.00]mo") == std::vector<LyricLine>{{1000, L"mo"}, {5000, L"mo"}},
        "one line with two times");
    require(linesOf(L"[offset:+500]\n[00:02.00]mo")[0].at == 1500, "a positive offset is earlier");
    require(linesOf(L"[00:02.00]mo\n[OFFSET: -500]")[0].at == 2500, "a negative offset is later, wherever it stands");
    require(linesOf(L"[offset:9000]\n[00:02.00]mo")[0].at == 0, "no line is before the start");
    require(linesOf(L"[offset:x]\n[offset:999999999]\n[00:02.00]mo")[0].at == 2000, "a broken offset is left out");
    require(linesOf(L"[00:01.00]mo\n[00:9x.00]bad\n[00:99.00]bad\n[0012]bad\n[00:02.00][00:0a]bad\n[00:03.00\n"
                    L"[00:04.00]mu") == std::vector<LyricLine>{{1000, L"mo"}, {4000, L"mu"}},
        "only the broken lines are skipped");
    require(linesOf(L"[00:01.00][2x] mo\n[00:02.00][Chorus]\n[00:03.00][2 mo") ==
        std::vector<LyricLine>{{1000, L"[2x] mo"}, {2000, L"[Chorus]"}, {3000, L"[2 mo"}},
        "brackets after a time are words");
    require(linesOf(L"[00:01.00]<00:01.00>mo <00:01.50>mu <3 ma") ==
        std::vector<LyricLine>{{1000, L"mo mu <3 ma"}}, "the times of single words are not shown");
    require(linesOf(L"[00:01.00]mo\n[00:02.00]\nstray")== std::vector<LyricLine>{{1000, L"mo"}, {2000, L""}},
        "a time without words is kept; words without a time are not, among timed lines");

    const auto plain = parseLrc(L"[ti:Test]\n\n\nmo\n\n\n[Chorus]\nmu\n\n");
    require(!plain.synced && plain.lines == std::vector<LyricLine>{{0, L"mo"}, {0, L""}, {0, L"[Chorus]"}, {0, L"mu"}},
        "lyrics without times keep one empty line between verses");
    require(parseLrc(L"[ti:Test]\n[00:xx]\n").lines.empty(), "nothing to show");

    require(linesOf(L"[00:01.00]" + std::wstring(5000, L'x'))[0].text.size() == lrcLineUnits - 10, "a long line is cut");
    require(linesOf(L"[00:01.00]" + std::wstring(lrcLineUnits - 11, L'x') + L"\U0001F600")[0].text.size() ==
        lrcLineUnits - 11, "a surrogate pair is not split");
    std::wstring tags;
    for (int index = 0; index < 90; ++index) tags += L"[00:01.00]";
    require(linesOf(tags + L"mo").size() == lrcTags, "the times of one line are limited");
    std::wstring many;
    for (int index = 0; index < 100; ++index) many += tags + L"\n";
    require(linesOf(many).size() == lrcLines, "the lines are limited after each time became one");
    std::wstring long_plain;
    for (int index = 0; index < 3000; ++index) long_plain += L"mo\n";
    require(linesOf(long_plain).size() == lrcLines, "lines without times are limited too");

    const auto lyrics = parseLrc(L"[00:02.00]mo\n[00:04.00]mu");
    require(!lineAt(lyrics, 1999) && lineAt(lyrics, 2000) == 0u && lineAt(lyrics, 3999) == 0u &&
        lineAt(lyrics, 4000) == 1u && lineAt(lyrics, 999999) == 1u, "the line being sung");
}

void checkNames() {
    require(fileStem(L"  a<b>c:d\"e/f\\g|h?i*j\tk  ") == L"a_b_c_d_e_f_g_h_i_j_k", "no character of a path");
    require(fileStem(L"..") == L"__" && fileStem(L".") == L"_" && fileStem(L"...") == L"___", "no name of dots");
    require(fileStem(L"..\\..\\x") == L".._.._x", "no way up");
    for (const wchar_t* device : {L"CON", L"nul", L"Aux.txt", L"PRN ", L"com1", L"LPT9", L"COM\u00B9", L"conin$"})
        require(deviceName(device), "a reserved name");
    for (const wchar_t* free : {L"CONE", L"COM", L"LPT10", L"a CON", L"CON - x"})
        require(!deviceName(free), "an ordinary name");
    require(lyricsNames(L"", L"CON") == std::vector<std::wstring>{L"CON_.lrc"}, "a device name is changed");
    require(lyricsNames(L"", L"nul.remix") == std::vector<std::wstring>{L"nul_.remix.lrc"}, "before its first dot");
    require(lyricsNames(L"a/b", L"c?") == std::vector<std::wstring>{L"a_b - c_.lrc", L"c_.lrc"}, "artist, then title");
    require(lyricsNames(L"a", L"  ").empty() && lyricsNames(L"a", L"").empty(), "nothing without a title");
    const auto cut = lyricsNames(std::wstring(300, L'a'), std::wstring(250, L'b') + L"\U0001F600\U0001F600");
    require(cut.size() == 2 && cut[0].size() == 255 && cut[1].size() == 254 && cut[1].ends_with(L"b.lrc"),
        "at most 255 units, no half of a pair");

    require(lyricsFolder(L"C:\\Music\\Lyrics") == L"C:\\Music\\Lyrics", "a full path");
    require(lyricsFolder(L" \"d:/x y\" ") == L"d:/x y", "as copied from Explorer");
    require(lyricsFolder(L"\\\\server\\share\\x") == L"\\\\server\\share\\x", "a share");
    for (const wchar_t* wrong : {L"Lyrics", L"C:Lyrics", L"\\Lyrics", L"\\\\.\\pipe\\x", L"\\\\?\\C:\\x", L"\\\\", L"\"", L""})
        require(lyricsFolder(wrong).empty(), "not a full path");

    require(insideFolder(L"\\\\?\\C:\\a", L"\\\\?\\C:\\a\\b.lrc") && insideFolder(L"\\\\?\\C:\\", L"\\\\?\\c:\\b.lrc"),
        "inside");
    require(!insideFolder(L"\\\\?\\C:\\a", L"\\\\?\\C:\\ab\\c.lrc") && !insideFolder(L"\\\\?\\C:\\a", L"\\\\?\\C:\\a") &&
        !insideFolder(L"\\\\?\\C:\\a", L"\\\\?\\C:\\b.lrc") && !insideFolder(L"\\\\?\\C:\\a", L""), "outside");
}

void writeBytes(const fs::path& file, std::string_view bytes) {
    std::ofstream out(file, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    require(out.good(), "a test file could be written");
}

void checkFiles() {
    const auto root = fs::temp_directory_path() / (L"luardex-music-" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(root);
    const auto folder = root / L"lyrics", beyond = root / L"beyond";
    fs::create_directories(folder / L"sub");
    fs::create_directories(beyond);
    const auto read = [&](std::wstring_view artist, std::wstring_view title) {
        return readLyrics(folder.wstring(), artist, title);
    };
    const auto first = [&](const LyricsFile& file) {
        return file.lyrics.lines.empty() ? std::wstring() : file.lyrics.lines[0].text;
    };

    require(read(L"a", L"t").state == LyricsState::missing, "no file yet");
    require(readLyrics(L"", L"a", L"t").state == LyricsState::noFolder, "no folder chosen");
    require(readLyrics(L"lyrics", L"a", L"t").state == LyricsState::badFolder, "a relative folder is not used");
    require(readLyrics((root / L"nowhere").wstring(), L"a", L"t").state == LyricsState::badFolder, "no such folder");
    writeBytes(folder / L"t.lrc", "[00:01.00]title only");
    require(read(L"a", L"t").state == LyricsState::found && first(read(L"a", L"t")) == L"title only", "by title");
    writeBytes(folder / L"a - t.lrc", "[00:01.00]both");
    require(first(read(L"a", L"t")) == L"both" && first(read(L"other", L"t")) == L"title only",
        "artist and title come first");
    require(readLyrics((folder / L"t.lrc").wstring(), L"a", L"t").state == LyricsState::badFolder,
        "a file is not a folder");
    require(read(L"a", L"").state == LyricsState::missing, "nothing to look for without a title");

    writeBytes(folder / L"big.lrc", std::string(lrcBytes + 1, 'x'));
    require(read(L"", L"big").state == LyricsState::tooLarge, "over 1 MiB is not read");
    writeBytes(folder / L"full.lrc", std::string(lrcBytes, 'x'));
    require(read(L"", L"full").state == LyricsState::found, "1 MiB is");
    writeBytes(folder / L"sjis.lrc", "\x82\xA0");
    require(read(L"", L"sjis").state == LyricsState::encoding, "an encoding that is not read says so");
    writeBytes(folder / L"blank.lrc", "[ti:x]\n\n");
    require(read(L"", L"blank").state == LyricsState::empty, "no lyrics in it");
    fs::create_directories(folder / L"dir.lrc");
    require(read(L"", L"dir").state == LyricsState::unreadable, "a folder by the name of a file");
    fs::create_directories(folder / L"b - t.lrc");
    require(first(read(L"b", L"t")) == L"title only", "the next name is tried when the first cannot be opened");

    // A name that would lead up finds nothing: the file is there for a path built without care.
    writeBytes(root / L"secret.lrc", "[00:01.00]secret");
    require(read(L"", L"..\\secret").state == LyricsState::missing && read(L"", L"../secret").state ==
        LyricsState::missing && read(L"..", L"\\..\\secret").state == LyricsState::missing, "no way out by name");

    // A path longer than MAX_PATH.
    const std::wstring singer(120, L'a'), song(120, L'b');
    {
        const auto longest = folder / lyricsNames(singer, song)[0];
        writeBytes(L"\\\\?\\" + longest.wstring(), "[00:01.00]long");
        require(first(read(singer, song)) == L"long", "a long path is read");
        require(DeleteFileW((L"\\\\?\\" + longest.wstring()).c_str()) != FALSE, "and removed again");
    }

    // Links, where this account may make them.
    const auto link = [](const fs::path& from, const fs::path& to, DWORD kind) {
        return CreateSymbolicLinkW(from.c_str(), to.c_str(), kind | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != 0;
    };
    writeBytes(beyond / L"out.lrc", "[00:01.00]outside");
    if (link(folder / L"out.lrc", beyond / L"out.lrc", 0)) {
        require(read(L"", L"out").state == LyricsState::outside && read(L"", L"out").lyrics.lines.empty(),
            "a link that leads out of the folder is not read");
        writeBytes(folder / L"sub" / L"deep.lrc", "[00:01.00]deep");
        require(link(folder / L"near.lrc", folder / L"sub" / L"deep.lrc", 0), "a second link");
        require(first(read(L"", L"near")) == L"deep", "a link that stays inside is read");
        require(link(root / L"door", folder, SYMBOLIC_LINK_FLAG_DIRECTORY), "a link to the folder");
        require(first(readLyrics((root / L"door").wstring(), L"a", L"t")) == L"both", "the folder itself may be a link");
        require(link(folder / L"c - t.lrc", beyond / L"out.lrc", 0), "a link out by the first name");
        require(first(read(L"c", L"t")) == L"title only", "the next name, and never what the link leads to");
        std::puts("links checked");
    } else std::printf("links NOT checked: this account cannot make them (error %lu)\n", GetLastError());
    std::error_code ignored;
    fs::remove_all(root, ignored);
}

constexpr long long ticksPerMs = 10000;

Reported report(long long positionMs, long long lengthMs, bool playing, long long updatedMs, double rate = 1) {
    Reported said;
    said.position = positionMs * ticksPerMs;
    said.end = lengthMs * ticksPerMs;
    said.updated = updatedMs * ticksPerMs;
    said.playing = playing;
    said.rate = rate;
    return said;
}

void checkTimeline() {
    const SteadyClock::time_point start{1000s};
    constexpr long long utc = 1'000'000; // ms, the time of the reports' clock.
    Timeline timeline;
    takeReport(timeline, report(10000, 60000, true, utc - 2000), start, utc * ticksPerMs);
    require(timeline.known && timeline.length == 60000 && positionAt(timeline, start) == 12000,
        "counted on from when the player said so");
    require(positionAt(timeline, start + 3s) == 15000 && positionAt(timeline, start + 100s) == 60000,
        "and on, up to the length");
    require(timeline.minSeek == 0 && timeline.maxSeek == 60000, "without bounds, the whole track");

    takeReport(timeline, report(10000, 60000, false, utc - 2000), start + 3s, (utc + 3000) * ticksPerMs);
    require(positionAt(timeline, start + 50s) == 15000, "paused, it stays");
    takeReport(timeline, report(10000, 60000, true, utc - 2000), start + 60s, (utc + 60000) * ticksPerMs);
    require(positionAt(timeline, start + 61s) == 16000, "an old report does not count the pause when play goes on");
    takeReport(timeline, report(20000, 60000, true, utc + 61000, 2), start + 61s, (utc + 61000) * ticksPerMs);
    require(positionAt(timeline, start + 62s) == 22000, "the playback rate");

    Reported bounded = report(5000, 60000, false, utc);
    bounded.minSeek = 1000 * ticksPerMs;
    bounded.maxSeek = 30000 * ticksPerMs;
    takeReport(timeline, bounded, start, utc * ticksPerMs);
    require(timeline.minSeek == 1000 && timeline.maxSeek == 30000, "the bounds that are given");
    sought(timeline, 25000, start);
    takeReport(timeline, bounded, start + 1s, utc * ticksPerMs);
    require(positionAt(timeline, start + 1s) == 25000, "the accepted position stays until the player reports anew");

    Timeline none;
    takeReport(none, {}, start, utc * ticksPerMs);
    require(!none.known && none.length == 0 && positionAt(none, start + 1s) == 0, "a player without a position");
    Timeline endless;
    takeReport(endless, report(7000, 0, false, utc), start, utc * ticksPerMs);
    require(endless.known && endless.length == 0 && positionAt(endless, start) == 7000, "a position without a length");
    Timeline wild;
    takeReport(wild, report(-5000, -1, true, 0, -1), start, utc * ticksPerMs);
    require(!wild.known && wild.rate == 1 && positionAt(wild, start) == 0, "nonsense is nothing");

    Timeline before;
    takeReport(before, report(10000, 60000, true, utc), start, utc * ticksPerMs);
    Timeline after = before;
    takeReport(after, report(12000, 60000, true, utc + 2000), start + 2s, (utc + 2000) * ticksPerMs);
    require(!jumped(before, after, start + 2s), "a report that agrees with the clock changes nothing");
    takeReport(after, report(30000, 60000, true, utc + 3000), start + 3s, (utc + 3000) * ticksPerMs);
    require(jumped(before, after, start + 3s), "a seek by the player does");
    takeReport(after, report(31000, 90000, true, utc + 4000), start + 4s, (utc + 4000) * ticksPerMs);
    require(jumped(before, after, start + 4s), "so does another length");

    // Kept while nothing was on screen: paused for 5 s and played on, with the report left as it was.
    const Reported old = report(10000, 60000, true, utc), stopped = report(10000, 60000, false, utc);
    Timeline seen;
    takeReport(seen, old, start, utc * ticksPerMs);
    takeReport(seen, stopped, start + 3s, (utc + 3000) * ticksPerMs);
    takeReport(seen, old, start + 8s, (utc + 8000) * ticksPerMs);
    const Remembered kept{L"app", L"song", L"singer", seen};
    const auto shownAgain = [&](const Reported& said, std::wstring_view app, std::wstring_view title,
                                std::wstring_view artist) {
        Timeline anew;
        recall(anew, kept, app, title, artist, said.playing);
        takeReport(anew, said, start + 20s, (utc + 20000) * ticksPerMs);
        return positionAt(anew, start + 20s);
    };
    require(shownAgain(old, L"app", L"song", L"singer") == 25000, "the pause that was seen is still left out");
    require(shownAgain(report(40000, 60000, true, utc + 19000), L"app", L"song", L"singer") == 41000,
        "a newer report counts");
    require(shownAgain(stopped, L"app", L"song", L"singer") == 10000, "stopped since: from the report alone");
    require(shownAgain(old, L"other", L"song", L"singer") == 30000 && shownAgain(old, L"app", L"next", L"singer") ==
        30000 && shownAgain(old, L"app", L"song", L"other") == 30000, "another track is not the one kept");
    Timeline going;
    takeReport(going, report(30000, 60000, true, utc), start, utc * ticksPerMs);
    recall(going, kept, L"app", L"song", L"singer", true);
    require(positionAt(going, start) == 30000, "what is being read is not replaced");

    // A player that cannot be read is not counted on.
    halt(going, start + 5s);
    require(!going.playing && positionAt(going, start + 5s) == 35000 && positionAt(going, start + 60s) == 35000,
        "the clock stops where it was");
    takeReport(going, report(30000, 60000, true, utc), start + 60s, (utc + 60000) * ticksPerMs);
    require(going.playing && positionAt(going, start + 61s) == 36000, "and goes on from there when it is read again");
    Timeline unread;
    halt(unread, start);
    require(unread.takenAt == SteadyClock::time_point{}, "nothing is made of what was never read");
    // Another track whose position cannot be read: the track before it was playing, and nothing may stay counting.
    Timeline next = going;
    next.takenAt = {};
    halt(next, start + 62s);
    require(!next.playing && next.takenAt == SteadyClock::time_point{},
        "another track that cannot be read is not left playing");
    require(!next.known, "nor shown with the position and length of the track before it");

    // A seek is for the track it was made on: it is dropped when the range is another one by the time it is due.
    const Reported then = report(10000, 60000, true, utc), later = report(30000, 60000, false, utc + 20000);
    require(seekTarget(then, later, 25000) == 25000 * ticksPerMs, "the same range: from its start");
    require(!seekTarget(then, report(0, 90000, true, utc), 25000), "another length is another track");
    Reported moved = later;
    moved.start = 5000 * ticksPerMs;
    require(!seekTarget(then, moved, 25000), "so is another start");
    require(!seekTarget(then, {}, 25000) && !seekTarget({}, {}, 25000), "and nothing can be sought");
    require(seekTarget(then, later, 70000) == 60000 * ticksPerMs && seekTarget(then, later, -5) == 0, "within it");
    Reported narrow = later;
    narrow.minSeek = 1000 * ticksPerMs;
    narrow.maxSeek = 20000 * ticksPerMs;
    require(seekTarget(then, narrow, 25000) == 20000 * ticksPerMs && seekTarget(then, narrow, 0) ==
        1000 * ticksPerMs, "within what the player takes now");
}

Playing song();

// What stays between two listenings, and what is shown when the names cannot be read.
void checkLatest() {
    const SteadyClock::time_point start{1000s};
    Timeline track;
    takeReport(track, report(0, 60000, true, 1000000), start, 1000000 * ticksPerMs);
    Latest latest;
    const Playing played = song(); // One object: the lyrics are compared by which they are.
    require(!latest.fresh && latest.publish(played, track, start) && latest.fresh, "something was read");
    require(!latest.publish(played, track, start + 1s), "the same again changes nothing");
    latest.rest();
    require(!latest.fresh && latest.playing == played && latest.timeline.known, "kept while nothing is on screen");
    Playing other = played;
    other.title = L"other";
    require(latest.publish(other, track, start + 2s) && latest.playing.title == L"other", "and replaced by what plays");
    Playing failed;
    failed.waiting = false;
    failed.unavailable = true;
    latest.publish(failed, {}, start);
    latest.rest();
    require(latest.playing == Playing{}, "but not that the session could not be read");

    // A press is for what was on screen: another app, or for a seek another track, does not get it.
    Playing drawn = played;
    drawn.source = L"one.app";
    require(meantFor(drawn.source, L"one.app") && !meantFor(drawn.source, L"other.app") &&
        !meantFor(drawn.source, L"") && !meantFor(L"", L"one.app"), "only to the player that was drawn");
    const Aim aim = aimOf(drawn);
    Playing now = drawn;
    now.position += 5000;
    now.playing = false;
    require(aim == aimOf(now), "moving on is the same track");
    now.source = L"other.app";
    require(aim != aimOf(now), "the same names from another app are not");
    now = drawn;
    now.title = L"next";
    require(aim != aimOf(now), "nor another title");
    now = drawn;
    now.artist = L"other";
    require(aim != aimOf(now), "nor another artist");

    Playing playing = song();
    bool tried = false;
    require(namesUnread(playing, tried) && tried && playing.title == song().title, "once more first");
    require(!namesUnread(playing, tried) && !tried && playing.title.empty() && playing.artist.empty(),
        "then no names rather than the last track's");
}

void checkWork() {
    Signal signal;
    std::stop_source stop;
    const auto never = [] { return false; };
    constexpr unsigned urgent = 1, slow = 2;
    std::unique_lock lock(signal.mutex, std::defer_lock);
    const auto take = [&](std::optional<SteadyClock::time_point> until, SteadyClock::time_point from) {
        return signal.take(lock, stop.get_token(), until, slow, from, never);
    };
    signal.raise(urgent | slow);
    lock.lock();
    const auto distant = SteadyClock::now() + 60s;
    require(take(std::nullopt, distant) == urgent && signal.work == slow, "what is slow is left for later");
    require(take(SteadyClock::now() + 50ms, distant) == 0 && signal.work == slow, "the sleep may end earlier");
    const auto from = SteadyClock::now() + 100ms;
    require(take(std::nullopt, from) == slow && SteadyClock::now() >= from && signal.work == 0, "and is taken then");

    // Raised during a sleep that would have lasted: it still is taken when its time has come, and the reports that
    // follow the first do not wake the thread.
    lock.unlock();
    const auto again = SteadyClock::now() + 2s;
    std::jthread player([&] {
        for (int report = 0; report < 20; ++report) {
            std::this_thread::sleep_for(5ms);
            signal.raise(slow);
        }
    });
    lock.lock();
    unsigned taken = 0;
    int looked = 0;
    for (int turn = 0; !taken && turn < 10; ++turn)
        taken = signal.take(lock, stop.get_token(), std::nullopt, slow, again, [&] {
            ++looked;
            return false;
        });
    require(taken == slow && SteadyClock::now() >= again && signal.work == 0, "taken when its time has come");
    require(looked <= 8, "many reports, woken for once");
}

void checkLoader() {
    struct Gate {
        std::mutex mutex;
        std::condition_variable opened;
        std::map<std::wstring, bool> open;
        std::map<std::wstring, int> reads;
        std::map<std::wstring, std::wstring> words;
        int running = 0, most = 0, done = 0;
        void let(const std::wstring& title) {
            const std::lock_guard lock(mutex);
            open[title] = true;
            opened.notify_all();
        }
        int reading(const std::wstring& title) {
            const std::lock_guard lock(mutex);
            return reads[title];
        }
        bool until(const std::function<bool()>& met) {
            std::unique_lock lock(mutex);
            return opened.wait_for(lock, 10s, met);
        }
    };
    const auto gate = std::make_shared<Gate>(); // The threads of the loader may outlast this check.
    LyricsLoader loader(
        [gate](const LyricsKey& key) {
            std::unique_lock lock(gate->mutex);
            ++gate->reads[key.title];
            gate->most = std::max(gate->most, ++gate->running);
            gate->opened.notify_all();
            gate->opened.wait(lock, [&] { return gate->open[key.title]; });
            --gate->running;
            const auto words = gate->words.count(key.title) ? gate->words[key.title] : key.title;
            return LyricsFile{LyricsState::found, parseLrc(words)};
        },
        [gate] {
            const std::lock_guard lock(gate->mutex);
            ++gate->done;
            gate->opened.notify_all();
        });
    const LyricsKey one{L"folder", L"a", L"one"}, two{L"folder", L"a", L"two"}, three{L"folder", L"a", L"three"};
    const auto first = [](const std::shared_ptr<const LyricsFile>& file) {
        return file->lyrics.lines.empty() ? std::wstring() : file->lyrics.lines[0].text;
    };

    require(!loader.want({L"  ", L"a", L"one"}, true) && loader.of({L"", L"a", L"one"})->state == LyricsState::noFolder,
        "without a folder nothing is read");
    require(loader.want(one, false) && loader.of(one)->state == LyricsState::loading,
        "a read that does not return does not hold the caller");
    require(gate->until([&] { return gate->reads[L"one"] == 1; }), "it runs by itself");
    require(!loader.want(one, false) && !loader.want(one, true) && gate->reading(L"one") == 1,
        "one read for one track, waited for once");
    loader.wait(10ms);
    require(loader.of(one)->state == LyricsState::loading, "and waiting for it ends");

    require(loader.want(two, false) && gate->until([&] { return gate->reads[L"two"] == 1; }), "a second at once");
    require(loader.want(three, false), "a third has to wait");
    std::this_thread::sleep_for(100ms);
    require(gate->reading(L"three") == 0, "no more than two reads at once");
    gate->let(L"one");
    require(gate->until([&] { return gate->reads[L"three"] == 1; }), "and is read when one has returned");
    require(loader.of(three)->state == LyricsState::loading && gate->until([&] { return gate->done == 0; }),
        "the old answer is not for it");
    gate->let(L"two");
    gate->let(L"three");
    require(gate->until([&] { return gate->done == 1; }), "told once, for what is wanted");
    loader.wait(10s);
    const auto read = loader.of(three);
    require(first(read) == L"three" && loader.of(one)->state == LyricsState::loading, "the lyrics of this track only");

    require(!loader.want(three, false), "not read twice");
    require(loader.want(three, true), "unless asked to");
    loader.wait(10s);
    require(gate->reading(L"three") == 2 && loader.of(three) == read, "what says the same is kept");
    {
        const std::lock_guard lock(gate->mutex);
        gate->words[L"three"] = L"changed";
    }
    require(loader.want(three, true), "the file may have changed");
    loader.wait(10s);
    require(first(loader.of(three)) == L"changed", "and is read anew");
    require(gate->until([&] { return gate->running == 0 && gate->done == 3; }), "all have returned");
    require(gate->until([&] { return gate->most == 2; }), "never more than two at once");
}

// Plays a track from its start for this long, drawing whenever the schedule asks, and returns when it did.
std::vector<long long> play(const Lyrics* lyrics, bool position, bool lines, long long lengthMs, long long forMs) {
    const SteadyClock::time_point start{1000s};
    Timeline timeline;
    takeReport(timeline, report(0, lengthMs, true, 1'000'000), start, 1'000'000 * ticksPerMs);
    Shown shown{position, lines, 0, start};
    SteadyClock::time_point asked = start;
    std::vector<long long> drawn;
    for (;;) {
        const auto next = nextRedraw(timeline, lyrics, shown, asked);
        if (!next || *next > start + std::chrono::milliseconds(forMs)) return drawn;
        require(*next >= asked + redrawSpacing, "never more often than once a second");
        asked = shown.drawn = *next;
        shown.at = positionAt(timeline, *next);
        drawn.push_back(std::chrono::duration_cast<std::chrono::milliseconds>(*next - start).count());
        require(drawn.size() < 100000, "the schedule moves on");
    }
}

void checkSchedule() {
    const auto lyrics = parseLrc(L"[00:05.00]a\n[00:10.50]b\n[00:10.80]c\n[00:11.20]d\n[00:30.00]e");
    const auto lines = play(&lyrics, false, true, 60000, 60000);
    require(lines.size() == 4 && lines[0] >= 5000 && lines[0] <= 5100 && lines[1] >= 10500 && lines[1] <= 10600 &&
        lines[2] >= lines[1] + 1000 && lines[2] <= lines[1] + 1100 && lines[3] >= 30000 && lines[3] <= 30100,
        "once at each line, and once for lines that follow each other within a second");

    const auto ticks = play(nullptr, true, false, 60000, 60000);
    require(ticks.size() >= 58 && ticks.size() <= 60, "the time moves once a second, to the end and no further");
    require(play(nullptr, true, false, 5000, 60000).size() <= 5, "nothing after the end");

    // With both, a redraw for the time never holds back a line.
    const auto spread = parseLrc(L"[00:03.60]a\n[00:07.40]b\n[00:12.90]c");
    const auto both = play(&spread, true, true, 60000, 20000);
    for (const long long at : {3600, 7400, 12900})
        require(std::any_of(both.begin(), both.end(), [&](long long when) { return when >= at && when <= at + 100; }),
            "each line is drawn on time beside the clock");
    std::printf("redraws in 60 s of play: %zu with the time shown, %zu with 5 lines of lyrics only\n", ticks.size(),
        lines.size());

    const SteadyClock::time_point start{1000s};
    Timeline timeline;
    takeReport(timeline, report(0, 60000, true, 1'000'000), start, 1'000'000 * ticksPerMs);
    const Shown both_shown{true, true, 0, start};
    require(!nextRedraw(timeline, &lyrics, {}, start), "nothing on screen shows the position");
    require(!nextRedraw({}, &lyrics, both_shown, start), "no position");
    Timeline paused = timeline;
    paused.playing = false;
    require(!nextRedraw(paused, &lyrics, both_shown, start), "paused");
    require(!nextRedraw(timeline, &lyrics, {true, false, 60000, start}, start), "drawn at the end");
    const auto plain = parseLrc(L"mo\nmu");
    require(!nextRedraw(timeline, &plain, {false, true, 0, start}, start), "lyrics without times do not move");
    // A line that has passed since the view was drawn is drawn at once, not skipped.
    Timeline later = timeline;
    later.position = 8000;
    later.takenAt = start + 1s;
    const auto missed = nextRedraw(later, &lyrics, {false, true, 0, start}, start);
    require(missed && *missed == start + 1s, "a line passed since the last drawing is not lost");
}

// What the host would draw: parsed by its checks and laid out with sizes close to its own, which depend on the
// chosen fonts. textHeight is a line of the body face: 19 for Segoe UI, 21 for Noto Sans JP.
struct Drawn {
    std::shared_ptr<const dx::ViewNode> root; // The layout points into it, so it must not move with this.
    dx::ViewLayout layout;
    Shown shown;
};

Drawn hostDraws(const Playing& playing, Surface surface, luardex::Size room, int textHeight = 21,
    bool currentLyricOnly = false) {
    Drawn result;
    luardex::View view;
    try {
        view = draw(playing, surface, room, result.shown, currentLyricOnly);
    } catch (const std::invalid_argument& refused) {
        std::fprintf(stderr, "%s\n", refused.what());
        require(false, "the view can be built");
    }
    std::wstring error;
    const auto parsed = dx::parsePluginView(view.result(), error);
    if (!parsed) std::fprintf(stderr, "%ls\n", error.c_str());
    require(parsed.has_value(), "the host accepts the view");
    result.root = std::make_shared<const dx::ViewNode>(*parsed);
    dx::ViewMetrics metrics;
    metrics.control = 34;
    metrics.slider = 30;
    metrics.caption = textHeight - 1;
    metrics.measure = [textHeight](const dx::ViewNode& node, int width) {
        int columns = 0;
        for (const wchar_t character : node.text) columns += character >= 0x1100 ? 2 : 1;
        const bool quiet = node.type == dx::ViewType::label;
        const int wide = columns * (quiet ? 6 : 7), line = quiet ? textHeight - 3 : textHeight;
        if (node.type == dx::ViewType::button) return SIZE{wide + 28 + (node.glyph ? 24 : 0), 34};
        const int lines = std::max(1, (wide + width - 1) / std::max(1, width));
        return SIZE{std::min(wide, width), lines * line};
    };
    result.layout = dx::layoutPluginView(*result.root, room.width, metrics);
    return result;
}

std::vector<const dx::ViewPlacement*> parts(const Drawn& drawn, dx::ViewType type) {
    std::vector<const dx::ViewPlacement*> found;
    for (const auto& part : drawn.layout.parts)
        if (part.node->type == type) found.push_back(&part);
    return found;
}
size_t count(const Drawn& drawn, dx::ViewType type) { return parts(drawn, type).size(); }
bool says(const Drawn& drawn, std::wstring_view text) {
    return std::any_of(drawn.layout.parts.begin(), drawn.layout.parts.end(),
        [&](const dx::ViewPlacement& part) { return part.node->text.find(text) != std::wstring::npos; });
}

std::shared_ptr<const LyricsFile> file(LyricsState state, std::wstring_view text = {}) {
    return std::make_shared<const LyricsFile>(LyricsFile{state, parseLrc(text)});
}

Playing song() {
    Playing playing;
    playing.waiting = false;
    playing.found = playing.playing = playing.previous = playing.toggle = playing.next = playing.seek = true;
    playing.title = L"Title";
    playing.artist = L"Artist";
    playing.app = L"Player";
    playing.positioned = true;
    playing.position = 83000;
    playing.length = 225000;
    playing.lyrics = file(LyricsState::found,
        L"[00:10.00]one\n[01:00.00]two\n[01:20.00]three\n[01:30.00]four\n[01:40.00]five\n[01:50.00]six");
    return playing;
}

std::vector<Playing> states() {
    std::vector<Playing> all{Playing{}, song()};
    Playing state;
    state.waiting = false;
    all.push_back(state); // Nothing plays.
    state.unavailable = true;
    all.push_back(state);
    const auto with = [&](auto change) {
        Playing playing = song();
        change(playing);
        all.push_back(playing);
    };
    with([](Playing& playing) { playing.positioned = false; playing.position = playing.length = 0; });
    with([](Playing& playing) { playing.seek = false; });
    with([](Playing& playing) { playing.length = 0; });
    with([](Playing& playing) { playing.length = 36'000'000'000; playing.position = 35'999'999'999; });
    with([](Playing& playing) { playing.length = 3'600'000; playing.position = 3'600'000; });
    with([](Playing& playing) { playing.title.clear(); playing.artist.clear(); playing.app.clear(); });
    with([](Playing& playing) {
        playing.title = std::wstring(500, L'\u3042');
        playing.artist = std::wstring(500, L'W') + L"\n\t";
        playing.app = std::wstring(500, L'\u3044');
        playing.lyrics = file(LyricsState::found, L"[00:01.00]" + std::wstring(1000, L'\u3046'));
    });
    with([](Playing& playing) { playing.position = 0; });
    with([](Playing& playing) { playing.lyrics = file(LyricsState::found, L"[00:01.00]\n[01:00.00]\n[02:00.00]x"); });
    std::wstring plain;
    for (int index = 0; index < 300; ++index) plain += L"mo\n\nmu\n";
    with([&](Playing& playing) { playing.lyrics = file(LyricsState::found, plain); });
    with([](Playing& playing) { playing.lyrics.reset(); });
    for (const auto other : {LyricsState::badFolder, LyricsState::missing, LyricsState::unreadable, LyricsState::tooLarge,
             LyricsState::encoding, LyricsState::outside, LyricsState::empty, LyricsState::loading})
        with([other](Playing& playing) { playing.lyrics = file(other); });
    return all;
}

void checkViews() {
    int views = 0;
    for (const auto& playing : states()) {
        // The widths on both sides of where the layout changes; every few units of height.
        for (const int width : {92, 120, 156, 196, 236, 240, 256, 280, 284, 292, 332, 452})
            for (int height = 20; height <= 452; height += 4) {
                const luardex::Size room{width, height};
                const Layout layout = layoutFor(Surface::widget, room, playing);
                for (const int textHeight : {19, 21}) {
                    const Drawn drawn = hostDraws(playing, Surface::widget, room, textHeight);
                    ++views;
                    if (!playing.found || playing.waiting) continue;
                    const bool inARow = layout.shape == Layout::Shape::compact && !layout.stacked;
                    for (const auto* button : parts(drawn, dx::ViewType::button)) {
                        require(height < 34 || button->box.bottom <= height, "no button is cut off");
                        require(inARow || height < 38 || button->box.bottom <= height - height::spare ||
                            (!layout.stacked && layout.shape == Layout::Shape::compact), "and some room is left below");
                    }
                    for (const auto* image : parts(drawn, dx::ViewType::image))
                        require(image->box.right <= width, "the art is within the widget");
                    require((count(drawn, dx::ViewType::slider) == 1) == layout.seek, "a slider where one was planned");
                    for (const auto* bar : parts(drawn, dx::ViewType::slider))
                        require(!bar->node->valueShown, "the label says the time, so no seconds beside it");
                    require(!layout.seek || canSeek(playing), "and only where the player takes a position");
                    require((layout.shape != Layout::Shape::compact) || (!drawn.shown.position && !drawn.shown.lines),
                        "a small widget shows nothing that moves");
                    require(!drawn.shown.lines || layout.shape == Layout::Shape::large, "lyrics only when large");
                    if (layout.shape == Layout::Shape::large && drawn.shown.lines) {
                        const auto texts = parts(drawn, dx::ViewType::text);
                        require(texts.size() == 2 && texts[1]->box.bottom <= height, "the line being sung is seen");
                    }
                }
            }
        const Drawn panel = hostDraws(playing, Surface::panel, {332, 600});
        ++views;
        if (playing.found) require(count(panel, dx::ViewType::button) == 3, "all the buttons in the panel");
    }
    std::printf("%d views accepted by the host's checks\n", views);

    const Playing playing = song();
    // The widget as it was placed before (320x148) keeps the art, the time and all three buttons.
    const Drawn old = hostDraws(playing, Surface::widget, {292, 120});
    require(count(old, dx::ViewType::image) == 1 && count(old, dx::ViewType::button) == 3 &&
        count(old, dx::ViewType::progress) == 1 && count(old, dx::ViewType::slider) == 0 && old.shown.position &&
        !old.shown.lines && says(old, L"1:23 / 3:45 ・ Artist"), "the old size: a bar, the artist beside the time");
    // As it is placed now (320x184) there is a slider.
    const Drawn usual = hostDraws(playing, Surface::widget, {292, 156});
    require(count(usual, dx::ViewType::slider) == 1 && count(usual, dx::ViewType::button) == 3 &&
        says(usual, L"Artist ・ Player") && !usual.shown.lines, "the declared size: a slider and the app's name");
    const Drawn little = hostDraws(playing, Surface::widget, {92, 92});
    require(count(little, dx::ViewType::image) == 1 && count(little, dx::ViewType::button) == 1 &&
        count(little, dx::ViewType::slider) == 0 && count(little, dx::ViewType::text) == 0, "small: art and play");
    const Drawn flat = hostDraws(playing, Surface::widget, {292, 48});
    require(count(flat, dx::ViewType::image) == 1 && count(flat, dx::ViewType::button) == 1, "flat: the same");
    const Drawn large = hostDraws(playing, Surface::widget, {292, 292});
    require(large.shown.lines && says(large, L"two") && says(large, L"three") && says(large, L"four"),
        "large: the lines around the one being sung");
    const auto sung = parts(large, dx::ViewType::text);
    require(sung.size() == 2 && sung[1]->node->text == L"three" && sung[1]->node->style == dx::ViewStyle::strong,
        "which is marked");
    const Drawn panel = hostDraws(playing, Surface::panel, {332, 600});
    require(panel.shown.lines && panel.shown.position && says(panel, L"再生元: Player"), "the panel");

    Playing fixed = playing;
    fixed.seek = false;
    for (const auto& [surface, room] : {std::pair{Surface::widget, luardex::Size{292, 156}},
             std::pair{Surface::widget, luardex::Size{292, 292}}, std::pair{Surface::panel, luardex::Size{332, 600}}}) {
        const Drawn drawn = hostDraws(fixed, surface, room);
        require(count(drawn, dx::ViewType::slider) == 0 && count(drawn, dx::ViewType::progress) == 1,
            "a player that takes no position gets a bar and no slider");
    }

    Playing silent = playing;
    silent.positioned = false;
    silent.position = silent.length = 0;
    const Drawn unplaced = hostDraws(silent, Surface::panel, {332, 600});
    require(says(unplaced, L"このアプリは再生の位置を出していません") && says(unplaced, L"one") && says(unplaced, L"six") &&
        !unplaced.shown.position && !unplaced.shown.lines && count(unplaced, dx::ViewType::slider) == 0 &&
        count(unplaced, dx::ViewType::progress) == 0, "without a position: the lyrics from the top, nothing moves");

    Playing long_plain = playing;
    std::wstring text;
    for (int index = 0; index < 100; ++index) text += L"mo\n";
    long_plain.lyrics = file(LyricsState::found, text);
    require(says(hostDraws(long_plain, Surface::panel, {332, 600}), L"ほかに 60 行"), "the rest is counted");

    Playing gone;
    gone.waiting = false;
    require(says(hostDraws(gone, Surface::widget, {292, 156}), L"再生中のメディアはありません"), "the player ended");
    require(timeText(0) == L"0:00" && timeText(61'999) == L"1:01" && timeText(3'661'000) == L"1:01:01", "times");
}

void checkCurrentLyric() {
    Playing playing = song();
    const auto widget = [&] { return hostDraws(playing, Surface::widget, {292, 48}, 21, true); };
    const auto line = [&](long long position, std::wstring_view expected) {
        playing.position = position;
        const auto drawn = widget();
        const auto text = parts(drawn, dx::ViewType::text);
        require(drawn.root->children.size() == 1 && text.size() == 1 && text[0]->node->text == expected &&
            text[0]->node->style == dx::ViewStyle::strong && text[0]->box.bottom <= 48,
            "a short widget shows just the current line");
        require(drawn.shown.lines && !drawn.shown.position && drawn.shown.at == position,
            "redraw at lyric boundaries instead of drawing a running clock");
    };
    line(9999, L"\u266A");
    line(10000, L"one");
    line(79999, L"two");
    line(80000, L"three");
    line(60000, L"two"); // Seek backwards.

    const auto panel = hostDraws(playing, Surface::panel, {332, 600}, 21, true);
    require(panel.shown.position && says(panel, L"three") && count(panel, dx::ViewType::button) == 3,
        "playback controls and surrounding lines are still available on the panel");

    playing.lyrics = file(LyricsState::found, L"[00:01]words\n[00:02]");
    line(2000, L"\u266A");
    playing.positioned = false;
    const auto withoutPosition = widget();
    require(!withoutPosition.shown.lines && says(withoutPosition, L"再生の位置を取得できません"), "missing position");
    playing.positioned = true;
    playing.lyrics = file(LyricsState::found, L"without timestamps");
    const auto untimed = widget();
    require(!untimed.shown.lines && says(untimed, L"時刻付きの .lrc が必要です"), "untimed file");
    playing.lyrics = file(LyricsState::missing);
    const auto missing = widget();
    require(!missing.shown.lines && says(missing, L"歌詞ファイルがありません"), "missing file");
}

void checkCrossVersionSlider() {
    auto metricsFor = [](int textHeight) {
        dx::ViewMetrics metrics;
        metrics.control = 34;
        metrics.slider = 30;
        metrics.caption = textHeight - 1;
        metrics.measure = [textHeight](const dx::ViewNode& node, int width) {
            int columns = 0;
            for (const wchar_t character : node.text) columns += character >= 0x1100 ? 2 : 1;
            const bool quiet = node.type == dx::ViewType::label;
            const int wide = columns * (quiet ? 6 : 7), line = quiet ? textHeight - 3 : textHeight;
            if (node.type == dx::ViewType::button) return SIZE{wide + 28 + (node.glyph ? 24 : 0), 34};
            const int lines = std::max(1, (wide + width - 1) / std::max(1, width));
            return SIZE{std::min(wide, width), lines * line};
        };
        return metrics;
    };
    const auto findSlider = [](const dx::ViewLayout& layout) -> const dx::ViewPlacement* {
        for (const auto& part : layout.parts)
            if (part.node->type == dx::ViewType::slider) return &part;
        return nullptr;
    };

    const Playing playing = song();
    const auto metrics = metricsFor(21);
    for (const auto& [surface, room] : {std::pair{Surface::widget, luardex::Size{292, 156}},
             std::pair{Surface::widget, luardex::Size{292, 292}}, std::pair{Surface::panel, luardex::Size{332, 600}}}) {
        Shown shown;
        const auto view = draw(playing, surface, room, shown);
        std::wstring json(view.result().Stringify());
        constexpr std::wstring_view key = L",\"showValue\":false";
        const auto at = json.find(key);
        require(at != std::wstring::npos, "music slider omits raw seconds value");
        std::wstring error;
        const auto current = dx::parsePluginView(view.result(), error);
        require(current.has_value(), "current host accepts music view");
        const auto currentLayout = dx::layoutPluginView(*current, room.width, metrics);
        const auto* currentSlider = findSlider(currentLayout);
        require(currentSlider && !currentSlider->node->valueShown, "current host keeps showValue false");

        json.erase(at, key.size());
        const auto stripped = dx::parsePluginView(winrt::Windows::Data::Json::JsonObject::Parse(json), error);
        require(stripped.has_value(), "pre-#466 stripped music view parses");
        const auto strippedLayout = dx::layoutPluginView(*stripped, room.width, metrics);
        const auto* strippedSlider = findSlider(strippedLayout);
        require(strippedSlider && strippedSlider->node->valueShown, "stripped slider defaults valueShown to true");
        require(strippedLayout.height == currentLayout.height &&
            (strippedSlider->box.bottom - strippedSlider->box.top) ==
                (currentSlider->box.bottom - currentSlider->box.top),
            "showValue does not change layout height");
        for (const auto& part : strippedLayout.parts)
            require(part.box.left >= 0 && part.box.right <= room.width && part.box.right >= part.box.left &&
                part.box.top >= 0 && part.box.bottom <= strippedLayout.height && part.box.bottom >= part.box.top,
                "stripped music view stays within width");
    }

    // Legacy pre-#466 music view omitting image.size, image.label, slider.showValue and slider.step.
    const std::wstring legacy =
        LR"({"view":{"type":"column","children":[{"type":"image","source":"media.artwork"},)"
        LR"({"type":"slider","id":"seek","label":"1:23 / 3:45","value":83,"min":0,"max":225},)"
        LR"({"type":"button","id":"toggle","label":"停止"}]}})";
    std::wstring error;
    const auto parsed = dx::parsePluginView(winrt::Windows::Data::Json::JsonObject::Parse(legacy), error);
    require(parsed.has_value() && parsed->children.size() == 3, "legacy music view accepted");
    require(parsed->children[0].type == dx::ViewType::image && parsed->children[0].value == 48 &&
        parsed->children[0].text.empty(), "legacy image defaults");
    require(parsed->children[1].type == dx::ViewType::slider && parsed->children[1].valueShown &&
        std::abs(parsed->children[1].step - 2.25) < 1e-9, "legacy slider defaults");
    for (const luardex::Size room : {luardex::Size{92, 92}, luardex::Size{292, 120},
             luardex::Size{292, 156}, luardex::Size{292, 292}}) {
        const auto layout = dx::layoutPluginView(*parsed, room.width, metrics);
        require(layout.height >= 0, "legacy music layout height");
        for (const auto& part : layout.parts)
            require(part.box.left >= 0 && part.box.right <= room.width && part.box.right >= part.box.left &&
                part.box.top >= 0 && part.box.bottom <= layout.height && part.box.bottom >= part.box.top,
                "legacy music layout stays within bounds");
    }
}
}

int main() {
    winrt::init_apartment();
    checkDecoding();
    checkParsing();
    checkNames();
    checkFiles();
    checkTimeline();
    checkLatest();
    checkWork();
    checkLoader();
    checkSchedule();
    checkViews();
    checkCurrentLyric();
    checkCrossVersionSlider();
    std::puts("music sample ok");
    return 0;
}
