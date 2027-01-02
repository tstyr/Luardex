#include "services/services_state.h"
#include "core/storage.h"
#include <utility>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>

namespace dx {
using namespace winrt;
using namespace winrt::Windows::Media::Control;

namespace {
using S = Services::State;
void readPlayback(S& state) {
    auto& media = state.values.media;
    const auto now = ticks();
    const auto previousPosition = media.positionNow(now);
    const bool wasPlaying = media.playing;
    const auto oldRate = media.rate;
    media.playing = media.toggle = media.next = media.previous = media.seek = false;
    media.rate = 1.0;
    try {
        if (const auto info = state.session.GetPlaybackInfo()) {
            media.playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            if (const auto rate = info.PlaybackRate(); rate && std::isfinite(rate.Value()) && rate.Value() > 0)
                media.rate = rate.Value();
            if (const auto controls = info.Controls()) {
                media.toggle = controls.IsPlayPauseToggleEnabled() || controls.IsPlayEnabled() || controls.IsPauseEnabled();
                media.next = controls.IsNextEnabled();
                media.previous = controls.IsPreviousEnabled();
                media.seek = controls.IsPlaybackPositionEnabled();
            }
        }
    } catch (...) {}

    try {
        if (const auto time = state.session.GetTimelineProperties()) {
            const auto start = time.StartTime().count();
            const auto end = std::max(start, time.EndTime().count());
            const auto reported = std::clamp(time.Position().count(), start, end) - start;
            const auto updated = time.LastUpdatedTime().time_since_epoch().count();
            const bool newSample = !media.positionAt || state.reportedPosition != reported ||
                state.timelineUpdated != updated || media.start != start || media.length != end - start;
            media.start = start;
            media.length = end - start;
            state.reportedPosition = reported;
            state.timelineUpdated = updated;
            const auto minSeek = time.MinSeekTime().count();
            const auto maxSeek = time.MaxSeekTime().count();
            // Some players omit both bounds while advertising position control.
            media.minSeek = std::clamp(minSeek || maxSeek ? minSeek : start, start, end) - start;
            media.maxSeek = std::clamp(minSeek || maxSeek ? maxSeek : end, start, end) - start;
            if (newSample) {
                const auto utcNow = winrt::clock::now().time_since_epoch().count();
                const auto elapsed = media.playing && updated > 0 && utcNow > updated ? (utcNow - updated) * media.rate : 0.0;
                media.position = elapsed >= media.length - reported ? media.length : reported + static_cast<long long>(elapsed);
                media.positionAt = now;
            } else if (wasPlaying != media.playing || oldRate != media.rate) {
                media.position = previousPosition;
                media.positionAt = now;
            }
            return;
        }
    } catch (...) {}
    media.start = media.length = media.position = media.minSeek = media.maxSeek = 0;
    media.positionAt = 0;
}
void refreshPlayback(const std::shared_ptr<S>& state, const GlobalSystemMediaTransportControlsSession& session) {
    std::lock_guard guard(state->lock);
    if (!state->owner || state->session != session) return;
    readPlayback(*state);
    state->changed(1);
}
fire_and_forget readMediaDetails(std::shared_ptr<S> state, GlobalSystemMediaTransportControlsSession session,
                                std::optional<unsigned long long> initialItem = std::nullopt) {
    unsigned long long generation{};
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || state->session != session) co_return;
        auto& media = state->values.media;
        if (initialItem && *initialItem != media.item) co_return;
        if (!initialItem) {
            media.item = ++state->mediaGeneration;
            media.pendingPosition.reset();
            media.positionAt = 0;
            readPlayback(*state);
            state->changed(1);
        }
        generation = media.item;
    }
    NowPlaying result;
    try {
        if (const auto properties = co_await session.TryGetMediaPropertiesAsync()) {
            result.title = properties.Title(); result.artist = properties.Artist(); result.album = properties.AlbumTitle();
            auto thumbnail = properties.Thumbnail();
            if (thumbnail) {
                try {
                    auto image = co_await thumbnail.OpenReadAsync();
                    if (image.Size() <= 4 * 1024 * 1024) {
                        winrt::Windows::Storage::Streams::DataReader reader(image);
                        const auto loaded = co_await reader.LoadAsync(static_cast<uint32_t>(image.Size()));
                        result.artwork.resize(loaded);
                        reader.ReadBytes(result.artwork);
                    }
                } catch (...) {}
            }
        }
    } catch (...) {}
    std::lock_guard guard(state->lock);
    if (generation == state->mediaGeneration && state->owner) {
        auto& media = state->values.media;
        media.title = std::move(result.title);
        media.artist = std::move(result.artist);
        media.album = std::move(result.album);
        media.artwork = std::move(result.artwork);
        state->changed(1);
    }
}
}

void service_detail::unbind(S& state) {
    if (!state.session) return;
    try {
        state.session.MediaPropertiesChanged(state.media);
        state.session.PlaybackInfoChanged(state.playback);
        state.session.TimelinePropertiesChanged(state.timeline);
    } catch (...) {}
    state.session = nullptr;
}

namespace {
void refreshSession(const std::shared_ptr<S>& state) {
    GlobalSystemMediaTransportControlsSession session{nullptr};
    unsigned long long item{};
    try {
        std::lock_guard guard(state->lock);
        if (!state->manager || !state->owner) return;
        state->values.mediaSources.clear();
        for(auto candidate:state->manager.GetSessions()){
            const std::wstring app(candidate.SourceAppUserModelId());
            if(std::find(state->values.mediaSources.begin(),state->values.mediaSources.end(),app)==state->values.mediaSources.end())
                state->values.mediaSources.push_back(app);
            if(!state->selectedMedia.empty()&&app==state->selectedMedia)session=candidate;
        }
        if (!session) session = state->manager.GetCurrentSession();
        if (session == state->session) {
            state->changed(1);
            return;
        }
        service_detail::unbind(*state);
        state->session = session;
        state->values.media = {};
        state->values.media.item = item = ++state->mediaGeneration;
        if (session) {
            state->values.media.app = session.SourceAppUserModelId();
            readPlayback(*state);
        }
        state->changed(1);
        if (session) {
            std::weak_ptr<S> weak = state;
            state->media = session.MediaPropertiesChanged([weak](const auto& sender, const auto&) {
                if (auto active = weak.lock()) readMediaDetails(active, sender);
            });
            auto refresh = [weak](const auto& sender, const auto&) {
                if (auto active = weak.lock()) refreshPlayback(active, sender);
            };
            state->playback = session.PlaybackInfoChanged(refresh);
            state->timeline = session.TimelinePropertiesChanged(refresh);
        }
    } catch (...) {}
    if (session) readMediaDetails(state, session, item);
}
}

// refreshSession() and readPlayback() ask other processes while they hold the lock. On the UI thread such a call lets
// other messages in, and one of them may want the same lock. So everything here that leads to them runs on a worker.
fire_and_forget service_detail::initMedia(std::shared_ptr<S> state) {
    co_await resume_background();
    try {
        auto manager = co_await GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
        {
            std::lock_guard guard(state->lock);
            if (!state->owner) co_return;
            state->manager = manager;
            std::weak_ptr<S> weak = state;
            state->current = manager.CurrentSessionChanged([weak](auto&&, auto&&) {
                if (auto active = weak.lock()) refreshSession(active);
            });
            state->sessions = manager.SessionsChanged([weak](auto&&, auto&&) {
                if(auto active=weak.lock())refreshSession(active);
            });
            state->values.mediaReady = true;
        }
        log(L"GSMTC session manager available");
        refreshSession(state);
    } catch (const hresult_error& e) { log(L"GSMTC unavailable " + errorHex(e.code())); }
}

namespace {
fire_and_forget transportAction(std::shared_ptr<S> state, int command) {
    GlobalSystemMediaTransportControlsSession session = nullptr;
    {
        std::lock_guard guard(state->lock);
        session = state->session;
    }
    if (!session) co_return;
    bool success = false;
    try {
        if (command == 1) {
            auto info = session.GetPlaybackInfo();
            if (info.Controls().IsPlayPauseToggleEnabled()) success = co_await session.TryTogglePlayPauseAsync();
            else if (info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing)
                success = co_await session.TryPauseAsync();
            else success = co_await session.TryPlayAsync();
        }
        if (command == 2) success = co_await session.TrySkipPreviousAsync();
        if (command == 3) success = co_await session.TrySkipNextAsync();
    } catch (...) {}
    if (!success) log(L"GSMTC command failed");
}
fire_and_forget selectSession(std::shared_ptr<S> state) {
    co_await resume_background();
    refreshSession(state);
}
fire_and_forget sendSeeks(std::shared_ptr<S> state) {
    co_await resume_background();
    for (;;) {
        GlobalSystemMediaTransportControlsSession session{nullptr};
        SeekRequest request{};
        long long target{};
        {
            std::lock_guard guard(state->lock);
            if (!state->owner || !state->queuedSeek) {
                state->seeking = false;
                co_return;
            }
            request = *std::exchange(state->queuedSeek, std::nullopt);
            const auto& media = state->values.media;
            if (media.item == request.item && media.canSeek()) {
                session = state->session;
                target = media.start + std::clamp(request.position, media.minSeek, media.maxSeek);
            }
        }
        bool success = false;
        if (session) {
            try { success = co_await session.TryChangePlaybackPositionAsync(target); } catch (...) {}
            if (!success) log(L"GSMTC seek failed");
        }
        std::lock_guard guard(state->lock);
        auto& media = state->values.media;
        if (state->owner && media.item == request.item) {
            if (session) readPlayback(*state);
            // The player publishes its new timeline later. Until then, show the position that was accepted.
            if (success) {
                media.position = target - media.start;
                media.positionAt = ticks();
            }
            if (!state->queuedSeek) media.pendingPosition.reset();
            state->changed(1);
        }
    }
}
}

void Services::selectMedia(const std::wstring& source) {
    {std::lock_guard lock(state_->lock);state_->selectedMedia=source;}
    selectSession(state_);
}
void Services::transport(int command) { transportAction(state_, command); }
void Services::seekMedia(unsigned long long item, long long position) {
    {
        std::lock_guard guard(state_->lock);
        auto& media = state_->values.media;
        if (!state_->owner || !state_->session || media.item != item || !media.canSeek()) return;
        position = std::clamp(position, media.minSeek, media.maxSeek);
        state_->queuedSeek = SeekRequest{item, position};
        media.pendingPosition = position;
        state_->changed(1);
        if (std::exchange(state_->seeking, true)) return;
    }
    sendSeeks(state_);
}
}
