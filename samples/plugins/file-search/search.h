#pragma once
// Which of the two searches answers, what is said about it, and the thread that searches so that the plugin can
// go on reading what the host sends. The searches themselves are handed in.
#include "query.h"
#include "results.h"
#include <objbase.h>
#include <condition_variable>
#include <functional>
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

// Everything when it can answer, and Windows Search otherwise. A search that was given up is not passed on.
inline Answer choose(EverythingAnswer first, const std::function<IndexAnswer()>& index) {
    Answer answer;
    answer.everything = first.state;
    if (first.state == EverythingState::used) answer.items = std::move(first.items);
    else if (first.state != EverythingState::cancelled) {
        auto second = index();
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

// Searches on its own thread. Only the newest question is answered: asking again gives up the search under way,
// and what arrives for an older question is dropped. It sleeps with no timer while there is nothing to ask.
// The words and the results are held only here, in memory.
class Searcher {
public:
    struct Shown {
        unsigned generation = 0; // Of the answer; the ids of its rows carry it.
        bool searching = false, answered = false, impossible = false;
        Answer answer;
    };
    // The search is asked to give up through cancel, an event that is set when its answer is no longer wanted.
    using Search = std::function<Answer(const std::vector<std::wstring>& words, HANDLE cancel)>;

    // changed is called on the search thread when there is an answer to draw.
    Searcher(Search search, std::function<void()> changed) : search_(std::move(search)), changed_(std::move(changed)),
        cancel_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~Searcher() {
        {
            const std::lock_guard lock(mutex_);
            thread_.request_stop();
            SetEvent(cancel_);
        }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
        CloseHandle(cancel_);
    }
    Searcher(const Searcher&) = delete;
    Searcher& operator=(const Searcher&) = delete;

    // again: also when it is the question that was asked last, as for Enter. No wait of its own for more typing:
    // the host already sends what is typed only once it stops for 250 ms. Returns at once.
    void ask(std::wstring_view typed, bool again = false) {
        auto query = readQuery(typed);
        {
            const std::lock_guard lock(mutex_);
            if (!again && query == query_) return;
            query_ = query;
            ++asked_;
            SetEvent(cancel_);
            pending_.reset();
            if (query.words.empty()) {
                shown_ = Shown{asked_, false, false, query.impossible, {}};
                return;
            }
            shown_.searching = true;
            shown_.impossible = false;
            pending_ = std::move(query.words);
            if (!thread_.joinable()) thread_ = std::jthread([this](std::stop_token stop) { run(stop); });
        }
        wake_.notify_all();
    }
    Shown shown() const {
        const std::lock_guard lock(mutex_);
        return shown_;
    }
    // The path of a row of the list as it is now. Nothing for any other id, such as one of an older list.
    std::optional<std::wstring> pick(std::wstring_view id) const {
        const std::lock_guard lock(mutex_);
        const auto index = rowIndex(id, shown_.generation, shown_.answer.items.size());
        if (!index) return std::nullopt;
        return fullPath(shown_.answer.items[*index]);
    }

private:
    void run(std::stop_token stop) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // For what the search asks.
        serve(stop);
        if (SUCCEEDED(com)) CoUninitialize();
    }
    void serve(std::stop_token stop) {
        std::unique_lock lock(mutex_);
        while (wake_.wait(lock, stop, [this] { return pending_.has_value(); }) && !stop.stop_requested()) {
            const auto words = std::move(*pending_);
            pending_.reset();
            const unsigned generation = asked_;
            ResetEvent(cancel_); // Under the lock, so that a question asked from now on sets it again.
            lock.unlock();
            Answer answer;
            try {
                answer = search_(words, cancel_);
            } catch (...) { // Nothing about the words is written anywhere.
                answer.everything = EverythingState::notRunning;
                answer.index = IndexState::failed;
            }
            lock.lock();
            if (generation != asked_ || stop.stop_requested()) continue; // Too late: a newer question is waiting.
            shown_ = Shown{generation, false, true, false, std::move(answer)};
            lock.unlock();
            try {
                changed_();
            } catch (...) { // The host has gone; there is nothing left to draw on.
            }
            lock.lock();
        }
    }
    const Search search_;
    const std::function<void()> changed_;
    const HANDLE cancel_;
    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    Query query_;
    std::optional<std::vector<std::wstring>> pending_;
    unsigned asked_ = 0;
    Shown shown_;
    std::jthread thread_; // Last, so that it ends before the rest goes.
};
