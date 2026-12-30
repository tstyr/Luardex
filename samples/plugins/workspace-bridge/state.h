#pragma once
// The workspaces of GlazeWM and komorebi, read from what their own programs print:
//   glazewm query workspaces   {"success": true, "data": {"workspaces": [...]}, ...}
//   komorebic state            {"monitors": {"elements": [...], "focused": n}, "is_paused": false, ...}
// Only names, focus and counts are kept; window titles in the same text are not read. No Windows headers here:
// tests/portable builds this file.
#include "json.h"
#include <algorithm>

namespace workspaces {
using bridge::Json;

inline constexpr std::size_t monitorLimit = 8, workspaceLimit = 32;
inline constexpr std::size_t nameUnits = 32;

enum class Provider { glazewm, komorebi };
enum class Problem {
    none,
    malformed,  // Not JSON.
    refused,    // The window manager answered that it could not.
    unexpected, // JSON without the parts that are read.
};
struct Workspace {
    std::u16string name;
    std::size_t monitor = 0;                // From 0, in the order given.
    bool focused = false, displayed = false; // The one in use, and one that is on a screen.
    std::size_t windows = 0;
};
struct State {
    std::vector<Workspace> list; // Those of one monitor follow each other.
    std::size_t monitors = 0;
    std::size_t left = 0; // Beyond the limits above, and so not in the list.
    bool paused = false;
};
struct Parsed {
    Problem problem = Problem::none;
    State state;
};

inline Parsed failed(Problem problem) {
    Parsed result;
    result.problem = problem;
    return result;
}

// A split holds further containers. The reader's depth limit bounds this.
inline std::size_t glazeWindows(const Json& container) {
    std::size_t count = 0;
    for (const auto& child : container["children"].items())
        count += child["type"].text() == "window" ? 1 : glazeWindows(child);
    return count;
}

inline Parsed parseGlazeWmState(std::string_view text) {
    const auto root = bridge::parseJson(text);
    if (!root) return failed(Problem::malformed);
    if (!(*root)["success"].boolean(true)) return failed(Problem::refused);
    const Json& given = (*root)["data"]["workspaces"];
    if (given.type() != Json::Type::array) return failed(Problem::unexpected);

    Parsed result;
    std::vector<std::string_view> monitors; // The ids of the monitors, in the order they appear.
    std::vector<std::vector<Workspace>> each;
    std::size_t kept = 0;
    for (const auto& item : given.items()) {
        const auto name = item["name"].text();
        if (name.empty()) return failed(Problem::unexpected);
        const auto parent = item["parentId"].text();
        std::size_t monitor = static_cast<std::size_t>(std::find(monitors.begin(), monitors.end(), parent) - monitors.begin());
        if (kept >= workspaceLimit || monitor >= monitorLimit) {
            ++result.state.left;
            continue;
        }
        if (monitor == monitors.size()) {
            monitors.push_back(parent);
            each.emplace_back();
        }
        Workspace space;
        const auto display = item["displayName"].text();
        space.name = bridge::shown(display.empty() ? name : display, nameUnits);
        if (space.name.empty()) space.name = bridge::digits(each[monitor].size() + 1);
        space.monitor = monitor;
        space.focused = item["hasFocus"].boolean();
        space.displayed = item["isDisplayed"].boolean();
        space.windows = glazeWindows(item);
        each[monitor].push_back(std::move(space));
        ++kept;
    }
    for (auto& of : each)
        for (auto& space : of) result.state.list.push_back(std::move(space));
    result.state.monitors = monitors.size();
    return result;
}

// A ring of komorebi is {"elements": [...], "focused": n}; older versions gave some as a plain array.
inline const std::vector<Json>& ring(const Json& value) {
    return value.type() == Json::Type::array ? value.items() : value["elements"].items();
}

inline std::size_t focusedOf(const Json& value) {
    const double at = value["focused"].number(0);
    return at >= 0 && at < 1000000 ? static_cast<std::size_t>(at) : 0;
}

inline std::size_t komorebiWindows(const Json& space) {
    std::size_t count = 0;
    for (const auto& container : ring(space["containers"])) count += ring(container["windows"]).size();
    count += ring(space["floating_windows"]).size();
    count += ring(space["monocle_container"]["windows"]).size();
    if (space["maximized_window"].type() == Json::Type::object) ++count;
    return count;
}

inline Parsed parseKomorebiState(std::string_view text) {
    const auto root = bridge::parseJson(text);
    if (!root) return failed(Problem::malformed);
    const Json& monitors = (*root)["monitors"];
    if (monitors["elements"].type() != Json::Type::array) return failed(Problem::unexpected);

    Parsed result;
    result.state.paused = (*root)["is_paused"].boolean();
    const std::size_t focusedMonitor = focusedOf(monitors);
    std::size_t monitor = 0;
    for (const auto& screen : monitors["elements"].items()) {
        const Json& spaces = screen["workspaces"];
        if (spaces["elements"].type() != Json::Type::array) return failed(Problem::unexpected);
        const std::size_t displayed = focusedOf(spaces);
        std::size_t at = 0;
        for (const auto& item : spaces["elements"].items()) {
            const std::size_t index = at++;
            if (monitor >= monitorLimit || result.state.list.size() >= workspaceLimit) {
                ++result.state.left;
                continue;
            }
            Workspace space;
            space.name = bridge::shown(item["name"].text(), nameUnits); // null for one without a name.
            if (space.name.empty()) space.name = bridge::digits(index + 1);
            space.monitor = monitor;
            space.displayed = index == displayed;
            space.focused = space.displayed && monitor == focusedMonitor;
            space.windows = komorebiWindows(item);
            result.state.list.push_back(std::move(space));
        }
        ++monitor;
    }
    result.state.monitors = std::min(monitor, monitorLimit);
    return result;
}

inline Parsed parseState(Provider provider, std::string_view text) {
    return provider == Provider::komorebi ? parseKomorebiState(text) : parseGlazeWmState(text);
}

// Which to ask. setting: "auto", "glazewm" or "komorebi"; anything else counts as "auto". Only one that runs is
// asked. "auto" takes komorebi when both run.
inline std::optional<Provider> choose(std::u16string_view setting, bool glazeRuns, bool komorebiRuns) {
    if (setting == u"glazewm") return glazeRuns ? std::optional(Provider::glazewm) : std::nullopt;
    if (setting == u"komorebi") return komorebiRuns ? std::optional(Provider::komorebi) : std::nullopt;
    if (komorebiRuns) return Provider::komorebi;
    if (glazeRuns) return Provider::glazewm;
    return std::nullopt;
}

inline bool operator==(const Workspace& a, const Workspace& b) {
    return a.name == b.name && a.monitor == b.monitor && a.focused == b.focused && a.displayed == b.displayed &&
        a.windows == b.windows;
}
inline bool operator==(const State& a, const State& b) {
    return a.list == b.list && a.monitors == b.monitors && a.left == b.left && a.paused == b.paused;
}
}
