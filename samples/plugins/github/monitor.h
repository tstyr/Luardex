#pragma once
// The state of the one repository: when it may be asked about again, and what was last heard. Each round is 4
// requests, at most one in 15 minutes for a repository. The times, the ETags and the figures are kept in a file, so
// that a restart of the plugin does not ask sooner. What asks GitHub and what tells the time are handed in, so that
// it can be tried without either. Neither the name of the repository nor an answer is logged.
#include "fetch.h"
#include <functional>
#include <map>
#include <mutex>

namespace gh {
inline constexpr long long interval = 15 * 60; // Seconds between two rounds about one repository.
inline constexpr long long spacing = 60;       // Between a round and one about another repository.
inline constexpr size_t remembered = 8;        // Repositories whose last round is remembered.

enum class Problem { none, offline, limited, notFound, moved, unreadable, refused };

struct Shown {
    bool configured = false, invalid = false; // invalid: something is set that is not "owner/name".
    std::wstring repo;
    bool busy = false;
    Problem problem = Problem::none;
    int status = 0;       // With refused.
    long long fetched = 0, next = 0; // Of the last complete round, and of the next one where it has to be waited for.
    bool limitedNow = false;         // The next one waits for a limit of GitHub.
    std::optional<long long> stars, issues, pulls;
    std::optional<Release> release; // With an empty tag: there is none.
    Ci ci = Ci::unknown;
};

class Monitor {
public:
    using Get = std::function<Reply(const std::wstring& path, const std::wstring& etag)>;
    using Now = std::function<long long()>; // Seconds since 1970.

    Monitor(std::filesystem::path folder, Get get, Now now, std::function<void()> changed)
        : file_(std::move(folder), L"github"), get_(std::move(get)), now_(std::move(now)), changed_(std::move(changed)) {}

    // As File::keepIn.
    void keepIn(std::filesystem::path folder) {
        const std::lock_guard lock(mutex_);
        file_.keepIn(std::move(folder));
    }

    // The setting of the plugin. True when it names another repository than before.
    bool choose(std::wstring_view setting) {
        const std::lock_guard lock(mutex_);
        load();
        const auto parsed = parseRepo(setting);
        const bool invalid = !parsed && setting.find_first_not_of(L' ') != std::wstring_view::npos;
        const auto name = parsed ? parsed->full() : std::wstring{};
        if (name == (chosen_ ? repo_.full() : std::wstring{}) && invalid == invalid_) return false;
        invalid_ = invalid;
        chosen_ = parsed.has_value();
        repo_ = parsed.value_or(Repo{});
        ++generation_;
        problem_ = Problem::none;
        // The figures of another repository are not shown under this name.
        if (chosen_ && name != figuresOf_) {
            figures_ = {};
            openIssues_.reset();
            etags_ = {};
            figuresOf_ = name;
        }
        return true;
    }

    // How long until a round is due; zero when it is. Nothing when there is nothing to ask about.
    std::optional<std::chrono::seconds> wait() {
        const std::lock_guard lock(mutex_);
        if (!chosen_) return std::nullopt;
        const auto now = now_();
        return std::chrono::seconds(due(now) - now);
    }

    // One round, if it is due. It takes as long as the requests do, without holding anything up: the callbacks of
    // the plugin only wait for the lock, which is not held while asking.
    void refresh() {
        Repo repo;
        unsigned long long generation = 0;
        std::array<std::wstring, 4> etags;
        {
            const std::lock_guard lock(mutex_);
            const auto now = now_();
            if (!chosen_ || busy_ || due(now) > now) return;
            repo = repo_;
            generation = generation_;
            etags = etags_;
            busy_ = true;
            remember(repo.full(), now);
            save(); // Before asking: an end on the way does not make the next one sooner.
        }
        changed_();
        Problem problem = Problem::none;
        int status = 0;
        for (const Part part : parts) {
            const auto index = static_cast<size_t>(part);
            Reply reply;
            try {
                reply = get_(pathOf(repo, part), etags[index]);
            } catch (...) { // Nothing about the request is written anywhere.
                reply = {};
            }
            const std::lock_guard lock(mutex_);
            const bool limited = limit(reply);
            if (generation != generation_) break; // Another repository was chosen meanwhile.
            const bool more = take(part, reply, problem, status);
            if (!more) break;
            if (limited) { // None is left of the hour.
                if (part != parts.back()) problem = Problem::limited;
                break;
            }
        }
        {
            const std::lock_guard lock(mutex_);
            busy_ = false;
            if (generation == generation_) {
                problem_ = problem;
                status_ = status;
                if (problem == Problem::none) figures_.fetched = now_();
            }
            save();
        }
        changed_();
    }

    Shown shown() {
        const std::lock_guard lock(mutex_);
        Shown result = figures_;
        result.configured = chosen_;
        result.invalid = invalid_;
        result.repo = chosen_ ? repo_.full() : std::wstring{};
        result.busy = busy_;
        result.problem = chosen_ ? problem_ : Problem::none;
        result.status = status_;
        const auto now = now_();
        if (chosen_) {
            const auto next = due(now);
            result.next = next > now ? next : 0;
        }
        result.limitedNow = notBefore_ > now;
        if (!result.limitedNow && result.problem == Problem::limited) result.problem = Problem::none;
        return result;
    }

private:
    // The time of the next round for the repository chosen. A clock that was set back does not hold it off for longer
    // than a round would have.
    long long due(long long now) {
        notBefore_ = std::min(notBefore_, now + longestLimit);
        long long latest = 0;
        for (auto& [name, at] : recent_) {
            at = std::min(at, now);
            latest = std::max(latest, at);
        }
        const auto own = recent_.find(repo_.full());
        const long long next = own != recent_.end() ? own->second + interval : latest ? latest + spacing : now;
        return std::max({now, notBefore_, next});
    }
    void remember(const std::wstring& name, long long now) {
        recent_[name] = now;
        while (recent_.size() > remembered) {
            auto oldest = recent_.begin();
            for (auto at = recent_.begin(); at != recent_.end(); ++at)
                if (at->second < oldest->second) oldest = at;
            recent_.erase(oldest);
        }
    }
    bool limit(const Reply& reply) {
        const auto until = limitedUntil(reply, now_());
        notBefore_ = std::max(notBefore_, until);
        return until != 0;
    }
    // False when the rest of the round is not to be asked.
    bool take(Part part, const Reply& reply, Problem& problem, int& status) {
        const auto index = static_cast<size_t>(part);
        const auto outcome = outcomeOf(reply);
        const auto failed = [&](Problem why) {
            problem = why;
            return false;
        };
        if (!reply.reached) return failed(Problem::offline);
        if (outcome == Outcome::limited) return failed(Problem::limited);
        if (outcome == Outcome::moved) return failed(Problem::moved);
        if (outcome == Outcome::missing) {
            etags_[index].clear();
            if (part == Part::release) {
                figures_.release = Release{};
                return true;
            }
            if (part == Part::checks) {
                figures_.ci = Ci::noBranch;
                return true;
            }
            figures_ = {};
            openIssues_.reset();
            etags_ = {};
            return failed(Problem::notFound);
        }
        if (outcome == Outcome::failed || (outcome == Outcome::unchanged && etags_[index].empty())) {
            status = reply.status;
            return failed(Problem::refused);
        }
        if (outcome == Outcome::unchanged) return true;
        bool read = false;
        if (part == Part::info) {
            if (const auto info = readInfo(reply.body)) {
                figures_.stars = info->stars;
                openIssues_ = info->openIssues;
                read = true;
            }
        } else if (part == Part::pulls) {
            figures_.pulls = readPulls(reply.body, reply.link);
            read = figures_.pulls.has_value();
        } else if (part == Part::release) {
            if (auto release = readRelease(reply.body)) {
                figures_.release = std::move(*release);
                read = true;
            }
        } else if (const auto ci = readChecks(reply.body)) {
            figures_.ci = *ci;
            read = true;
        }
        figures_.issues = openIssues_ && figures_.pulls ? std::optional(std::max(0ll, *openIssues_ - *figures_.pulls))
            : std::nullopt;
        // The count of pull requests is in a header, which an ETag of the body may not stand for, so none is kept
        // for them. Without a token a request counts against the limit with or without one.
        etags_[index] = read && part != Part::pulls && reply.etag.size() <= 256 &&
            reply.etag.find_first_of(L"\r\n") == std::wstring::npos ? reply.etag : std::wstring{};
        if (!read) problem = Problem::unreadable;
        return true;
    }

    void load() {
        if (read_) return;
        const auto result = file_.load([this](const kept::JsonObject& content) { return restore(content); });
        read_ = result != kept::Load::unavailable;
    }
    bool restore(const kept::JsonObject& content) {
        if (content.GetNamedNumber(L"version") != 1) return false;
        const auto number = [](const kept::JsonObject& object, const wchar_t* key) {
            const double value = object.GetNamedNumber(key);
            if (!(value >= 0 && value <= 1e12)) throw winrt::hresult_invalid_argument();
            return static_cast<long long>(value);
        };
        std::map<std::wstring, long long> recent;
        const auto rounds = content.GetNamedArray(L"recent");
        if (rounds.Size() > remembered) return false;
        for (const auto& value : rounds) {
            const auto round = value.GetObject();
            const auto repo = parseRepo(round.GetNamedString(L"repo"));
            if (!repo) return false;
            recent[repo->full()] = number(round, L"at");
        }
        Shown figures;
        std::array<std::wstring, 4> etags;
        std::optional<long long> openIssues;
        const auto optional = [&](const wchar_t* key) {
            return content.HasKey(key) ? std::optional(number(content, key)) : std::nullopt;
        };
        figures.stars = optional(L"stars");
        figures.issues = optional(L"issues");
        figures.pulls = optional(L"pulls");
        openIssues = optional(L"openIssues");
        figures.fetched = number(content, L"fetched");
        if (content.HasKey(L"tag"))
            figures.release = Release{kept::line(content.GetNamedString(L"tag"), 64),
                kept::line(content.GetNamedString(L"released"), 10), content.GetNamedBoolean(L"early")};
        const auto ci = number(content, L"ci");
        if (ci > static_cast<long long>(Ci::tooMany)) return false;
        figures.ci = static_cast<Ci>(ci);
        const auto tags = content.GetNamedArray(L"etags");
        if (tags.Size() != etags.size()) return false;
        for (uint32_t at = 0; at < tags.Size(); ++at) {
            etags[at] = tags.GetStringAt(at);
            if (etags[at].size() > 256 || etags[at].find_first_of(L"\r\n") != std::wstring::npos) return false;
        }
        // Everything is read before anything is taken.
        const auto notBefore = number(content, L"notBefore");
        std::wstring figuresOf{content.GetNamedString(L"repo")};
        notBefore_ = notBefore;
        recent_ = std::move(recent);
        figuresOf_ = std::move(figuresOf);
        figures_ = std::move(figures);
        etags_ = std::move(etags);
        openIssues_ = openIssues;
        return true;
    }
    void save() {
        using winrt::Windows::Data::Json::JsonArray;
        using winrt::Windows::Data::Json::JsonValue;
        if (!read_) return;
        kept::JsonObject content;
        const auto number = [&](const wchar_t* key, long long value) {
            content.SetNamedValue(key, JsonValue::CreateNumberValue(static_cast<double>(value)));
        };
        const auto text = [&](const wchar_t* key, const std::wstring& value) {
            content.SetNamedValue(key, JsonValue::CreateStringValue(winrt::hstring(value)));
        };
        number(L"version", 1);
        number(L"notBefore", notBefore_);
        JsonArray rounds;
        for (const auto& [name, at] : recent_) {
            kept::JsonObject round;
            round.SetNamedValue(L"repo", JsonValue::CreateStringValue(winrt::hstring(name)));
            round.SetNamedValue(L"at", JsonValue::CreateNumberValue(static_cast<double>(at)));
            rounds.Append(round);
        }
        content.SetNamedValue(L"recent", rounds);
        text(L"repo", figuresOf_);
        if (figures_.stars) number(L"stars", *figures_.stars);
        if (figures_.issues) number(L"issues", *figures_.issues);
        if (figures_.pulls) number(L"pulls", *figures_.pulls);
        if (openIssues_) number(L"openIssues", *openIssues_);
        number(L"fetched", figures_.fetched);
        if (figures_.release) {
            text(L"tag", figures_.release->tag);
            text(L"released", figures_.release->date);
            content.SetNamedValue(L"early", JsonValue::CreateBooleanValue(figures_.release->early));
        }
        number(L"ci", static_cast<long long>(figures_.ci));
        JsonArray tags;
        for (const auto& etag : etags_) tags.Append(JsonValue::CreateStringValue(winrt::hstring(etag)));
        content.SetNamedValue(L"etags", tags);
        file_.save(content); // What it cannot keep is asked for again.
    }

    std::mutex mutex_;
    kept::File file_;
    const Get get_;
    const Now now_;
    const std::function<void()> changed_;
    Repo repo_;
    std::wstring figuresOf_; // The repository the figures are of.
    bool chosen_ = false, invalid_ = false, busy_ = false, read_ = false;
    unsigned long long generation_ = 0;
    long long notBefore_ = 0;
    std::map<std::wstring, long long> recent_;
    Shown figures_;
    std::array<std::wstring, 4> etags_;
    std::optional<long long> openIssues_;
    Problem problem_ = Problem::none;
    int status_ = 0;
};
}
