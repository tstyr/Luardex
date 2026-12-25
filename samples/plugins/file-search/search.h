#pragma once
// Which of the two searches answers, what is said about it, and the thread that searches so that the plugin can
// go on reading what the host sends. The searches themselves are handed in.
#include "query.h"
#include "results.h"
#include <objbase.h>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

enum class EverythingState { used, notRunning, notResponding, denied, tooOld, loading, refused, noReply, badReply,
    cancelled };
enum class IndexState { used, stopped, failed, cancelled, notAsked };

struct EverythingAnswer {
    EverythingState state = EverythingState::notRunning;
    std::vector<Found> items;
};
struct IndexAnswer {
    IndexState state = IndexState::failed;
    std::vector<Found> items;
};
struct Answer {
    EverythingState everything = EverythingState::notRunning;
    IndexState index = IndexState::notAsked;
    std::vector<Found> items;
    bool fromEverything() const { return everything == EverythingState::used; }
    bool fromIndex() const { return index == IndexState::used; }
    bool cancelled() const { return everything == EverythingState::cancelled || index == IndexState::cancelled; }
};

// Everything when it can answer, and Windows Search otherwise. A search that was given up, which cancel says, is not
// passed on, also when Everything failed for another reason.
inline Answer choose(EverythingAnswer first, HANDLE cancel, const std::function<IndexAnswer()>& index) {
    Answer answer;
    answer.everything = first.state;
    if (first.state == EverythingState::used) answer.items = std::move(first.items);
    else if (first.state != EverythingState::cancelled) {
        auto second = WaitForSingleObject(cancel, 0) == WAIT_OBJECT_0 ? IndexAnswer{IndexState::cancelled, {}} : index();
        answer.index = second.state;
        if (second.state == IndexState::used) answer.items = std::move(second.items);
    }
    arrange(answer.items);
    return answer;
}

// Why Everything was not used. Empty when there is nothing to say.
inline std::wstring everythingReason(EverythingState state) {
    switch (state) {
    case EverythingState::notResponding: return L"Everything が応答しません";
    case EverythingState::denied: return L"Everything に届きません（管理者として動いている可能性があります）";
    case EverythingState::tooOld: return L"この版の Everything には対応していません（1.4.1 以降が必要です）";
    case EverythingState::loading: return L"Everything はデータベースを読み込み中です";
    case EverythingState::refused: return L"Everything が問い合わせを受け付けませんでした";
    case EverythingState::noReply: return L"Everything から結果が届きません";
    case EverythingState::badReply: return L"Everything の応答を確認できませんでした";
    default: return {};
    }
}
inline std::wstring indexReason(IndexState state) {
    if (state == IndexState::stopped) return L"Windows の検索サービス（Windows Search）が動いていません";
    if (state == IndexState::failed) return L"Windows Search に問い合わせられませんでした";
    return {};
}
// Which way the list was found, for the screen.
inline std::wstring sourceText(const Answer& answer) {
    if (answer.fromEverything()) return L"Everything で検索";
    if (answer.fromIndex()) return L"Windows Search で検索（索引のある場所だけ）";
    return L"いまは検索できません";
}
// What can be done when neither answers. Nothing to install is urged.
inline std::wstring unavailableAdvice() {
    return L"Windows Search のサービスを開始するか、Everything を使っている場合は起動してから、Enter を押してください";
}

// Searches on its own thread. Only the newest question is answered: a newer one gives up the search under way,
// and what arrives for an older question is dropped. It sleeps with no timer while there is nothing to ask.
// The words and the results are held only here, in memory.
class Searcher {
public:
    struct Shown {
        unsigned generation = 0; // Of the answer; the ids of its rows carry it.
        bool searching = false, answered = false, impossible = false;
        Answer answer;
        bool behind = false; // The search of an older question has not returned, so this one has not begun.
        bool unstarted = false; // No thread could be made to search on, so nothing is under way.
    };
    // The search is asked to give up through cancel, an event that is set when its answer is no longer wanted.
    using Search = std::function<Answer(const std::vector<std::wstring>& words, HANDLE cancel)>;
    // Makes the thread that searches; it throws when there is none to be had.
    using Start = std::function<std::thread(std::function<void()>)>;
    // How long the end waits for the search thread. The host gives a plugin 500 ms to end.
    static constexpr std::chrono::milliseconds patience{100};

    // changed is called on the search thread when there is something to draw. Neither function may use what
    // belongs to the owner of the Searcher: a search that does not return outlives it.
    Searcher(Search search, std::function<void()> changed,
        Start start = [](std::function<void()> body) { return std::thread(std::move(body)); })
        : state_(std::make_shared<State>(std::move(search), std::move(changed))), start_(std::move(start)) {}
    // Some calls cannot be given up, such as the index while it runs a query or a message to a window that
    // hangs. Such a search is not waited for: its thread keeps what it uses, and the end of the process takes it.
    ~Searcher() {
        try {
            const bool ended = stop();
            if (!thread_.joinable()) return;
            if (ended) thread_.join();
            else thread_.detach();
        } catch (...) { // The process is ending; there is nobody to tell.
        }
    }
    Searcher(const Searcher&) = delete;
    Searcher& operator=(const Searcher&) = delete;

    // again: also when it is the question that was asked last, as for Enter, unless its answer is still awaited:
    // giving that search up to begin the same one anew would only delay it. No wait of its own for more typing:
    // the host already sends what is typed only once it stops for 250 ms. Returns at once.
    void ask(std::wstring_view typed, bool again = false) {
        auto query = readQuery(typed);
        State& state = *state_;
        {
            const std::lock_guard lock(state.mutex);
            if (query == state.query && (!again || state.shown.searching)) return;
            state.query = query;
            ++state.asked;
            SetEvent(state.cancel);
            state.pending.reset();
            if (query.words.empty()) {
                state.shown = Shown{state.asked, false, false, query.impossible, {}};
                return;
            }
            state.shown.searching = true;
            state.shown.impossible = false;
            state.shown.unstarted = false;
            state.pending = std::move(query.words);
            if (!thread_.joinable()) {
                try {
                    thread_ = start_([shared = state_] { run(shared); });
                } catch (...) { // Left waiting, the screen would say for ever that it searches.
                    state.pending.reset();
                    state.shown = Shown{state.asked, false, false, false, {}, false, true};
                    return; // Enter asks again.
                }
            }
        }
        state.wake.notify_all();
    }
    Shown shown() const {
        const std::lock_guard lock(state_->mutex);
        Shown result = state_->shown;
        result.behind = result.searching && state_->busy && state_->busy != state_->asked;
        return result;
    }
    // The path of a row of the list as it is now. Nothing for any other id, such as one of an older list.
    std::optional<std::wstring> pick(std::wstring_view id) const {
        const std::lock_guard lock(state_->mutex);
        const Shown& shown = state_->shown;
        const auto index = rowIndex(id, shown.generation, shown.answer.items.size());
        if (!index) return std::nullopt;
        return fullPath(shown.answer.items[*index]);
    }

private:
    // Asks the thread to end. True when it has, within patience.
    bool stop() {
        std::unique_lock lock(state_->mutex);
        state_->ending = true;
        SetEvent(state_->cancel);
        state_->wake.notify_all();
        return thread_.joinable() && state_->wake.wait_for(lock, patience, [this] { return state_->ended; });
    }
    // What the thread uses. It is shared so that the thread may outlive the Searcher.
    struct State {
        State(Search search, std::function<void()> changed) : search(std::move(search)), changed(std::move(changed)),
            cancel(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
        ~State() { CloseHandle(cancel); }
        State(const State&) = delete;
        State& operator=(const State&) = delete;

        const Search search;
        const std::function<void()> changed;
        const HANDLE cancel;
        std::mutex mutex;
        std::condition_variable wake;
        Query query;
        std::optional<std::vector<std::wstring>> pending;
        unsigned asked = 0, busy = 0; // The newest question, and the one being searched for (0: none).
        Shown shown;
        bool ending = false, ended = false;
    };
    static void run(std::shared_ptr<State> state) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // For what the search asks.
        serve(*state);
        if (SUCCEEDED(com)) CoUninitialize();
        {
            const std::lock_guard lock(state->mutex);
            state->ended = true;
        }
        state->wake.notify_all();
    }
    static void serve(State& state) {
        std::unique_lock lock(state.mutex);
        for (;;) {
            state.wake.wait(lock, [&] { return state.ending || state.pending.has_value(); });
            if (state.ending) return;
            const auto words = std::move(*state.pending);
            state.pending.reset();
            const unsigned generation = state.busy = state.asked;
            ResetEvent(state.cancel); // Under the lock, so that a question asked from now on sets it again.
            lock.unlock();
            Answer answer;
            try {
                answer = state.search(words, state.cancel);
            } catch (...) { // Nothing about the words is written anywhere.
                answer.everything = EverythingState::notRunning;
                answer.index = IndexState::failed;
            }
            lock.lock();
            state.busy = 0;
            if (state.ending) return;
            if (generation == state.asked) state.shown = Shown{generation, false, true, false, std::move(answer)};
            else if (!state.pending) continue; // The newer question needed no search and is on screen already.
            // Also for a late answer: the screen may say that the next search waits for it.
            lock.unlock();
            try {
                state.changed();
            } catch (...) { // The host has gone; there is nothing left to draw on.
            }
            lock.lock();
        }
    }
    const std::shared_ptr<State> state_;
    const Start start_;
    std::thread thread_;
};

// What to say while the newest question has no answer yet. Empty when it has one.
inline std::wstring progressText(const Searcher::Shown& shown) {
    if (!shown.searching) return {};
    return shown.behind ? L"前の検索の終わりを待っています" : L"検索中";
}
