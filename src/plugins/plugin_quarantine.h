#pragma once
#include "plugins/plugin_restart_policy.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Pure cross-session quarantine policy for plugins that repeatedly exhaust their in-session restart budget.
// Stores only non-personal identifiers (plugin id, approval digest, coarse epoch seconds, session id, reason code).
// Never stores file paths, plugin output, notification text, or user settings.
// Reads no clock and touches no filesystem so it can be verified portably across Windows and Linux.
namespace dx {
inline constexpr uint64_t pluginQuarantineWindowSeconds = 24ull * 60 * 60;
inline constexpr size_t pluginQuarantineSessionThreshold = 2;
inline constexpr uint64_t pluginQuarantineStableSeconds = 10ull * 60;
inline constexpr uint64_t pluginQuarantineCoarseStepSeconds = 60;

inline constexpr size_t pluginQuarantineMaxRecords = 128;
inline constexpr size_t pluginQuarantineMaxIdLength = 128;
inline constexpr size_t pluginQuarantineMaxDigestLength = 128;
inline constexpr size_t pluginQuarantineMaxSessionIdLength = 64;
inline constexpr size_t pluginQuarantineMaxSerializedBytes = 64 * 1024;

inline constexpr std::string_view pluginQuarantineHeader = "luardex-plugin-quarantine v1";

// Reason recorded when a plugin stops. Only abnormal runtime stops that can exhaust the restart budget are counted;
// normal exits, idle shutdowns, manual stops, OS shutdowns and non-restartable errors are excluded.
enum class PluginQuarantineReason : uint32_t {
    none = 0,
    // Countable abnormal stop reasons (matching PluginRestartReason).
    exited = 1,
    timeout = 2,
    protocol = 3,
    rpc = 4,
    // Excluded lifecycle / user / OS stop reasons.
    normalExit = 100,
    idle = 101,
    manualStop = 102,
    osShutdown = 103,
    // Excluded non-restartable error reasons.
    manifest = 200,
    unsupported = 201,
    launch = 202,
    capacity = 203,
};

inline constexpr bool pluginQuarantineCountable(PluginQuarantineReason reason) {
    switch (reason) {
    case PluginQuarantineReason::exited:
    case PluginQuarantineReason::timeout:
    case PluginQuarantineReason::protocol:
    case PluginQuarantineReason::rpc: return true;
    default: return false;
    }
}

inline constexpr PluginQuarantineReason pluginQuarantineReasonFrom(PluginRestartReason reason) {
    switch (reason) {
    case PluginRestartReason::exited: return PluginQuarantineReason::exited;
    case PluginRestartReason::timeout: return PluginQuarantineReason::timeout;
    case PluginRestartReason::protocol: return PluginQuarantineReason::protocol;
    case PluginRestartReason::rpc: return PluginQuarantineReason::rpc;
    case PluginRestartReason::manifest: return PluginQuarantineReason::manifest;
    case PluginRestartReason::unsupported: return PluginQuarantineReason::unsupported;
    case PluginRestartReason::launch: return PluginQuarantineReason::launch;
    case PluginRestartReason::capacity: return PluginQuarantineReason::capacity;
    case PluginRestartReason::none: return PluginQuarantineReason::none;
    default: return PluginQuarantineReason::none;
    }
}

inline constexpr std::string_view pluginQuarantineReasonName(PluginQuarantineReason reason) {
    switch (reason) {
    case PluginQuarantineReason::exited: return "exited";
    case PluginQuarantineReason::timeout: return "timeout";
    case PluginQuarantineReason::protocol: return "protocol";
    case PluginQuarantineReason::rpc: return "rpc";
    case PluginQuarantineReason::normalExit: return "normal_exit";
    case PluginQuarantineReason::idle: return "idle";
    case PluginQuarantineReason::manualStop: return "manual_stop";
    case PluginQuarantineReason::osShutdown: return "os_shutdown";
    case PluginQuarantineReason::manifest: return "manifest";
    case PluginQuarantineReason::unsupported: return "unsupported";
    case PluginQuarantineReason::launch: return "launch";
    case PluginQuarantineReason::capacity: return "capacity";
    case PluginQuarantineReason::none: return "none";
    default: return "none";
    }
}

inline constexpr std::optional<PluginQuarantineReason> parsePluginQuarantineReason(std::string_view name) {
    if (name == "exited") return PluginQuarantineReason::exited;
    if (name == "timeout") return PluginQuarantineReason::timeout;
    if (name == "protocol") return PluginQuarantineReason::protocol;
    if (name == "rpc") return PluginQuarantineReason::rpc;
    if (name == "normal_exit") return PluginQuarantineReason::normalExit;
    if (name == "idle") return PluginQuarantineReason::idle;
    if (name == "manual_stop") return PluginQuarantineReason::manualStop;
    if (name == "os_shutdown") return PluginQuarantineReason::osShutdown;
    if (name == "manifest") return PluginQuarantineReason::manifest;
    if (name == "unsupported") return PluginQuarantineReason::unsupported;
    if (name == "launch") return PluginQuarantineReason::launch;
    if (name == "capacity") return PluginQuarantineReason::capacity;
    if (name == "none") return PluginQuarantineReason::none;
    return std::nullopt;
}

// Rounds an epoch timestamp down to a coarse bucket so persisted records do not carry fine-grained activity times.
// Callers may apply this before recordLimitReached(); recordLimitReached() keeps the given value verbatim so
// boundary checks stay exact and deterministic.
inline constexpr uint64_t coarsenPluginEpochSeconds(uint64_t epochSeconds,
    uint64_t stepSeconds = pluginQuarantineCoarseStepSeconds) {
    return stepSeconds == 0 ? epochSeconds : (epochSeconds / stepSeconds) * stepSeconds;
}

// Accepts only non-empty ASCII identifiers ([A-Za-z0-9._-]) within maxLength. This rejects paths, whitespace,
// control characters, delimiters and arbitrary text bodies.
inline constexpr bool pluginQuarantineSafeToken(std::string_view token, size_t maxLength) {
    if (token.empty() || token.size() > maxLength) return false;
    for (char ch : token) {
        const bool upper = ch >= 'A' && ch <= 'Z';
        const bool lower = ch >= 'a' && ch <= 'z';
        const bool digit = ch >= '0' && ch <= '9';
        const bool mark = ch == '.' || ch == '_' || ch == '-';
        if (!upper && !lower && !digit && !mark) return false;
    }
    return true;
}

struct PluginQuarantineRecord {
    std::string id;
    std::string approvalDigest;
    uint64_t coarseEpochSeconds{};
    std::string sessionId;
    PluginQuarantineReason reasonCode{PluginQuarantineReason::none};
    bool operator==(const PluginQuarantineRecord&) const = default;
};

inline bool pluginQuarantineValidRecord(const PluginQuarantineRecord& record) {
    return pluginQuarantineSafeToken(record.id, pluginQuarantineMaxIdLength) &&
        pluginQuarantineSafeToken(record.approvalDigest, pluginQuarantineMaxDigestLength) &&
        pluginQuarantineSafeToken(record.sessionId, pluginQuarantineMaxSessionIdLength) &&
        pluginQuarantineCountable(record.reasonCode);
}

struct PluginQuarantineStatus {
    bool quarantined{};
    size_t distinctSessions{};
    uint64_t latestEpochSeconds{};
    PluginQuarantineReason latestReason{PluginQuarantineReason::none};
};

enum class PluginQuarantineResult {
    ignored,     // Excluded reason code or invalid record fields.
    recorded,    // Counted, but below the distinct-session threshold within the window.
    quarantined, // Counted, and this (id, approvalDigest) version is now quarantined.
};

// Tracks restart-limit events across sessions.
// Clock rollback rule: negative elapsed time (now < recordEpoch) never underflows, never counts as within the
// active window (so a bogus future timestamp cannot lock a plugin forever), and never triggers stability clearance
// (so a rollback during a trial run cannot clear quarantine prematurely).
class PluginQuarantine {
public:
    explicit PluginQuarantine(size_t maxRecords = pluginQuarantineMaxRecords,
        uint64_t windowSeconds = pluginQuarantineWindowSeconds,
        size_t sessionThreshold = pluginQuarantineSessionThreshold)
        : maxRecords_(std::max<size_t>(1, std::min(maxRecords, pluginQuarantineMaxRecords))),
          windowSeconds_(windowSeconds),
          sessionThreshold_(std::max<size_t>(1, sessionThreshold)) {}

    PluginQuarantineResult recordLimitReached(const PluginQuarantineRecord& record) {
        if (!pluginQuarantineValidRecord(record)) return PluginQuarantineResult::ignored;
        prune(record.coarseEpochSeconds);
        upsert(record);
        enforceLimit();
        return isQuarantined(record.id, record.approvalDigest, record.coarseEpochSeconds)
            ? PluginQuarantineResult::quarantined
            : PluginQuarantineResult::recorded;
    }

    PluginQuarantineStatus status(std::string_view id, std::string_view approvalDigest,
        uint64_t nowEpochSeconds) const {
        PluginQuarantineStatus result;
        if (!pluginQuarantineSafeToken(id, pluginQuarantineMaxIdLength) ||
            !pluginQuarantineSafeToken(approvalDigest, pluginQuarantineMaxDigestLength)) {
            return result;
        }
        std::vector<std::string_view> sessions;
        for (const auto& record : records_) {
            if (record.id != id || record.approvalDigest != approvalDigest) continue;
            if (!pluginQuarantineCountable(record.reasonCode)) continue;
            if (!withinWindow(record.coarseEpochSeconds, nowEpochSeconds)) continue;
            if (std::find(sessions.begin(), sessions.end(), record.sessionId) == sessions.end())
                sessions.push_back(record.sessionId);
            if (result.distinctSessions == 0 || record.coarseEpochSeconds >= result.latestEpochSeconds) {
                result.latestEpochSeconds = record.coarseEpochSeconds;
                result.latestReason = record.reasonCode;
            }
            result.distinctSessions = sessions.size();
        }
        result.quarantined = result.distinctSessions >= sessionThreshold_;
        return result;
    }

    bool isQuarantined(std::string_view id, std::string_view approvalDigest, uint64_t nowEpochSeconds) const {
        return status(id, approvalDigest, nowEpochSeconds).quarantined;
    }

    // Clears records for (id, approvalDigest) once a trial run has stayed healthy for stableSeconds.
    // Returns false on clock rollback (nowEpochSeconds < startedEpochSeconds) so rollback cannot unlock early.
    bool clearIfStable(std::string_view id, std::string_view approvalDigest, uint64_t startedEpochSeconds,
        uint64_t nowEpochSeconds, uint64_t stableSeconds = pluginQuarantineStableSeconds) {
        if (nowEpochSeconds < startedEpochSeconds) return false;
        return clearIfStableFor(id, approvalDigest, nowEpochSeconds - startedEpochSeconds, stableSeconds);
    }

    // Same as clearIfStable() for callers that already measure uptime with a monotonic clock.
    bool clearIfStableFor(std::string_view id, std::string_view approvalDigest, uint64_t ranSeconds,
        uint64_t stableSeconds = pluginQuarantineStableSeconds) {
        if (ranSeconds < stableSeconds) return false;
        return reset(id, approvalDigest);
    }

    // Explicit user reset for one approved version (id + approvalDigest). Returns true if any record was removed.
    bool reset(std::string_view id, std::string_view approvalDigest) {
        const auto before = records_.size();
        records_.erase(std::remove_if(records_.begin(), records_.end(),
                           [&](const PluginQuarantineRecord& record) {
                               return record.id == id && record.approvalDigest == approvalDigest;
                           }),
            records_.end());
        return records_.size() != before;
    }

    // Removes all records for a plugin id across all approval digests.
    bool resetPlugin(std::string_view id) {
        const auto before = records_.size();
        records_.erase(std::remove_if(records_.begin(), records_.end(),
                           [&](const PluginQuarantineRecord& record) { return record.id == id; }),
            records_.end());
        return records_.size() != before;
    }

    void clear() { records_.clear(); }

    // Drops records strictly older than windowSeconds behind nowEpochSeconds. Future records (e.g. after a small
    // clock rollback) are kept until expired or evicted by maxRecords.
    size_t prune(uint64_t nowEpochSeconds) {
        const auto before = records_.size();
        records_.erase(std::remove_if(records_.begin(), records_.end(),
                           [&](const PluginQuarantineRecord& record) {
                               return nowEpochSeconds >= record.coarseEpochSeconds &&
                                   (nowEpochSeconds - record.coarseEpochSeconds) >= windowSeconds_;
                           }),
            records_.end());
        return before - records_.size();
    }

    const std::vector<PluginQuarantineRecord>& records() const { return records_; }
    size_t maxRecords() const { return maxRecords_; }
    uint64_t windowSeconds() const { return windowSeconds_; }
    size_t sessionThreshold() const { return sessionThreshold_; }

    // Deterministic tab-separated text serialization with a fixed version header.
    std::string serialize() const {
        auto sorted = records_;
        std::sort(sorted.begin(), sorted.end(), canonicalLess);
        std::string out;
        out.append(pluginQuarantineHeader);
        out.push_back('\n');
        for (const auto& record : sorted) {
            if (!pluginQuarantineValidRecord(record)) continue;
            out.append(record.id);
            out.push_back('\t');
            out.append(record.approvalDigest);
            out.push_back('\t');
            out.append(std::to_string(record.coarseEpochSeconds));
            out.push_back('\t');
            out.append(record.sessionId);
            out.push_back('\t');
            out.append(pluginQuarantineReasonName(record.reasonCode));
            out.push_back('\n');
        }
        return out;
    }

    struct LoadResult;

    // Safely parses serialized quarantine text. Empty input yields an empty store without errors; corrupted lines
    // are skipped rather than failing the whole store or retaining partial garbage.
    static LoadResult deserialize(std::string_view text, size_t maxRecords = pluginQuarantineMaxRecords,
        uint64_t windowSeconds = pluginQuarantineWindowSeconds,
        size_t sessionThreshold = pluginQuarantineSessionThreshold);

private:
    bool withinWindow(uint64_t recordEpochSeconds, uint64_t nowEpochSeconds) const {
        if (nowEpochSeconds < recordEpochSeconds) return false;
        return (nowEpochSeconds - recordEpochSeconds) < windowSeconds_;
    }

    static bool canonicalLess(const PluginQuarantineRecord& a, const PluginQuarantineRecord& b) {
        if (a.id != b.id) return a.id < b.id;
        if (a.approvalDigest != b.approvalDigest) return a.approvalDigest < b.approvalDigest;
        if (a.coarseEpochSeconds != b.coarseEpochSeconds) return a.coarseEpochSeconds < b.coarseEpochSeconds;
        if (a.sessionId != b.sessionId) return a.sessionId < b.sessionId;
        return static_cast<uint32_t>(a.reasonCode) < static_cast<uint32_t>(b.reasonCode);
    }

    void upsert(const PluginQuarantineRecord& incoming) {
        for (auto& existing : records_) {
            if (existing.id == incoming.id && existing.approvalDigest == incoming.approvalDigest &&
                existing.sessionId == incoming.sessionId) {
                if (incoming.coarseEpochSeconds >= existing.coarseEpochSeconds) {
                    existing.coarseEpochSeconds = incoming.coarseEpochSeconds;
                    existing.reasonCode = incoming.reasonCode;
                }
                return;
            }
        }
        records_.push_back(incoming);
    }

    bool enforceLimit() {
        if (records_.size() <= maxRecords_) return false;
        std::sort(records_.begin(), records_.end(), [](const PluginQuarantineRecord& a, const PluginQuarantineRecord& b) {
            if (a.coarseEpochSeconds != b.coarseEpochSeconds) return a.coarseEpochSeconds < b.coarseEpochSeconds;
            return canonicalLess(a, b);
        });
        const size_t drop = records_.size() - maxRecords_;
        records_.erase(records_.begin(), records_.begin() + static_cast<ptrdiff_t>(drop));
        return true;
    }

    static bool parseEpochSeconds(std::string_view text, uint64_t& value) {
        if (text.empty()) return false;
        for (char ch : text) {
            if (ch < '0' || ch > '9') return false;
        }
        uint64_t parsed = 0;
        const auto* begin = text.data();
        const auto* end = text.data() + text.size();
        const auto [ptr, ec] = std::from_chars(begin, end, parsed);
        if (ec != std::errc{} || ptr != end) return false;
        value = parsed;
        return true;
    }

    static std::optional<PluginQuarantineRecord> parseLine(std::string_view line) {
        std::array<std::string_view, 5> fields{};
        size_t start = 0;
        for (size_t i = 0; i < fields.size(); ++i) {
            const size_t tab = line.find('\t', start);
            if (i < fields.size() - 1) {
                if (tab == std::string_view::npos) return std::nullopt;
                fields[i] = line.substr(start, tab - start);
                start = tab + 1;
            } else {
                if (tab != std::string_view::npos) return std::nullopt; // Reject extra columns.
                fields[i] = line.substr(start);
            }
        }
        uint64_t epoch = 0;
        if (!parseEpochSeconds(fields[2], epoch)) return std::nullopt;
        const auto reason = parsePluginQuarantineReason(fields[4]);
        if (!reason) return std::nullopt;
        return PluginQuarantineRecord{
            std::string(fields[0]),
            std::string(fields[1]),
            epoch,
            std::string(fields[3]),
            *reason,
        };
    }

    size_t maxRecords_{pluginQuarantineMaxRecords};
    uint64_t windowSeconds_{pluginQuarantineWindowSeconds};
    size_t sessionThreshold_{pluginQuarantineSessionThreshold};
    std::vector<PluginQuarantineRecord> records_;
};

struct PluginQuarantine::LoadResult {
    PluginQuarantine quarantine;
    size_t skippedLines{}; // Malformed, invalid-token, unknown-reason or excluded-reason lines ignored.
    bool truncated{};      // True when input exceeded byte or record limits.
    bool badHeader{};      // True when non-empty input lacked the expected version header.
};

inline PluginQuarantine::LoadResult PluginQuarantine::deserialize(std::string_view text, size_t maxRecords,
    uint64_t windowSeconds, size_t sessionThreshold) {
    LoadResult result{PluginQuarantine(maxRecords, windowSeconds, sessionThreshold)};
    if (text.empty()) return result;
    if (text.size() > pluginQuarantineMaxSerializedBytes) {
        result.truncated = true;
        text = text.substr(0, pluginQuarantineMaxSerializedBytes);
    }

    size_t pos = 0;
    const auto nextLine = [&]() -> std::optional<std::string_view> {
        if (pos >= text.size()) return std::nullopt;
        const size_t end = text.find('\n', pos);
        std::string_view line = end == std::string_view::npos ? text.substr(pos) : text.substr(pos, end - pos);
        pos = end == std::string_view::npos ? text.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        return line;
    };

    const auto header = nextLine();
    if (!header || *header != pluginQuarantineHeader) {
        result.badHeader = true;
        return result;
    }

    while (const auto line = nextLine()) {
        if (line->empty()) continue;
        const auto parsed = parseLine(*line);
        if (!parsed || !pluginQuarantineValidRecord(*parsed)) {
            ++result.skippedLines;
            continue;
        }
        result.quarantine.upsert(*parsed);
    }
    if (result.quarantine.enforceLimit()) result.truncated = true;
    return result;
}
} // namespace dx
