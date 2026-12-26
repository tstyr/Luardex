#pragma once
// Lyrics are read on threads of their own: a folder on a share that does not answer holds a read for tens of
// seconds, and the track, the buttons and seeking have to go on meanwhile. Only a few reads run at once, and the
// end of the process does not wait for them.
#include "lyrics_file.h"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

struct LyricsKey {
    std::wstring folder, artist, title;
    bool operator==(const LyricsKey&) const = default;
};

class LyricsLoader {
public:
    using Read = std::function<LyricsFile(const LyricsKey&)>;
    static constexpr int most = 2; // Reads that run at once.

    // done is called, on a reading thread, when what is wanted has been read.
    LyricsLoader(Read read, std::function<void()> done) : state_(std::make_shared<State>()) {
        state_->read = std::move(read);
        state_->done = std::move(done);
    }
    // Asks for the lyrics of a track, and returns at once. again: read anew what has been read before. True when
    // this call asked for a read, so that it is waited for once and not on every later call.
    bool want(const LyricsKey& key, bool again) {
        if (lrc::trimmed(key.folder).empty()) return false;
        const std::lock_guard lock(state_->mutex);
        State& state = *state_;
        const bool same = state.asked && state.wanted == key, pending = state.answered != state.asked;
        if (same && pending && state.running) return false;
        if (same && !pending && !again) return false;
        state.wanted = key;
        ++state.asked;
        // With no thread free, one that runs takes this up when it is done with what it has.
        if (state.running < most) {
            ++state.running;
            try {
                std::thread(load, state_).detach();
            } catch (const std::system_error&) {
                --state.running; // The next call tries again.
            }
        }
        return true;
    }
    // Waits this long for the read that was last asked for.
    void wait(std::chrono::milliseconds patience) {
        std::unique_lock lock(state_->mutex);
        state_->ready.wait_for(lock, patience, [&] { return state_->answered == state_->asked; });
    }
    // What is known of this track's lyrics: that they are being read, until they have been.
    std::shared_ptr<const LyricsFile> of(const LyricsKey& key) const {
        if (lrc::trimmed(key.folder).empty()) return none_;
        const std::lock_guard lock(state_->mutex);
        return state_->file && state_->read_of == key ? state_->file : loading_;
    }

private:
    // Shared with the threads, which may still be reading when this is gone.
    struct State {
        std::mutex mutex;
        std::condition_variable ready;
        Read read;
        std::function<void()> done;
        LyricsKey wanted, read_of;
        std::shared_ptr<const LyricsFile> file;
        unsigned long long asked = 0, taken = 0, answered = 0;
        int running = 0;
    };
    static void load(std::shared_ptr<State> state) {
        std::unique_lock lock(state->mutex);
        while (state->taken != state->asked) {
            state->taken = state->asked;
            const LyricsKey key = state->wanted;
            lock.unlock();
            std::shared_ptr<const LyricsFile> file;
            try {
                file = std::make_shared<const LyricsFile>(state->read(key));
            } catch (...) {
                file = std::make_shared<const LyricsFile>(LyricsFile{LyricsState::unreadable, {}});
            }
            lock.lock();
            if (key != state->wanted) continue; // Another track or folder by now.
            state->taken = state->answered = state->asked;
            // What says the same is kept, so that nothing is drawn again for it.
            const bool same = state->file && state->read_of == key && state->file->state == file->state &&
                state->file->lyrics.synced == file->lyrics.synced && state->file->lyrics.lines == file->lyrics.lines;
            if (!same) {
                state->read_of = key;
                state->file = std::move(file);
            }
            state->ready.notify_all();
            lock.unlock();
            state->done();
            lock.lock();
        }
        --state->running;
    }

    const std::shared_ptr<State> state_;
    const std::shared_ptr<const LyricsFile> none_ = std::make_shared<const LyricsFile>(),
        loading_ = std::make_shared<const LyricsFile>(LyricsFile{LyricsState::loading, {}});
};
