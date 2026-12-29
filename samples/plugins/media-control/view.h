#pragma once
// What the widget and the panel show, by their room: the art with play/pause when small; the title, the position
// and all three buttons in the middle; the lyrics too when large.
#include "luardex_plugin.h"
#include "lyrics_file.h"
#include "text.h"
#include "timing.h"

// What plays, as a view is drawn from it. Times are in milliseconds from the start of the track.
struct Playing {
    bool waiting = true, unavailable = false, found = false, playing = false;
    bool previous = false, toggle = false, next = false, seek = false; // What the player allows.
    std::wstring title, artist, app; // app is empty where its name is not known.
    std::wstring source;             // The app id of the session this was read from.
    bool positioned = false;         // The player gives a position.
    long long position = 0, length = 0;
    std::shared_ptr<const LyricsFile> lyrics;
    bool operator==(const Playing&) const = default;
};

enum class Surface { widget, panel };

// A slider is offered only where the player accepts a position.
inline bool canSeek(const Playing& playing) {
    return playing.seek && playing.positioned && playing.length >= 1000;
}

struct Layout {
    enum class Shape { compact, medium, large, panel };
    Shape shape = Shape::compact;
    int image = 0;           // The side of the art; 0: left out.
    bool stacked = false;    // small: the button below the art instead of beside it.
    bool skips = false;      // Previous and next beside play/pause.
    bool shortLabels = false;
    bool artistLine = false; // Otherwise the artist follows the time.
    bool seek = false;       // A slider; otherwise a bar.
    bool time = false;       // Where the track is.
    int lyricLines = 0;
};

// Heights as the host draws these parts, in DIP, with the taller of its usual fonts, and some room left below the
// last part.
namespace height {
inline constexpr int title = 21, label = 18, gap = 8, button = 34, bar = 26, slider = 50, lyric = label + gap,
    lyrics = title + gap + label, spare = 4; // lyrics: the line being sung and the next.
}
inline constexpr int wideRoom = 240, threeButtons = 284;

inline Layout layoutFor(Surface surface, luardex::Size room, const Playing& playing) {
    using namespace height;
    Layout layout;
    const bool timed = playing.positioned && playing.length > 0;
    if (surface == Surface::panel) {
        layout.shape = Layout::Shape::panel;
        layout.image = 96;
        layout.skips = layout.artistLine = true;
        layout.seek = canSeek(playing);
        layout.time = playing.positioned;
        layout.lyricLines = 9;
        return layout;
    }
    const int usable = std::max(0, room.height - spare);
    const int barBlock = timed ? bar + gap : playing.positioned ? label + gap : 0;
    const int sliderBlock = canSeek(playing) ? slider + gap : barBlock;
    const bool wide = room.width >= wideRoom;
    layout.shortLabels = room.width < threeButtons;

    // The large view and the panel say that there is no position, in the place of the bar.
    const int large = 64 + gap + (playing.positioned ? sliderBlock : label + gap) + button + gap + lyrics;
    if (wide && usable >= large) {
        layout.shape = Layout::Shape::large;
        layout.image = 64;
        layout.skips = layout.artistLine = true;
        layout.seek = canSeek(playing);
        layout.time = playing.positioned;
        layout.lyricLines = std::min(9, 2 + (usable - large) / lyric);
        return layout;
    }
    if (wide && usable >= 40 + gap + barBlock + button) {
        layout.shape = Layout::Shape::medium;
        layout.skips = true;
        layout.seek = canSeek(playing) && usable >= title + gap + label + gap + sliderBlock + button;
        layout.time = playing.positioned;
        const int below = gap + (layout.seek ? sliderBlock : barBlock) + button;
        layout.artistLine = usable >= title + gap + label + below;
        layout.image = layout.artistLine && usable >= 48 + below ? 48 : 40;
        return layout;
    }
    layout.shortLabels = true;
    if (usable >= 40 + gap + button) {
        layout.stacked = true;
        layout.image = std::min({96, std::max(16, room.width), usable - gap - button});
        layout.skips = room.width >= threeButtons;
        return layout;
    }
    const int side = std::clamp(room.height - spare, 16, 48);
    if (room.width >= side + gap + 92) layout.image = side; // Play/pause keeps its place before the art does.
    return layout;
}

inline std::wstring timeText(long long milliseconds) {
    const long long seconds = std::max(0LL, milliseconds) / 1000;
    const auto two = [](long long value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); };
    if (seconds >= 3600)
        return std::to_wstring(seconds / 3600) + L':' + two(seconds / 60 % 60) + L':' + two(seconds % 60);
    return std::to_wstring(seconds / 60) + L':' + two(seconds % 60);
}

inline const wchar_t* lyricsNote(LyricsState state) {
    switch (state) {
    case LyricsState::loading: return L"歌詞を読み込んでいます";
    case LyricsState::noFolder: return L"歌詞は設定でフォルダーを指定すると出ます";
    case LyricsState::badFolder: return L"歌詞のフォルダーが見つかりません";
    case LyricsState::missing: return L"歌詞ファイルがありません";
    case LyricsState::unreadable: return L"歌詞ファイルを開けません";
    case LyricsState::tooLarge: return L"歌詞ファイルが大きすぎます（1 MiB まで）";
    case LyricsState::encoding: return L"歌詞ファイルは UTF-8 か UTF-16 にします";
    case LyricsState::outside: return L"歌詞ファイルがフォルダーの外を指しています";
    case LyricsState::empty: return L"歌詞ファイルに歌詞がありません";
    case LyricsState::found: break;
    }
    return L"";
}

namespace drawing {
// As many columns as fit this width in one line, an East Asian character counting as two.
inline size_t columns(int width) { return static_cast<size_t>(std::clamp(width / 8, 8, 120)); }

inline void buttons(luardex::View view, const Playing& playing, const Layout& layout) {
    auto row = view.row();
    if (layout.skips) row.button(L"previous", L"前へ", L'\uE892', !playing.previous);
    row.button(L"toggle", !playing.playing ? L"再生" : layout.shortLabels ? L"停止" : L"一時停止",
        playing.playing ? L'\uE769' : L'\uE768', !playing.toggle);
    if (layout.skips) row.button(L"next", L"次へ", L'\uE893', !playing.next);
}

inline void names(luardex::View view, const Playing& playing, const Layout& layout, int width) {
    view.text(playing.title.empty() ? L"（タイトルなし）" : shown(playing.title, columns(width)), L"strong");
    if (!layout.artistLine) return;
    std::wstring line = playing.artist;
    if (layout.shape != Layout::Shape::panel && !playing.app.empty())
        line += (line.empty() ? L"" : L" ・ ") + playing.app;
    if (!line.empty()) view.label(shown(line, columns(width)));
    if (layout.shape == Layout::Shape::panel && !playing.app.empty())
        view.label(shown(L"再生元: " + playing.app, columns(width)));
}

inline void position(luardex::View& view, const Playing& playing, const Layout& layout, Shown& drawn) {
    if (!layout.time) {
        if (!playing.positioned && (layout.shape == Layout::Shape::panel || layout.shape == Layout::Shape::large))
            view.label(L"このアプリは再生の位置を出していません");
        return;
    }
    drawn.position = true;
    const long long at = std::max(0LL, playing.position);
    if (playing.length <= 0) {
        view.label(timeText(at));
        return;
    }
    std::wstring label = timeText(at) + L" / " + timeText(playing.length);
    if (!layout.artistLine && !playing.artist.empty()) label += L" ・ " + playing.artist;
    label = shown(label, luardex::wire::labelUnits);
    if (!layout.seek) {
        view.progress(std::min(1.0, static_cast<double>(at) / static_cast<double>(playing.length)), label);
        return;
    }
    // In seconds, with steps coarse enough for the slider's limit on very long tracks.
    const double last = std::min(1e9, std::floor(static_cast<double>(playing.length) / 1000));
    const double step = std::max(1.0, std::ceil(last / luardex::wire::sliderSteps));
    // The label says the time, so the seconds are not written beside it.
    view.slider(L"seek", label, std::min(last, std::floor(static_cast<double>(at) / 1000)), 0, last, step, false, false);
}

inline void words(luardex::View& view, const std::wstring& line, size_t most, bool sung) {
    const auto text = line.empty() ? std::wstring(L"\u266A") : shown(line, most);
    if (sung) view.text(text, L"strong");
    else view.label(text);
}

inline void currentLyric(luardex::View& view, const Playing& playing, int width, Shown& drawn) {
    const auto state = playing.lyrics ? playing.lyrics->state : LyricsState::noFolder;
    if (state != LyricsState::found) {
        view.label(lyricsNote(state));
        return;
    }
    const auto& lyrics = playing.lyrics->lyrics;
    if (!lyrics.synced) {
        view.label(L"時刻付きの .lrc が必要です");
        return;
    }
    if (!playing.positioned) {
        view.label(L"再生の位置を取得できません");
        return;
    }
    drawn.lines = true;
    const auto at = lineAt(lyrics, playing.position);
    words(view, at ? lyrics.lines[*at].text : L"", columns(width), true);
}

inline void lyrics(luardex::View& view, const Playing& playing, const Layout& layout, int width, Shown& drawn) {
    const bool panel = layout.shape == Layout::Shape::panel;
    const auto state = playing.lyrics ? playing.lyrics->state : LyricsState::noFolder;
    if (state != LyricsState::found) {
        view.label(lyricsNote(state));
        return;
    }
    const Lyrics& lyrics = playing.lyrics->lyrics;
    // The panel scrolls, so a long line may take two there; in a widget each line keeps to one.
    const size_t most = panel ? columns(2 * width) : columns(width);
    size_t room = static_cast<size_t>(layout.lyricLines);
    if (lyrics.synced && playing.positioned) {
        drawn.lines = true;
        const auto at = lineAt(lyrics, playing.position);
        size_t index = at ? *at : 0;
        if (at && *at > 0 && room >= 3) {
            words(view, lyrics.lines[*at - 1].text, most, false);
            --room;
        }
        if (!at) {
            words(view, {}, most, true); // Before the first line.
            --room;
        }
        for (; room && index < lyrics.lines.size(); ++index, --room)
            words(view, lyrics.lines[index].text, most, at && index == *at);
        return;
    }
    if (lyrics.synced) {
        view.label(L"位置が分からないので先頭から出します");
        room = room > 1 ? room - 1 : 1;
    }
    if (panel) room = 40; // All of an ordinary song; a view holds 64 parts.
    const size_t count = std::min(room, lyrics.lines.size());
    for (size_t index = 0; index < count; ++index) {
        if (!lyrics.synced && lyrics.lines[index].text.empty()) view.spacer();
        else words(view, lyrics.lines[index].text, most, false);
    }
    if (panel && count < lyrics.lines.size())
        view.label(L"ほかに " + std::to_wstring(lyrics.lines.size() - count) + L" 行あります");
}
}

// drawn is told what of the position this view shows, to decide when it has to be drawn again.
inline luardex::View draw(const Playing& playing, Surface surface, luardex::Size room, Shown& drawn,
    bool currentLyricOnly = false) {
    drawn = {};
    drawn.at = playing.position;
    luardex::View view;
    const bool narrow = surface == Surface::widget && room.width < wideRoom;
    if (playing.waiting) {
        view.label(L"読み込み中");
        return view;
    }
    if (playing.unavailable || !playing.found) {
        view.label(playing.unavailable ? (narrow ? L"読み取れません" : L"この PC では再生の情報を読み取れません") :
            narrow ? L"再生なし" : L"再生中のメディアはありません");
        return view;
    }
    if (surface == Surface::widget && currentLyricOnly) {
        drawing::currentLyric(view, playing, room.width, drawn);
        return view;
    }
    const Layout layout = layoutFor(surface, room, playing);
    constexpr std::wstring_view art = L"再生中の曲の画像";
    if (layout.shape == Layout::Shape::compact) {
        if (layout.stacked) {
            view.image(luardex::wire::artworkSource, layout.image, art);
            drawing::buttons(view, playing, layout);
        } else if (layout.image) {
            auto row = view.row();
            row.image(luardex::wire::artworkSource, layout.image, art);
            row.button(L"toggle", playing.playing ? L"停止" : L"再生", playing.playing ? L'\uE769' : L'\uE768',
                !playing.toggle);
        } else drawing::buttons(view, playing, layout);
        return view;
    }
    auto header = view.row();
    header.image(luardex::wire::artworkSource, layout.image, art);
    drawing::names(header.column(), playing, layout, room.width - layout.image - height::gap);
    drawing::position(view, playing, layout, drawn);
    drawing::buttons(view, playing, layout);
    if (layout.lyricLines) drawing::lyrics(view, playing, layout, room.width, drawn);
    return view;
}
