// The tasks that other programs tell of with --activity (docs/live-activity.md): how they arrive, the pill made of
// them, and the page of the control panel that lists them. Nothing of them is saved or logged.
#include "app/app.h"
#include "app/panels/activity_rows.h"

namespace dx {
namespace {
constexpr size_t waitingMost=64; // Messages that have arrived and not been taken in.
}

// Sent by another process, so this can run in the middle of anything that lets such messages in: only kept here.
bool App::receiveActivity(const COPYDATASTRUCT& data) {
    if(exiting||safe||data.dwData!=activityMessage||!data.lpData||data.cbData%sizeof(wchar_t)||
        data.cbData>(activityNameMost+2)*sizeof(wchar_t)||liveUi.arrived.size()>=waitingMost)return false;
    std::wstring packed(data.cbData/sizeof(wchar_t),L'\0');
    std::memcpy(packed.data(),data.lpData,data.cbData);
    auto update=unpackActivity(packed);
    if(!update)return false;
    liveUi.arrived.push_back(std::move(*update));
    return liveUi.arrived.size()>1||PostMessageW(bar,activityArrived,0,0)!=FALSE;
}

void App::takeActivities() {
    bool full=false;
    for(const auto& update:std::exchange(liveUi.arrived,{}))full=!liveUi.tasks.set(activityCommandSource,update,ticks())||full;
    if(full)log(L"A task was left out: too many are shown"); // Without its name.
    activityChanged();
}

// What Luardex does itself. One at a time; an empty one ends it.
void App::setActivity(ActivityPill next) {
    liveUi.tasks.removeSource({});
    if(activityShown(next))liveUi.tasks.set({},{std::move(next.label),next.percent},ticks());
    activityChanged();
}

ActivityPill App::activityPillNow() const {
    const auto now=ticks();
    const auto* item=liveUi.tasks.shown(now);
    if(!item)return {};
    auto name=widgetShieldOn()&&!item->source.empty()?uiText(L"作業"):item->name;
    if(item->state==ActivityState::running)return {std::move(name),item->percent};
    return {uiText(activityWord(item->state))+L" · "+name,{}}; // First what it is: the end of a long name is cut off.
}

// The pill, the page if it is open, and the one timer that either needs follow the list.
void App::activityChanged() {
    if(exiting)return;
    liveUi.tasks.expire(ticks());
    auto next=activityPillNow();
    const auto* item=liveUi.tasks.shown(ticks());
    const auto tone=item?item->state:ActivityState::running;
    auto change=activityChange(liveUi.activity,next);
    if(change==ActivityChange::none&&tone!=liveUi.activityTone)change=ActivityChange::repaint;
    liveUi.activity=std::move(next);
    liveUi.activityTone=tone;
    if(change!=ActivityChange::none)refreshLiveButton(activityPill,change==ActivityChange::layout);
    if(const auto wait=liveUi.tasks.next(ticks()))SetTimer(bar,activityTimer,static_cast<UINT>(std::max<ULONGLONG>(*wait,50)),nullptr);
    else KillTimer(bar,activityTimer);
    showActivities();
}

void App::showActivities() {
    if(!activityPage()||!listPane.window)return;
    const auto& items=liveUi.tasks.items();
    if(const auto clear=GetDlgItem(dropdown,detail+listRefresh)){
        const bool over=std::any_of(items.begin(),items.end(),[](const auto& item){return activityOver(item.state);});
        if(!over&&GetFocus()==clear)SetFocus(dropdown);
        ShowWindow(clear,over?SW_SHOWNA:SW_HIDE);
    }
    showList(activityRows(liveUi.tasks,ticks(),widgetShieldOn()),L"進行中の作業はありません");
}

void App::activityPressed(const ListRow& pressed) {
    for(const auto& item:liveUi.tasks.items())if(activityRowKey(item)==pressed.key){
        const auto source=item.source,name=item.name; // The entry goes.
        liveUi.tasks.remove(source,name);
        break;
    }
    activityChanged();
}

void App::clearEndedActivities() {
    liveUi.tasks.removeOver();
    activityChanged();
}
} // namespace dx
