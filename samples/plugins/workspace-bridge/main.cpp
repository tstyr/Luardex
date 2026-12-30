// Shows the workspaces of GlazeWM or komorebi in a panel under a top bar button. Nothing is changed: the window
// manager's own program is only asked what there is, and only while the panel is open. Nothing is asked of, or
// started for, a window manager that does not run.
#include "command.h"
#include "luardex_data.h"
#include "luardex_refresher.h"
#include "state.h"

namespace {
using workspaces::Provider;

static_assert(workspaces::nameUnits <= luardex::wire::textUnits);

std::wstring wide(std::u16string_view text) { return std::wstring(text.begin(), text.end()); }

struct Reading {
    enum class Status { checking, absent, noCommand, failed, ready };
    Status status = Status::checking;
    Provider provider = Provider::komorebi;
    workspaces::State state;
    bool operator==(const Reading&) const = default;
};

const wchar_t* named(Provider provider) { return provider == Provider::komorebi ? L"komorebi" : L"GlazeWM"; }
const wchar_t* command(Provider provider) { return provider == Provider::komorebi ? L"komorebic.exe" : L"glazewm.exe"; }

Reading read(const std::wstring& setting) {
    Reading reading;
    const std::u16string chosen(setting.begin(), setting.end());
    const auto provider = workspaces::choose(chosen, !bridge::runningPrograms(L"glazewm.exe").empty(),
        !bridge::runningPrograms(L"komorebi.exe").empty());
    if (!provider) {
        reading.status = Reading::Status::absent;
        return reading;
    }
    reading.provider = *provider;
    const auto program = bridge::findProgram(command(*provider));
    if (!program) {
        reading.status = Reading::Status::noCommand;
        return reading;
    }
    // Fixed arguments. GlazeWM without any would start the window manager itself.
    const auto printed = bridge::runProgram(*program,
        *provider == Provider::komorebi ? L"state" : L"query workspaces", 1500, 2 * 1024 * 1024);
    reading.status = Reading::Status::failed;
    if (printed.end != bridge::Printed::End::done || printed.exitCode != 0) return reading;
    auto parsed = workspaces::parseState(*provider, printed.output);
    if (parsed.problem != workspaces::Problem::none) return reading;
    reading.status = Reading::Status::ready;
    reading.state = std::move(parsed.state);
    return reading;
}

class Watch {
public:
    void choose(const std::wstring& setting) {
        const std::lock_guard lock(mutex_);
        if (setting == setting_) return;
        setting_ = setting;
        reading_ = {};
    }
    void show(bool visible) {
        if (visible == timer_.running()) return;
        if (!visible) {
            timer_.stop();
            return;
        }
        // Every 2 seconds while there is something to read, and every 10 while there is not.
        timer_.start([this] {
            const std::lock_guard lock(mutex_);
            return std::chrono::milliseconds(reading_.status == Reading::Status::ready ? 2000 : 10000);
        }, [this] { sample(); }, true);
    }
    Reading reading() const {
        const std::lock_guard lock(mutex_);
        return reading_;
    }

private:
    void sample() {
        std::wstring setting;
        {
            const std::lock_guard lock(mutex_);
            setting = setting_;
        }
        auto now = read(setting);
        {
            const std::lock_guard lock(mutex_);
            if (setting != setting_ || now == reading_) return;
            reading_ = std::move(now);
        }
        luardex::invalidate();
    }
    mutable std::mutex mutex_;
    std::wstring setting_ = L"auto";
    Reading reading_;
    luardex::Refresher timer_; // Last: it ends before what it uses.
};

luardex::View draw(const Reading& reading) {
    luardex::View view;
    auto group = view.group(L"ワークスペース");
    if (reading.status == Reading::Status::checking) {
        group.label(L"確認しています");
    } else if (reading.status == Reading::Status::absent) {
        group.text(L"GlazeWM も komorebi も見つかりません");
        group.label(L"選んだウィンドウマネージャーが動くと表示します");
    } else if (reading.status == Reading::Status::noCommand) {
        group.text(std::wstring(named(reading.provider)) + L" は動いています");
        group.label(std::wstring(command(reading.provider)) + L" が PATH にないため読めません");
    } else if (reading.status == Reading::Status::failed) {
        group.text(std::wstring(named(reading.provider)) + L" から読み取れませんでした");
        group.label(L"しばらくして、もう一度確かめます");
    } else {
        group.label(std::wstring(named(reading.provider)) + L"（読み取りのみ）");
        if (reading.state.paused) group.badge(L"一時停止中", L"warning");
        size_t monitor = static_cast<size_t>(-1);
        for (const auto& space : reading.state.list) {
            if (reading.state.monitors > 1 && space.monitor != monitor) {
                monitor = space.monitor;
                group.label(L"モニター " + std::to_wstring(monitor + 1));
            }
            std::wstring line = space.focused ? L"● " : space.displayed ? L"○ " : L"　 ";
            line += wide(space.name) + L"　" + std::to_wstring(space.windows) + L" 個";
            if (space.focused) line += L"（使用中）";
            else if (space.displayed) line += L"（表示中）";
            group.text(line, space.focused ? L"strong" : L"body");
        }
        if (reading.state.list.empty()) group.label(L"ワークスペースがありません");
        if (reading.state.left) group.label(L"ほか " + std::to_wstring(reading.state.left) + L" 個");
    }
    return view;
}
}

int main() {
    Watch watch;
    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.panelButton(L"open", L"ワークスペース", L"workspaces");
        return items;
    };
    plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) {
        watch.choose(values.text(L"provider", L"auto"));
    }});
    plugin.panel = [&](std::wstring_view) { return draw(watch.reading()); };
    plugin.panelState = [&](std::wstring_view, bool open) { watch.show(open); };
    return luardex::run(plugin);
}
