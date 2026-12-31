#pragma once
// Which layout profile is in effect, and why. No Windows headers: the app reads the situation and passes it in.
#include "services/layout_profile.h"

#include <array>
#include <cstdint>
#include <optional>

namespace dx {
// As the control centre lists them.
inline constexpr std::array<LayoutMode,layoutNames.size()> sceneOrder{LayoutMode::regular,LayoutMode::work,
    LayoutMode::game,LayoutMode::presentation,LayoutMode::battery,LayoutMode::simple};

enum class SceneReason { standard, battery, base, app, presentation, manual };

struct SceneInputs {
    std::optional<LayoutMode> manual; // Locked by the user: nothing else counts.
    bool presentation{};
    std::optional<LayoutMode> app;    // Of the rule for the app in front.
    bool battery{};                   // On battery, or Windows saves power.
    LayoutMode base{};                // The default profile of the settings.
};
struct SceneDecision {
    LayoutMode mode{};
    SceneReason reason{};
    bool operator==(const SceneDecision&) const=default;
};
// A default profile other than the regular one was chosen by the user, so running on battery does not replace it.
constexpr SceneDecision evaluateScene(const SceneInputs& in) {
    if(in.manual)return {*in.manual,SceneReason::manual};
    if(in.presentation)return {LayoutMode::presentation,SceneReason::presentation};
    if(in.app)return {*in.app,SceneReason::app};
    if(in.base!=LayoutMode::regular)return {in.base,SceneReason::base};
    if(in.battery)return {LayoutMode::battery,SceneReason::battery};
    return {};
}

struct SceneTransition {
    LayoutMode from{},to{};
    SceneReason reason{};
    bool changed() const { return from!=to; }
};
// What the user does (a lock, another app in front, a setting) takes effect at once. What only the state of Windows
// tells has to stay the same for a moment, so that a loose plug does not switch everything back and forth.
class SceneSwitch {
public:
    static constexpr std::uint64_t settleMs=900; // Less than the second between two looks.
    LayoutMode mode() const { return now_.mode; }
    SceneTransition update(SceneDecision wanted,std::uint64_t now) {
        const auto from=now_.mode;
        if(wanted.mode!=from&&byState(wanted.reason)&&byState(now_.reason)){
            if(!waiting_||waiting_->mode!=wanted.mode){waiting_=wanted;since_=now;}
            if(now-since_<settleMs)return {from,from,now_.reason};
        }
        waiting_.reset();
        now_=wanted;
        return {from,wanted.mode,wanted.reason};
    }
private:
    static constexpr bool byState(SceneReason reason) {
        return reason==SceneReason::standard||reason==SceneReason::battery||reason==SceneReason::presentation;
    }
    SceneDecision now_{};
    std::optional<SceneDecision> waiting_;
    std::uint64_t since_{};
};
}
