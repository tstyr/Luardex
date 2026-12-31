// Portable checks for plugin restart policy (A08) and cross-session quarantine policy (P03).
// Runs without Windows headers, child processes, filesystem I/O, or waiting.
#include "plugins/plugin_quarantine.h"
#include "plugins/plugin_restart_policy.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace {
using namespace dx;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "plugin recovery portable: %s\n", what);
    std::exit(1);
}

void checkRestartPolicy() {
    using Reason = PluginRestartReason;
    constexpr uint64_t start = 5000;
    constexpr uint64_t window = pluginRestartWindowMs;

    static_assert(pluginRestartDelaysMs.size() == 3);
    static_assert(pluginRestartDelaysMs[0] == 2000u);
    static_assert(pluginRestartDelaysMs[1] == 10000u);
    static_assert(pluginRestartDelaysMs[2] == 60000u);
    static_assert(window == 10ull * 60 * 1000);

    // Every restartable reason gets 2000ms first.
    for (const auto why : {Reason::exited, Reason::timeout, Reason::protocol, Reason::rpc}) {
        PluginRestartPolicy policy;
        const auto decision = policy.stopped(why, true, start);
        require(decision.delayMs == 2000u && !decision.limited && !policy.limited(),
            "restartable reason should schedule first retry");
    }

    // Non-restartable and unknown reasons stay stopped and are not counted.
    for (const auto why : {Reason::none, Reason::manifest, Reason::unsupported, Reason::launch, Reason::capacity,
             static_cast<Reason>(1000)}) {
        PluginRestartPolicy policy;
        const auto decision = policy.stopped(why, true, start);
        require(!decision.delayMs && !decision.limited, "non-restartable reason should stay stopped");
        require(policy.stopped(Reason::exited, true, start).delayMs == 2000u,
            "non-restartable reason must not consume retry budget");
    }

    // Failed startup (ran == false) is never repeated and never counted.
    {
        PluginRestartPolicy policy;
        for (int i = 0; i < 5; ++i) {
            const auto decision = policy.stopped(Reason::exited, false, start + static_cast<uint64_t>(i));
            require(!decision.delayMs && !decision.limited, "ran=false must not retry");
        }
        require(policy.stopped(Reason::exited, true, start).delayMs == 2000u,
            "ran=false must not consume retry budget");
    }

    // 2s / 10s / 60s -> limited -> stays limited -> reset() clears.
    {
        PluginRestartPolicy policy;
        require(policy.stopped(Reason::exited, true, start).delayMs == 2000u, "first delay is 2s");
        require(policy.stopped(Reason::timeout, true, start + 3000).delayMs == 10000u, "second delay is 10s");
        require(policy.stopped(Reason::protocol, true, start + 20000).delayMs == 60000u, "third delay is 60s");
        const auto fourth = policy.stopped(Reason::rpc, true, start + 90000);
        require(!fourth.delayMs && fourth.limited && policy.limited(), "fourth within 10 minutes hits limit");
        const auto muchLater = policy.stopped(Reason::exited, true, start + 100 * window);
        require(!muchLater.delayMs && muchLater.limited, "limited stays stopped until reset");
        policy.reset();
        require(!policy.limited(), "reset clears limited flag");
        require(policy.stopped(Reason::exited, true, start + 100 * window).delayMs == 2000u,
            "after reset first delay is 2s again");
    }

    // Exact 10-minute sliding window boundary.
    {
        PluginRestartPolicy policy;
        require(policy.stopped(Reason::exited, true, start).delayMs == 2000u, "window start");
        require(policy.stopped(Reason::exited, true, start + window - 1).delayMs == 10000u,
            "just inside window counts as second");
        require(policy.stopped(Reason::exited, true, start + window).delayMs == 10000u,
            "at exact window boundary oldest expires");
        require(policy.stopped(Reason::exited, true, start + window + 1).delayMs == 60000u,
            "third inside window");
        const auto fourth = policy.stopped(Reason::exited, true, start + window + 2);
        require(!fourth.delayMs && fourth.limited, "fourth inside window hits limit");
    }

    // Spread out stops never hit the limit.
    {
        PluginRestartPolicy policy;
        for (uint64_t i = 0; i < 20; ++i)
            require(policy.stopped(Reason::exited, true, start + i * window).delayMs == 2000u,
                "one stop per window is never limited");
    }

    // Clock regression never underflows.
    {
        PluginRestartPolicy policy;
        require(policy.stopped(Reason::exited, true, 10000).delayMs == 2000u, "initial event");
        require(policy.stopped(Reason::exited, true, 5000).delayMs == 2000u,
            "backward clock timestamp does not underflow");
    }

    // Hold enum stays available from the portable header.
    require(PluginHold::none != PluginHold::approval && PluginHold::missing != PluginHold::changed &&
            PluginHold::changed != PluginHold::tooMany,
        "PluginHold enum values remain distinct");
}

void checkQuarantineBasics() {
    constexpr uint64_t t0 = 1700000000ull;
    constexpr uint64_t day = pluginQuarantineWindowSeconds;
    const std::string id = "io.github.luardex.sample";
    const std::string digestV1 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const std::string digestV2 = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

    // Coarse bucketing helper rounds down cleanly.
    require(coarsenPluginEpochSeconds(1700000099ull) == 1700000040ull, "coarse epoch rounds down to 60s");
    require(coarsenPluginEpochSeconds(1700000100ull) == 1700000100ull, "exact bucket unchanged");

    // Duplicate events in the same session never quarantine.
    {
        PluginQuarantine q;
        require(q.recordLimitReached({id, digestV1, t0, "session-a", PluginQuarantineReason::exited}) ==
                PluginQuarantineResult::recorded,
            "first session recorded");
        require(q.recordLimitReached({id, digestV1, t0 + 600, "session-a", PluginQuarantineReason::timeout}) ==
                PluginQuarantineResult::recorded,
            "second limit in same session does not quarantine");
        require(q.records().size() == 1, "same session deduplicated into one record");
        const auto st = q.status(id, digestV1, t0 + 600);
        require(!st.quarantined && st.distinctSessions == 1 && st.latestEpochSeconds == t0 + 600 &&
                st.latestReason == PluginQuarantineReason::timeout,
            "status tracks latest reason in session");
    }

    // Two distinct sessions within 24h quarantine that version.
    {
        PluginQuarantine q;
        require(q.recordLimitReached({id, digestV1, t0, "session-1", PluginQuarantineReason::exited}) ==
                PluginQuarantineResult::recorded,
            "session 1 recorded");
        require(!q.isQuarantined(id, digestV1, t0 + day - 1), "one session is not quarantined");
        require(q.recordLimitReached({id, digestV1, t0 + day - 1, "session-2", PluginQuarantineReason::protocol}) ==
                PluginQuarantineResult::quarantined,
            "second distinct session at window-1 quarantines");
        require(q.isQuarantined(id, digestV1, t0 + day - 1), "quarantined right before 24h");
        // Different approval digest is treated independently.
        require(!q.isQuarantined(id, digestV2, t0 + day - 1), "new approval digest is not quarantined");
        require(q.recordLimitReached({id, digestV2, t0 + day - 1, "session-3", PluginQuarantineReason::rpc}) ==
                PluginQuarantineResult::recorded,
            "single session on new digest does not quarantine");
        // Once the older session expires past 24h, quarantine lapses naturally.
        require(!q.isQuarantined(id, digestV1, t0 + day), "first session expired at exactly 24h");
    }

    // Two distinct sessions at exactly 24h apart do NOT quarantine.
    {
        PluginQuarantine q;
        require(q.recordLimitReached({id, digestV1, t0, "s1", PluginQuarantineReason::exited}) ==
                PluginQuarantineResult::recorded,
            "s1 recorded");
        require(q.recordLimitReached({id, digestV1, t0 + day, "s2", PluginQuarantineReason::exited}) ==
                PluginQuarantineResult::recorded,
            "s2 at exact 24h boundary does not quarantine");
        require(!q.isQuarantined(id, digestV1, t0 + day), "not quarantined after expiry");
    }
}

void checkQuarantineExclusionsAndValidation() {
    constexpr uint64_t t0 = 1700000000ull;
    const std::string id = "io.github.luardex.sample";
    const std::string digest = "digest-v1";

    PluginQuarantine q;
    for (const auto excluded : {
             PluginQuarantineReason::none,
             PluginQuarantineReason::normalExit,
             PluginQuarantineReason::idle,
             PluginQuarantineReason::manualStop,
             PluginQuarantineReason::osShutdown,
             PluginQuarantineReason::manifest,
             PluginQuarantineReason::unsupported,
             PluginQuarantineReason::launch,
             PluginQuarantineReason::capacity,
             static_cast<PluginQuarantineReason>(999),
         }) {
        require(!pluginQuarantineCountable(excluded), "excluded reason must not be countable");
        require(q.recordLimitReached({id, digest, t0, "s1", excluded}) == PluginQuarantineResult::ignored,
            "excluded reason ignored");
    }
    require(q.records().empty(), "excluded reasons must not store records");

    // Conversion helper from PluginRestartReason aligns cleanly.
    require(pluginQuarantineCountable(pluginQuarantineReasonFrom(PluginRestartReason::exited)), "exited maps");
    require(pluginQuarantineCountable(pluginQuarantineReasonFrom(PluginRestartReason::timeout)), "timeout maps");
    require(pluginQuarantineCountable(pluginQuarantineReasonFrom(PluginRestartReason::protocol)), "protocol maps");
    require(pluginQuarantineCountable(pluginQuarantineReasonFrom(PluginRestartReason::rpc)), "rpc maps");
    require(!pluginQuarantineCountable(pluginQuarantineReasonFrom(PluginRestartReason::launch)), "launch excluded");

    // Reject empty strings, paths, whitespace, control characters, and oversized tokens.
    require(q.recordLimitReached({"", digest, t0, "s1", PluginQuarantineReason::exited}) ==
            PluginQuarantineResult::ignored,
        "empty id rejected");
    require(q.recordLimitReached({id, "", t0, "s1", PluginQuarantineReason::exited}) ==
            PluginQuarantineResult::ignored,
        "empty digest rejected");
    require(q.recordLimitReached({id, digest, t0, "", PluginQuarantineReason::exited}) ==
            PluginQuarantineResult::ignored,
        "empty session rejected");
    require(q.recordLimitReached({"C:\\plugins\\evil", digest, t0, "s1", PluginQuarantineReason::exited}) ==
            PluginQuarantineResult::ignored,
        "windows path rejected");
    require(q.recordLimitReached({"/home/user/plugin", digest, t0, "s1", PluginQuarantineReason::exited}) ==
            PluginQuarantineResult::ignored,
        "posix path rejected");
    require(q.recordLimitReached({id, digest, t0, "session\twith\ttab", PluginQuarantineReason::exited}) ==
            PluginQuarantineResult::ignored,
        "tab rejected");
    require(q.recordLimitReached({id, digest, t0, std::string(pluginQuarantineMaxSessionIdLength + 1, 'a'),
                PluginQuarantineReason::exited}) == PluginQuarantineResult::ignored,
        "oversized session id rejected");
}

void checkQuarantineClearAndClockRollback() {
    constexpr uint64_t t0 = 1700000000ull;
    const std::string id = "io.github.luardex.sample";
    const std::string digestV1 = "digest-1";
    const std::string digestV2 = "digest-2";

    // Stability clearance after trial run.
    {
        PluginQuarantine q;
        require(q.recordLimitReached({id, digestV1, t0, "s1", PluginQuarantineReason::exited}) ==
                PluginQuarantineResult::recorded,
            "s1");
        require(q.recordLimitReached({id, digestV1, t0 + 300, "s2", PluginQuarantineReason::exited}) ==
                PluginQuarantineResult::quarantined,
            "s2 quarantines");
        require(q.recordLimitReached({id, digestV2, t0 + 300, "s1", PluginQuarantineReason::exited}) ==
                PluginQuarantineResult::recorded,
            "other digest recorded");

        // Clock rollback during trial must NOT clear quarantine.
        require(!q.clearIfStable(id, digestV1, t0 + 1000, t0 + 500), "rollback does not clear stability");
        require(q.isQuarantined(id, digestV1, t0 + 500), "still quarantined while both records remain in window");
        require(!q.isQuarantined(id, digestV1, t0 + 200),
            "negative elapsed does not underflow or count future record");
        require(!q.isQuarantined(id, digestV1, t0 - 1), "before all records does not underflow");
        require(q.isQuarantined(id, digestV1, t0 + 1000), "records remain intact after rollback");

        // Less than stableSeconds must NOT clear.
        require(!q.clearIfStable(id, digestV1, t0 + 1000, t0 + 1000 + pluginQuarantineStableSeconds - 1),
            "just below stable time does not clear");
        require(q.isQuarantined(id, digestV1, t0 + 1000 + pluginQuarantineStableSeconds - 1), "still quarantined");

        // Reaching stableSeconds clears ONLY that version.
        require(q.clearIfStable(id, digestV1, t0 + 1000, t0 + 1000 + pluginQuarantineStableSeconds),
            "stable run clears quarantine");
        require(!q.isQuarantined(id, digestV1, t0 + 1000 + pluginQuarantineStableSeconds), "cleared");
        require(!q.clearIfStable(id, digestV1, t0 + 1000, t0 + 1000 + pluginQuarantineStableSeconds),
            "clearing again returns false");
        require(q.records().size() == 1 && q.records()[0].approvalDigest == digestV2,
            "other digest preserved");
    }

    // Monotonic uptime helper.
    {
        PluginQuarantine q;
        q.recordLimitReached({id, digestV1, t0, "s1", PluginQuarantineReason::exited});
        q.recordLimitReached({id, digestV1, t0 + 100, "s2", PluginQuarantineReason::exited});
        require(!q.clearIfStableFor(id, digestV1, pluginQuarantineStableSeconds - 1), "not stable yet");
        require(q.clearIfStableFor(id, digestV1, pluginQuarantineStableSeconds), "stable uptime clears");
    }

    // Explicit reset & resetPlugin.
    {
        PluginQuarantine q;
        q.recordLimitReached({id, digestV1, t0, "s1", PluginQuarantineReason::exited});
        q.recordLimitReached({id, digestV2, t0, "s1", PluginQuarantineReason::exited});
        q.recordLimitReached({"other.plugin", digestV1, t0, "s1", PluginQuarantineReason::exited});
        require(q.reset(id, digestV1), "reset removes matching version");
        require(q.records().size() == 2, "two records remain");
        require(q.resetPlugin(id), "resetPlugin removes remaining digest for plugin");
        require(q.records().size() == 1 && q.records()[0].id == "other.plugin", "other plugin untouched");
    }

    // Future-dated corrupted record cannot underflow or permanently quarantine.
    {
        PluginQuarantine q;
        const uint64_t future = std::numeric_limits<uint64_t>::max() - 10;
        q.recordLimitReached({id, digestV1, future, "s1", PluginQuarantineReason::exited});
        q.recordLimitReached({id, digestV1, t0, "s2", PluginQuarantineReason::exited});
        require(!q.isQuarantined(id, digestV1, t0 + 100), "future timestamp does not lock plugin");
    }
}

void checkQuarantineSerializationAndLimits() {
    constexpr uint64_t t0 = 1700000000ull;

    // Empty input yields empty store without errors.
    {
        const auto loaded = PluginQuarantine::deserialize("");
        require(!loaded.badHeader && !loaded.truncated && loaded.skippedLines == 0 &&
                loaded.quarantine.records().empty(),
            "empty input loads cleanly");
    }

    // Corrupted header is rejected safely.
    {
        const auto loaded = PluginQuarantine::deserialize("not-a-quarantine-file\na\tb\t1\ts\texited\n");
        require(loaded.badHeader && loaded.quarantine.records().empty(), "bad header rejected safely");
    }

    // Deterministic serialization regardless of insertion order.
    {
        PluginQuarantine a;
        PluginQuarantine b;
        const PluginQuarantineRecord r1{"plugin.one", "d1", t0 + 100, "s1", PluginQuarantineReason::exited};
        const PluginQuarantineRecord r2{"plugin.one", "d1", t0 + 200, "s2", PluginQuarantineReason::timeout};
        const PluginQuarantineRecord r3{"plugin.two", "d2", t0 + 50, "s1", PluginQuarantineReason::rpc};
        a.recordLimitReached(r1);
        a.recordLimitReached(r2);
        a.recordLimitReached(r3);
        b.recordLimitReached(r3);
        b.recordLimitReached(r2);
        b.recordLimitReached(r1);

        const std::string sa = a.serialize();
        const std::string sb = b.serialize();
        require(sa == sb, "serialization is deterministic");

        const auto loaded = PluginQuarantine::deserialize(sa);
        require(!loaded.badHeader && !loaded.truncated && loaded.skippedLines == 0, "round trip clean");
        require(loaded.quarantine.isQuarantined("plugin.one", "d1", t0 + 300), "quarantine preserved across reload");
        require(!loaded.quarantine.isQuarantined("plugin.two", "d2", t0 + 300), "non-quarantined preserved");
        require(loaded.quarantine.serialize() == sa, "double round trip byte-identical");
    }

    // Corrupted, excluded, overflow, CRLF, and extra-column lines are skipped without losing valid records.
    {
        std::string text;
        text += pluginQuarantineHeader;
        text += "\r\n";
        text += "plugin.ok\td1\t1700000100\ts1\texited\r\n";
        text += "bad line without tabs\r\n";
        text += "plugin.bad\td1\t-5\ts1\texited\r\n";
        text += "plugin.bad\td1\t99999999999999999999999999\ts1\texited\r\n";
        text += "plugin.bad\td1\t1700000100\ts1\tmanual_stop\r\n";
        text += "plugin.bad\td1\t1700000100\ts1\tunknown_reason\r\n";
        text += "plugin.bad\td1\t1700000100\ts1\texited\textra\r\n";
        text += "C:\\bad\\path\td1\t1700000100\ts1\texited\r\n";
        text += "plugin.ok\td1\t1700000200\ts2\tprotocol\r\n";
        text += "\r\n";

        const auto loaded = PluginQuarantine::deserialize(text);
        require(!loaded.badHeader && !loaded.truncated && loaded.skippedLines == 7, "all invalid lines counted");
        require(loaded.quarantine.records().size() == 2, "valid lines kept");
        require(loaded.quarantine.isQuarantined("plugin.ok", "d1", 1700000300), "valid quarantine reconstructed");
    }

    // Record limit keeps the newest records.
    {
        PluginQuarantine q(3);
        for (uint64_t i = 0; i < 6; ++i) {
            q.recordLimitReached({"plugin.limit", "d1", t0 + i * 10, "s" + std::to_string(i),
                PluginQuarantineReason::exited});
        }
        require(q.records().size() == 3, "enforces configured maxRecords");
        require(q.records().front().coarseEpochSeconds == t0 + 30 &&
                q.records().back().coarseEpochSeconds == t0 + 50,
            "evicts oldest records first");

        // Oversized load truncates safely to maxRecords.
        const auto loaded = PluginQuarantine::deserialize(q.serialize(), 2);
        require(loaded.truncated && loaded.quarantine.records().size() == 2, "deserialize enforces maxRecords");
        require(loaded.quarantine.records().front().coarseEpochSeconds == t0 + 40, "keeps newest on load");
    }

    // Oversized serialized payload is truncated safely.
    {
        std::string huge;
        huge += pluginQuarantineHeader;
        huge.push_back('\n');
        huge.append(pluginQuarantineMaxSerializedBytes + 128, 'x');
        const auto loaded = PluginQuarantine::deserialize(huge);
        require(loaded.truncated && loaded.skippedLines == 1 && loaded.quarantine.records().empty(),
            "oversized payload bounded safely");
    }
}
} // namespace

int main() {
    checkRestartPolicy();
    checkQuarantineBasics();
    checkQuarantineExclusionsAndValidation();
    checkQuarantineClearAndClockRollback();
    checkQuarantineSerializationAndLimits();
}
