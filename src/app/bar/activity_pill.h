#pragma once
// What the pill of a running task shows on the top bar, and when it has to be measured or only drawn again.
// Standard library only: tests/portable builds it.
#include <algorithm>
#include <optional>
#include <string>

namespace dx {
// Without a label there is nothing to show; without a percentage only the label is shown.
struct ActivityPill {
    std::wstring label;
    std::optional<int> percent;
    bool operator==(const ActivityPill&) const=default;
};
inline bool activityShown(const ActivityPill& pill) {return !pill.label.empty();}
inline std::optional<int> activityPercent(const ActivityPill& pill) {
    return pill.percent?std::optional(std::clamp(*pill.percent,0,100)):std::nullopt;
}
inline std::wstring activityText(const ActivityPill& pill) {
    const auto percent=activityPercent(pill);
    return percent?pill.label+L" "+std::to_wstring(*percent)+L"%":pill.label;
}
// The text that its width is made for: progress must not move the rest of the bar.
inline std::wstring activityWidestText(const ActivityPill& pill) {return pill.percent?pill.label+L" 100%":pill.label;}
// The width in DIP for a text of that width. Steps of 8, as for the items of plugins.
constexpr int activitySpan(int textWidth) {return std::clamp((textWidth+16+7)/8*8,48,168);}

enum class ActivityChange { none, repaint, layout };
inline ActivityChange activityChange(const ActivityPill& before,const ActivityPill& after) {
    if(!activityShown(before)&&!activityShown(after))return ActivityChange::none;
    if(before.label!=after.label||before.percent.has_value()!=after.percent.has_value())return ActivityChange::layout;
    return activityPercent(before)==activityPercent(after)?ActivityChange::none:ActivityChange::repaint;
}
} // namespace dx
