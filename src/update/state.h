#pragma once
// What the updater and the application share on disk: the user's choices and what the updater last saw.
#include "update/manifest.h"
#include <filesystem>

namespace dx::update {
enum class State {
    idle, checking, available, downloading, verifying, staging, ready, applying, healthChecking, completed, failed,
    rollingBack
};
const char* stateName(State state);
std::optional<State> parseState(std::string_view name);
// Whether this state says that an updater is at work. One left behind by an updater that ended is stale.
bool busyState(State state);

// What the user chose, in update-settings.json of the data directory. Apart from settings.json, so that
// an earlier version saving its settings does not drop them.
struct Preferences {
    Channel channel{Channel::preview};
    bool checkAtStartup{true}, autoDownload{false}, notify{true};
};
Preferences loadPreferences(const std::filesystem::path& data);
bool savePreferences(const std::filesystem::path& data, const Preferences& preferences);

// What the updater knows, in update-status.json of the data directory; the application shows it.
struct Status {
    State state{State::idle};
    std::wstring current, latest, previous, notes, releaseUrl, message;
    long long checkedAt{};
    unsigned long long received{}, total{};
    bool installable{}; // The latest version verified and can be downloaded and applied here.
};
Status loadStatus(const std::filesystem::path& data);
bool saveStatus(const std::filesystem::path& data, const Status& status);
}
