// What is playing, with previous, play/pause and next, as a desktop widget and as a panel under a top bar
// button. It reads the Windows media session itself, so it sees the title and artist of whatever plays. It
// listens only while one of the two is on screen.
#include "luardex_plugin.h"
#include "text.h"
#include "wait.h"
#include <windows.h>
#include <winrt/Windows.Media.Control.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
using namespace winrt::Windows::Media::Control;
using Manager = GlobalSystemMediaTransportControlsSessionManager;
using Session = GlobalSystemMediaTransportControlsSession;

struct Playing {
    bool waiting = true, unavailable = false, found = false, playing = false;
    bool previous = false, toggle = false, next = false;
    std::wstring title, artist;
    bool operator==(const Playing&) const = default;
};

// Shared with the event handlers, which can still be running after they have been removed.
struct Signal {
    std::mutex mutex;
    std::condition_variable_any wake;
    bool changed = true, visible = false;
    void raise() {
        {
            const std::lock_guard lock(mutex);
            changed = true;
        }
        wake.notify_all();
    }
};

class Watcher {
public:
    // Returns at once: the thread subscribes and unsubscribes on its own, so no request waits for that.
    void show(bool visible) {
        {
            const std::lock_guard lock(signal_->mutex);
            if (signal_->visible == visible) return;
            signal_->visible = visible;
            signal_->changed = true;
        }
        signal_->wake.notify_all();
        if (visible && !thread_.joinable())
            thread_ = std::jthread([this](std::stop_token stop) { watch(stop); });
    }
    Playing playing() {
        const std::lock_guard lock(mutex_);
        return playing_;
    }
    // Asks the player; the change comes back as an event.
    void control(std::wstring_view id) {
        Session session{nullptr};
        {
            const std::lock_guard lock(mutex_);
            session = session_;
        }
        if (!session) return;
        if (id == L"previous") session.TrySkipPreviousAsync();
        else if (id == L"toggle") session.TryTogglePlayPauseAsync();
        else if (id == L"next") session.TrySkipNextAsync();
    }

private:
    void publish(const Playing& next, const Session& session) {
        {
            const std::lock_guard lock(mutex_);
            session_ = session;
            if (next == playing_) return;
            playing_ = next;
        }
        luardex::invalidate();
    }
    void watch(std::stop_token stop) {
        winrt::init_apartment();
        try {
            while (await(stop, true)) {
                try {
                    listen(stop);
                } catch (const winrt::hresult_error&) {
                    Playing failed;
                    failed.waiting = false;
                    failed.unavailable = true;
                    publish(failed, nullptr);
                    await(stop, false); // Try again the next time it is shown.
                }
                const std::lock_guard lock(mutex_);
                playing_ = {};
                session_ = nullptr;
            }
        } catch (const std::runtime_error&) {
            // The host has gone.
        }
        winrt::uninit_apartment();
    }
    // Waits until the watcher is wanted, or no longer wanted. False when the plugin is ending.
    bool await(std::stop_token const& stop, bool visible) {
        std::unique_lock lock(signal_->mutex);
        const bool reached = signal_->wake.wait(lock, stop, [&] { return signal_->visible == visible; });
        signal_->changed = true;
        // wait() also reports a condition that already holds after a stop; that is the end all the same.
        return reached && !stop.stop_requested();
    }
    void listen(std::stop_token stop) {
        const auto request = Manager::RequestAsync();
        if (!finished(request, stop)) {
            if (stop.stop_requested()) return;
            winrt::throw_hresult(E_FAIL);
        }
        const auto manager = request.GetResults();
        const auto signal = signal_;
        const auto changed = manager.CurrentSessionChanged(winrt::auto_revoke, [signal](auto&&, auto&&) {
            signal->raise();
        });
        Session::MediaPropertiesChanged_revoker properties;
        Session::PlaybackInfoChanged_revoker playback;
        Session heard{nullptr};
        for (;;) {
            {
                std::unique_lock lock(signal->mutex);
                if (!signal->wake.wait(lock, stop, [&] { return signal->changed; })) return;
                signal->changed = false;
                if (!signal->visible) return;
            }
            const auto session = manager.GetCurrentSession();
            if (session != heard) {
                properties.revoke();
                playback.revoke();
                heard = session;
                if (session) {
                    properties = session.MediaPropertiesChanged(winrt::auto_revoke,
                        [signal](auto&&, auto&&) { signal->raise(); });
                    playback = session.PlaybackInfoChanged(winrt::auto_revoke,
                        [signal](auto&&, auto&&) { signal->raise(); });
                }
            }
            Playing next;
            next.waiting = false;
            if (session) {
                next.found = true;
                // A player can be closing while it is read; show what could be read.
                try {
                    const auto information = session.GetPlaybackInfo();
                    const auto controls = information.Controls();
                    next.playing = information.PlaybackStatus() ==
                        GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                    next.previous = controls.IsPreviousEnabled();
                    next.toggle = controls.IsPlayPauseToggleEnabled();
                    next.next = controls.IsNextEnabled();
                    const auto read = session.TryGetMediaPropertiesAsync();
                    if (finished(read, stop)) {
                        if (const auto media = read.GetResults()) {
                            next.title = shown(media.Title());
                            next.artist = shown(media.Artist());
                        }
                    }
                } catch (const winrt::hresult_error&) {
                    luardex::log(L"The media session could not be read");
                }
            }
            if (stop.stop_requested()) return;
            publish(next, session);
        }
    }
    const std::shared_ptr<Signal> signal_ = std::make_shared<Signal>();
    std::mutex mutex_;
    Playing playing_;
    Session session_{nullptr};
    std::jthread thread_; // Last, so that it ends before the rest goes.
};

luardex::View draw(const Playing& playing) {
    luardex::View view;
    if (playing.waiting) {
        view.label(L"読み込み中");
        return view;
    }
    if (playing.unavailable || !playing.found) {
        view.label(playing.unavailable ? L"この PC では再生の情報を読み取れません" : L"再生中のメディアはありません");
        return view;
    }
    view.text(playing.title.empty() ? L"（タイトルなし）" : playing.title, L"strong");
    if (!playing.artist.empty()) view.label(playing.artist);
    auto buttons = view.row();
    buttons.button(L"previous", L"前へ", L'\uE892', !playing.previous)
        .button(L"toggle", playing.playing ? L"一時停止" : L"再生", playing.playing ? L'\uE769' : L'\uE768',
            !playing.toggle)
        .button(L"next", L"次へ", L'\uE893', !playing.next);
    return view;
}
}

int main() {
    bool widget = false, panel = false;
    Watcher watcher;
    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"再生", L"media");
        return items;
    };
    plugin.panel = [&](std::wstring_view) { return draw(watcher.playing()); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) { return draw(watcher.playing()); };
    plugin.panelState = [&](std::wstring_view, bool open) {
        panel = open;
        watcher.show(panel || widget);
    };
    plugin.widgetState = [&](std::wstring_view, bool visible) {
        widget = visible;
        watcher.show(panel || widget);
    };
    plugin.input = [&](const luardex::Input& input) {
        try {
            watcher.control(input.id);
        } catch (const winrt::hresult_error&) {
            luardex::log(L"The player did not accept the command");
        }
    };
    const int code = luardex::run(plugin);
    // The first call to the media session starts it and cannot be interrupted, and it can take longer than the
    // host waits for a plugin to end. There is nothing to save, so the process ends without waiting for it.
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
    return code;
}
