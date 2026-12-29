// What is playing, with its art, position and lyrics, as a desktop widget and as a panel under a top bar button.
// It reads the Windows media session itself, so it sees the title and artist of whatever plays; the art is drawn
// by the host. It listens only while one of the two is on screen, and wakes by itself only for what changes there
// while something plays. Lyrics are .lrc files in a folder the user chooses, which are only read.
#include "luardex_data.h"
#include "latest.h"
#include "loader.h"
#include "timing.h"
#include "view.h"
#include "wait.h"
#include "work.h"
#include <windows.h>
#include <shobjidl.h>
#include <winrt/Windows.Media.Control.h>
#include <mutex>
#include <thread>

namespace {
using namespace winrt::Windows::Media::Control;
using Manager = GlobalSystemMediaTransportControlsSessionManager;
using Session = GlobalSystemMediaTransportControlsSession;
using namespace std::chrono_literals;

constexpr auto seekSettles = 250ms;           // A slider being dragged sends on; the player is asked once it rests.
constexpr auto reportSpacing = 250ms;         // Some players report their timeline many times a second.
constexpr auto lyricsPatience = 100ms;        // A file of this PC is read by then, and is drawn with its track.
constexpr auto firstRead = 200ms;             // Waited for by a view that has just come on screen.
constexpr luardex::Size panelRoom{332, 600};  // The host's panel, for its parts.
constexpr luardex::Size usualRoom{292, 156};  // The declared widget, for a host that does not say.

// What there is to do; the event handlers, which can run after they have been removed, only set these.
namespace due {
constexpr unsigned session = 1, media = 2, playback = 4, lyrics = 8, schedule = 16, timeline = 32, read = 64;
}

// The name Windows shows for the app of a session; nothing where it cannot be told.
std::wstring appName(const std::wstring& id) {
    if (id.empty()) return {};
    std::wstring name;
    IShellItem* item = nullptr;
    PWSTR title = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName((L"shell:AppsFolder\\" + id).c_str(), nullptr, IID_PPV_ARGS(&item)))) {
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &title)) && title) name = title;
        item->Release();
    }
    CoTaskMemFree(title);
    if (name.empty() && id.size() > 4 && !_wcsicmp(id.c_str() + id.size() - 4, L".exe")) {
        const size_t slash = id.find_last_of(L'\\'), start = slash == std::wstring::npos ? 0 : slash + 1;
        name = id.substr(start, id.size() - 4 - start);
    }
    return name;
}

class Watcher {
public:
    // Returns at once: the thread subscribes and unsubscribes on its own, so no request waits for that.
    void show(Surface surface, bool visible) {
        {
            const std::lock_guard lock(signal_->mutex);
            (surface == Surface::panel ? panelOpen_ : widgetShown_) = visible;
            if (!visible) drawnOn(surface) = {};
            // What was pressed on views that have gone is not passed on when one comes back. Cleared here, not by the
            // thread: it ends a listening after a view may have come back and been used.
            if (!wanted()) {
                commands_.clear();
                seek_.reset();
                pending_.reset();
            }
            // A lyrics file added in the meantime is found when the view is opened again.
            signal_->work |= visible ? due::lyrics : due::schedule;
        }
        signal_->wake.notify_all();
        if (visible && !thread_.joinable())
            thread_ = std::jthread([this](std::stop_token stop) { watch(stop); });
    }
    void folder(std::wstring chosen) {
        {
            const std::lock_guard lock(signal_->mutex);
            if (folder_ == chosen) return;
            folder_ = std::move(chosen);
        }
        signal_->raise(due::lyrics);
    }
    luardex::View view(Surface surface, luardex::Size room, bool currentLyricOnly = false) {
        std::unique_lock lock(signal_->mutex);
        // A view that has just come back is drawn with what plays now, if that can be read quickly; otherwise with
        // what it showed before, and again when it has been read.
        if (wanted() && !latest_.fresh) signal_->wake.wait_for(lock, firstRead, [&] { return latest_.fresh; });
        Playing playing = latest_.playing;
        const auto now = SteadyClock::now();
        playing.positioned = latest_.timeline.known;
        playing.length = latest_.timeline.length;
        // The position that was asked for, until the player has it.
        playing.position = pending_ ? *pending_ : positionAt(latest_.timeline, now);
        aimOn(surface) = aimOf(playing);
        Shown& drawn = drawnOn(surface);
        auto result = draw(playing, surface, room, drawn, currentLyricOnly);
        drawn.drawn = now;
        lock.unlock();
        signal_->raise(due::schedule);
        return result;
    }
    // The player is asked by the thread, so that input() returns at once.
    void control(Surface surface, std::wstring_view id) {
        {
            const std::lock_guard lock(signal_->mutex);
            if (commands_.size() < 16) commands_.push_back({std::wstring(id), aimOn(surface).source});
        }
        signal_->raise(due::schedule);
    }
    void seek(Surface surface, double seconds) {
        {
            const std::lock_guard lock(signal_->mutex);
            // Not for another track than the one the slider was drawn for.
            if (!canSeekNow() || aimOn(surface) != aimOf(latest_.playing)) return;
            seekAim_ = aimOn(surface);
            const auto position = static_cast<long long>(std::clamp(seconds, 0.0, 1e9) * 1000);
            seek_ = pending_ = std::clamp(position, latest_.timeline.minSeek, latest_.timeline.maxSeek);
            seekSeen_ = latest_.timeline.said;
            seekAt_ = SteadyClock::now() + seekSettles;
        }
        signal_->raise(due::schedule);
        redraw(); // The time follows the slider; the host keeps the slider where it is held.
    }

private:
    struct Press {
        std::wstring id, source;
    };
    Shown& drawnOn(Surface surface) { return surface == Surface::panel ? panel_ : widget_; }
    Aim& aimOn(Surface surface) { return surface == Surface::panel ? panelAim_ : widgetAim_; }
    bool wanted() const { return widgetShown_ || panelOpen_; }
    bool canSeekNow() const {
        const Timeline& timeline = latest_.timeline;
        return latest_.playing.seek && timeline.known && timeline.length >= 1000 && timeline.maxSeek > timeline.minSeek;
    }
    // Only under the lock. A seek that is waiting, or the next change of what is shown.
    std::optional<SteadyClock::time_point> redrawDue() const {
        if (pending_) return std::nullopt;
        const Lyrics* lyrics = latest_.playing.lyrics ? &latest_.playing.lyrics->lyrics : nullptr;
        const auto widget = nextRedraw(latest_.timeline, lyrics, widget_, asked_);
        const auto panel = nextRedraw(latest_.timeline, lyrics, panel_, asked_);
        if (widget && panel) return std::min(*widget, *panel);
        return widget ? widget : panel;
    }
    void redraw() {
        {
            const std::lock_guard lock(signal_->mutex);
            asked_ = SteadyClock::now();
        }
        luardex::invalidate();
    }
    void publish(const Playing& next, const Timeline& timeline) {
        bool changed;
        {
            const std::lock_guard lock(signal_->mutex);
            changed = latest_.publish(next, timeline, SteadyClock::now());
            // A seek that waits was made for the track before this one.
            if (pending_ && (seekAim_ != aimOf(next) || !sameRange(seekSeen_, timeline.said))) {
                seek_.reset();
                pending_.reset();
                changed = true;
            }
        }
        signal_->wake.notify_all(); // A view may be waiting for this.
        if (changed) redraw();
    }
    void watch(std::stop_token stop) {
        winrt::init_apartment();
        Remembered kept; // Of the last track, for when it is listened to again.
        try {
            while (awaitWanted(stop)) {
                try {
                    listen(stop, kept);
                } catch (const winrt::hresult_error&) {
                    Playing failed;
                    failed.waiting = false;
                    failed.unavailable = true;
                    publish(failed, {});
                    std::unique_lock lock(signal_->mutex); // Try again the next time it is shown.
                    signal_->wake.wait(lock, stop, [&] { return !wanted(); });
                }
                const std::lock_guard lock(signal_->mutex);
                latest_.rest();
            }
        } catch (const std::runtime_error&) {
            // The host has gone.
        }
        winrt::uninit_apartment();
    }
    // Waits until a view is on screen. False when the plugin is ending.
    bool awaitWanted(std::stop_token const& stop) {
        std::unique_lock lock(signal_->mutex);
        // wait() also reports a condition that already holds after a stop; that is the end all the same.
        return signal_->wake.wait(lock, stop, [&] { return wanted(); }) && !stop.stop_requested();
    }
    void listen(std::stop_token stop, Remembered& kept) {
        const auto request = Manager::RequestAsync();
        if (!finished(request, stop)) {
            if (stop.stop_requested()) return;
            winrt::throw_hresult(E_FAIL);
        }
        const auto manager = request.GetResults();
        const auto signal = signal_;
        const auto raise = [signal](unsigned what) {
            return [signal, what](auto&&, auto&&) { signal->raise(what); };
        };
        const auto current = manager.CurrentSessionChanged(winrt::auto_revoke, raise(due::session));
        Session::MediaPropertiesChanged_revoker properties;
        Session::PlaybackInfoChanged_revoker playback;
        Session::TimelinePropertiesChanged_revoker timeline;
        Session heard{nullptr};
        Playing next;
        Timeline track;
        std::wstring app;
        SteadyClock::time_point readAt{}; // When the timeline was last read.
        bool namesTried = false;
        const auto remember = [&] {
            if (!app.empty()) kept = {app, next.title, next.artist, track};
        };
        signal->raise(due::session);
        for (;;) {
            unsigned work;
            std::vector<Press> commands;
            std::wstring folder;
            {
                std::unique_lock lock(signal->mutex);
                auto until = redrawDue();
                if (seek_) until = until ? std::min(*until, seekAt_) : seekAt_;
                work = signal->take(lock, stop, until, due::timeline, readAt + reportSpacing, [&] { return !wanted(); });
                if (stop.stop_requested() || !wanted()) {
                    remember();
                    return;
                }
                commands.swap(commands_);
                folder = folder_;
            }
            // A view that has just come back has its buttons before the session has been taken up again.
            for (const auto& command : commands) send(heard ? heard : manager.GetCurrentSession(), command);

            constexpr unsigned reads = due::media | due::playback | due::timeline;
            if (work & (due::session | reads | due::lyrics | due::read)) {
                const auto session = manager.GetCurrentSession();
                if (session != heard || (work & due::session)) {
                    properties.revoke();
                    playback.revoke();
                    timeline.revoke();
                    remember();
                    heard = session;
                    track = {};
                    next = {};
                    app.clear();
                    namesTried = false;
                    if (session) {
                        properties = session.MediaPropertiesChanged(winrt::auto_revoke, raise(due::media));
                        playback = session.PlaybackInfoChanged(winrt::auto_revoke, raise(due::playback));
                        timeline = session.TimelinePropertiesChanged(winrt::auto_revoke, raise(due::timeline));
                    }
                    work |= due::media | due::playback;
                }
                next.waiting = false;
                next.found = session != nullptr;
                // A player can be closing while it is read; show what could be read.
                if (session) try {
                    if (app.empty()) {
                        app = session.SourceAppUserModelId();
                        next.source = app;
                        next.app = appName(app);
                    }
                    if (work & due::media) {
                        bool named = false;
                        try {
                            const auto asked = session.TryGetMediaPropertiesAsync();
                            if (finished(asked, stop))
                                if (const auto media = asked.GetResults()) {
                                    const std::wstring title(media.Title()), artist(media.Artist());
                                    if (title != next.title || artist != next.artist) {
                                        // Another track: its position is taken anew.
                                        track.takenAt = {};
                                    }
                                    next.title = title;
                                    next.artist = artist;
                                    named = true;
                                }
                        } catch (const winrt::hresult_error&) {
                            luardex::log(L"The title could not be read");
                        }
                        if (named) namesTried = false;
                        else if (namesUnread(next, namesTried)) signal->raise(due::media);
                    }
                    if (work & reads) {
                        read(session, kept, app, next, track);
                        readAt = SteadyClock::now();
                    }
                } catch (const winrt::hresult_error&) {
                    halt(track, SteadyClock::now());
                    next.playing = false;
                    luardex::log(L"The media session could not be read");
                }
                if (stop.stop_requested()) return;
                if (!session) next.lyrics.reset();
                else {
                    // Read again when the track or the folder is another one, and when a view was just opened.
                    const LyricsKey key{folder, next.artist, next.title};
                    if (loader_.want(key, (work & due::lyrics) != 0)) loader_.wait(lyricsPatience);
                    next.lyrics = loader_.of(key);
                }
                publish(next, track);
            }
            seekWhenDue(stop, heard, track);
            bool now;
            {
                const std::lock_guard lock(signal->mutex);
                const auto when = redrawDue();
                now = when && *when <= SteadyClock::now();
            }
            if (now) redraw();
        }
    }
    static void read(const Session& session, const Remembered& kept, std::wstring_view app, Playing& next,
        Timeline& track) {
        // A closing player may give none of these; calling into nothing would end the process.
        const auto information = session.GetPlaybackInfo();
        const auto time = session.GetTimelineProperties();
        const auto controls = information ? information.Controls() : nullptr;
        if (!controls || !time) { // Nothing is known of it, so nothing is left counting.
            track = {};
            next.playing = next.previous = next.toggle = next.next = next.seek = false;
            return;
        }
        Reported said;
        said.playing = information.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        if (const auto rate = information.PlaybackRate()) said.rate = rate.Value();
        next.playing = said.playing;
        next.previous = controls.IsPreviousEnabled();
        next.toggle = controls.IsPlayPauseToggleEnabled();
        next.next = controls.IsNextEnabled();
        next.seek = controls.IsPlaybackPositionEnabled();
        said.start = time.StartTime().count();
        said.end = time.EndTime().count();
        said.position = time.Position().count();
        said.minSeek = time.MinSeekTime().count();
        said.maxSeek = time.MaxSeekTime().count();
        said.updated = time.LastUpdatedTime().time_since_epoch().count();
        recall(track, kept, app, next.title, next.artist, said.playing);
        takeReport(track, said, SteadyClock::now(), winrt::clock::now().time_since_epoch().count());
    }
    // Asks the player; the change comes back as an event.
    static void send(const Session& session, const Press& press) {
        if (!session) return;
        try {
            if (!meantFor(press.source, session.SourceAppUserModelId())) return;
            const auto& id = press.id;
            if (id == L"previous") session.TrySkipPreviousAsync();
            else if (id == L"toggle") session.TryTogglePlayPauseAsync();
            else if (id == L"next") session.TrySkipNextAsync();
        } catch (const winrt::hresult_error&) {
            luardex::log(L"The player did not accept the command");
        }
    }
    void seekWhenDue(std::stop_token const& stop, const Session& session, Timeline& track) {
        long long position;
        Reported seen;
        {
            const std::lock_guard lock(signal_->mutex);
            if (!seek_ || SteadyClock::now() < seekAt_) return;
            position = *std::exchange(seek_, std::nullopt);
            seen = seekSeen_;
        }
        std::optional<long long> target;
        bool accepted = false;
        try {
            // As the player says it now: the report of another track may not have been read yet.
            if (const auto time = session ? session.GetTimelineProperties() : nullptr) {
                Reported now;
                now.start = time.StartTime().count();
                now.end = time.EndTime().count();
                now.minSeek = time.MinSeekTime().count();
                now.maxSeek = time.MaxSeekTime().count();
                target = seekTarget(seen, now, position);
                if (target) {
                    const auto asked = session.TryChangePlaybackPositionAsync(*target);
                    accepted = finished(asked, stop) && asked.GetResults();
                }
            }
        } catch (const winrt::hresult_error&) {}
        if (stop.stop_requested()) return;
        if (accepted) sought(track, (*target - seen.start) / 10000, SteadyClock::now());
        else if (target) luardex::log(L"The player did not accept the position");
        {
            const std::lock_guard lock(signal_->mutex);
            if (accepted) latest_.timeline = track;
            if (!seek_) pending_.reset(); // Otherwise the slider has moved on.
        }
        redraw();
    }

    const std::shared_ptr<Signal> signal_ = std::make_shared<Signal>();
    // Under signal_->mutex from here on.
    bool widgetShown_ = false, panelOpen_ = false;
    Latest latest_;
    Shown widget_, panel_;
    SteadyClock::time_point asked_{};
    std::wstring folder_;
    std::vector<Press> commands_;
    std::optional<long long> seek_, pending_; // In milliseconds: still to be asked for, and to be shown.
    SteadyClock::time_point seekAt_{};
    Reported seekSeen_; // What the player said of the track when the seek was made.
    Aim widgetAim_, panelAim_, seekAim_; // What each view was last drawn with, and the seek was made on.
    // Used by the thread only.
    LyricsLoader loader_{[](const LyricsKey& key) { return readLyrics(key.folder, key.artist, key.title); },
        [signal = signal_] { signal->raise(due::read); }};
    std::jthread thread_; // Last, so that it ends before the rest goes.
};
}

int main() {
    Watcher watcher;
    bool currentLyricOnly = false;
    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"再生", L"media");
        return items;
    };
    plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) {
        watcher.folder(values.text(L"lyrics-folder"));
        currentLyricOnly = values.flag(L"current-lyric-only");
    }});
    plugin.panel = [&](std::wstring_view) { return watcher.view(Surface::panel, panelRoom); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        return watcher.view(Surface::widget, luardex::widgetSize().value_or(usualRoom), currentLyricOnly);
    };
    plugin.panelState = [&](std::wstring_view, bool open) { watcher.show(Surface::panel, open); };
    plugin.widgetState = [&](std::wstring_view, bool visible) { watcher.show(Surface::widget, visible); };
    plugin.input = [&](const luardex::Input& input) {
        const auto surface = input.widget.empty() ? Surface::panel : Surface::widget;
        if (input.id != L"seek") watcher.control(surface, input.id);
        else if (input.number) watcher.seek(surface, *input.number);
    };
    const int code = luardex::run(plugin);
    // The first call to the media session starts it and cannot be interrupted, and it can take longer than the
    // host waits for a plugin to end. There is nothing to save, so the process ends without waiting for it.
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
    return code;
}
