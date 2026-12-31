// Shows whether OBS Studio runs and, from a status file that the user arranges, whether it streams or records.
// OBS is only looked at: its process and the title of its window. Nothing connects to it or to any host, there is
// no password to keep, and the file is only read. It is looked at only while the panel or the widget is shown.
#include "../workspace-bridge/command.h"
#include "luardex_data.h"
#include "luardex_refresher.h"
#include "obs.h"

namespace {
static_assert(obs::textUnits <= luardex::wire::textUnits);

constexpr std::size_t statusBytes = 64 * 1024;

std::wstring wide(std::u16string_view text) { return std::wstring(text.begin(), text.end()); }

struct Window {
    const std::vector<DWORD>& processes;
    std::optional<obs::Title> title;
};

std::optional<obs::Title> windowTitle(const std::vector<DWORD>& processes) {
    Window found{processes, std::nullopt};
    EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
        auto& wanted = *reinterpret_cast<Window*>(parameter);
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (std::find(wanted.processes.begin(), wanted.processes.end(), process) == wanted.processes.end())
            return TRUE;
        wchar_t text[256]{};
        const int length = GetWindowTextW(window, text, static_cast<int>(std::size(text)));
        if (length <= 0) return TRUE;
        wanted.title = obs::parseTitle(std::u16string(text, text + length));
        return wanted.title ? FALSE : TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    return found.title;
}

std::uint64_t ticks(const FILETIME& time) {
    return static_cast<std::uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
}

// When the earliest of these started, in the units of FILETIME; 0 where Windows does not say.
std::uint64_t startedAt(const std::vector<DWORD>& processes) {
    std::uint64_t earliest = 0;
    for (const DWORD id : processes) {
        const bridge::OwnedHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id));
        FILETIME created{}, exited{}, kernel{}, user{};
        if (!process.value || !GetProcessTimes(process.value, &created, &exited, &kernel, &user)) continue;
        if (!earliest || ticks(created) < earliest) earliest = ticks(created);
    }
    return earliest;
}

struct File {
    enum class Found { none, unreadable, old, read };
    Found found = Found::none;
    std::optional<obs::Status> status;
    std::uint64_t age = 0; // Milliseconds since it was written.
};

// Only a file on a drive of this PC is opened: never one of a share, which would reach out to the network.
File readStatus(const std::wstring& path, std::uint64_t obsStarted) {
    File file;
    if (!bridge::onDrive(path) || GetDriveTypeW(path.substr(0, 3).c_str()) == DRIVE_REMOTE) return file;
    const HANDLE raw = CreateFileW(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE) return file;
    struct FileCloser {
        HANDLE h;
        explicit FileCloser(HANDLE handle) : h(handle) {}
        ~FileCloser() { CloseHandle(h); }
        FileCloser(const FileCloser&) = delete;
        FileCloser& operator=(const FileCloser&) = delete;
    };
    const FileCloser guard{raw};
    file.found = File::Found::unreadable;
    FILETIME written{}, now{};
    std::string bytes(statusBytes + 1, '\0');
    DWORD read = 0;
    if (GetFileType(raw) != FILE_TYPE_DISK || !GetFileTime(raw, nullptr, nullptr, &written) ||
        !ReadFile(raw, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) || read > statusBytes)
        return file;
    // Left by an earlier run of OBS: it says nothing about this one.
    if (obsStarted && ticks(written) < obsStarted) {
        file.found = File::Found::old;
        return file;
    }
    bytes.resize(read);
    file.status = obs::parseStatus(bytes);
    if (!file.status) return file;
    GetSystemTimeAsFileTime(&now);
    if (ticks(now) > ticks(written)) file.age = (ticks(now) - ticks(written)) / 10000;
    file.found = File::Found::read;
    return file;
}

struct Reading {
    bool checked = false;
    obs::Summary summary;
    std::u16string profile, scenes;
    File::Found file = File::Found::none;
    bool operator==(const Reading&) const = default;
};

Reading read(const std::wstring& path) {
    Reading reading;
    reading.checked = true;
    const auto processes = bridge::runningPrograms(L"obs64.exe");
    File file;
    if (!processes.empty()) {
        file = readStatus(path, startedAt(processes));
        if (const auto title = windowTitle(processes)) {
            reading.profile = title->profile;
            reading.scenes = title->scenes;
        }
    }
    reading.file = file.found;
    reading.summary = obs::summarize(!processes.empty(), file.status, file.age);
    return reading;
}

class Watch {
public:
    void folder(const std::filesystem::path& data) {
        const std::lock_guard lock(mutex_);
        if (!data.empty()) fallback_ = (data / L"status.json").wstring();
    }
    void choose(const std::wstring& path) {
        const std::lock_guard lock(mutex_);
        chosen_ = path;
    }
    void show(bool visible) {
        if (visible == timer_.running()) return;
        if (!visible) {
            timer_.stop();
            return;
        }
        // Every second while OBS runs, for the elapsed time, and every 5 while it does not.
        timer_.start([this] {
            const std::lock_guard lock(mutex_);
            const bool runs = reading_.summary.state != obs::State::notRunning;
            return std::chrono::milliseconds(runs ? 1000 : 5000);
        }, [this] { sample(); }, true);
    }
    Reading reading() const {
        const std::lock_guard lock(mutex_);
        return reading_;
    }

private:
    void sample() {
        std::wstring path;
        {
            const std::lock_guard lock(mutex_);
            path = chosen_.empty() ? fallback_ : chosen_;
        }
        auto now = read(path);
        {
            const std::lock_guard lock(mutex_);
            if (now == reading_) return;
            reading_ = std::move(now);
        }
        luardex::invalidate();
    }
    mutable std::mutex mutex_;
    std::wstring chosen_, fallback_;
    Reading reading_;
    luardex::Refresher timer_; // Last: it ends before what it uses.
};

// The panel says more than the widget: what the file is missing for, and the profile and scenes.
luardex::View draw(const Reading& reading, bool panel) {
    luardex::View view;
    auto group = view.group(L"OBS Studio");
    if (!reading.checked) {
        group.label(L"確認しています");
        return view;
    }
    const auto& summary = reading.summary;
    const bool busy = summary.state == obs::State::live || summary.state == obs::State::recording;
    group.text(wide(summary.headline), L"title", busy ? L"#E5484D" : L"");
    if (!summary.elapsed.empty()) group.text(wide(summary.elapsed), L"strong");
    if (!summary.stream.empty()) group.label(wide(summary.stream));
    if (!summary.record.empty()) group.label(wide(summary.record));
    if (!panel) return view;
    if (summary.state == obs::State::unknown) {
        group.label(reading.file == File::Found::unreadable ? L"状態ファイルを読み取れません"
            : reading.file == File::Found::old ? L"状態ファイルは、OBS の起動より前のものです"
            : L"状態ファイルがありません");
    }
    if (!reading.profile.empty()) group.label(L"プロファイル: " + wide(reading.profile));
    if (!reading.scenes.empty()) group.label(L"シーン: " + wide(reading.scenes));
    return view;
}
}

int main() {
    Watch watch;
    bool widget = false, panel = false;
    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) { watch.folder(host.dataFolder); };
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"OBS", L"obs");
        return items;
    };
    plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) {
        watch.choose(values.text(L"status-file"));
    }});
    plugin.panel = [&](std::wstring_view) { return draw(watch.reading(), true); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) { return draw(watch.reading(), false); };
    plugin.panelState = [&](std::wstring_view, bool open) {
        panel = open;
        watch.show(panel || widget);
    };
    plugin.widgetState = [&](std::wstring_view, bool shown) {
        widget = shown;
        watch.show(panel || widget);
    };
    return luardex::run(plugin);
}
