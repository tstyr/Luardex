// The card that sums up what came while Windows was locked. It stands where a new notice does and, like one, never
// takes the keyboard. Nothing watches the input: the lock and the unlock of the session are the two ends.
#include "app/app.h"

namespace dx {
namespace {
constexpr int cardWide=328,cardHead=46,cardLine=42,cardFoot=52,cardSide=16;
constexpr UINT welcomeSoonMs=1200; // The desktop is there, and the first read of the notices is over.
}

void App::wentAway() {
    if(awayUi.gone)return;
    awayUi.gone=true;
    awayUi.absence={noticeNow100ns(),ticks(),0};
    awayUi.lateUntil=0;
    KillTimer(bar,welcomeTimer);
    if(awayUi.card)setPanel(Panel::closed);
}

void App::cameBack() {
    if(!std::exchange(awayUi.gone,false))return;
    awayUi.absence.away=ticks()-awayUi.absence.sinceTicks;
    awayUi.returned=noticeNow100ns();
    if(!cfg.welcomeBack||safe||exiting||awayUi.absence.away<welcomeAfter)return;
    awayUi.lateUntil=ticks()+welcomeLate;
    if(services&&noticePolling)services->pollNotifications(false); // They were read less often behind the lock.
    SetTimer(bar,welcomeTimer,welcomeSoonMs,nullptr);
}

// For notices that came behind the lock and are only read now, and for more of them while the card is there.
bool App::welcomeTakes(const std::vector<NoticeKey>& arrived) {
    if(arrived.empty())return false;
    const bool shown=awayUi.card&&panel==Panel::fresh&&requestedPanel==Panel::fresh;
    const bool late=ticks()<awayUi.lateUntil&&std::any_of(arrived.begin(),arrived.end(),
        [&](const NoticeKey& key){return key.second>=awayUi.absence.since&&key.second<=awayUi.returned;});
    return (shown||late)&&showWelcome();
}

// False when there is nothing to say, or this is no time for it: another panel, a game, a scene without banners.
bool App::showWelcome() {
    const auto free=[](Panel value){return value==Panel::closed||value==Panel::fresh;};
    if(!cfg.welcomeBack||locked||full||!free(panel)||!free(requestedPanel)||layoutProfile(activeLayout).quiet)return false;
    const bool notices=cfg.showNotifications&&noticeMode(snapshot)==NoticeMode::list;
    auto card=welcomeCard(awayUi.absence,notices?snapshot.notices:std::vector<Notice>{},cfg.quietNotices,liveUi.tasks.items());
    if(card.lines.empty())return false;
    if(!safe){showPrivacyShield(lookForCapture());syncWidgetShield();} // As for a banner: names must not show even for a moment.
    banner={};
    bannerOwn=false;
    bannerArrival={};
    awayUi.card=std::move(card);
    noticeUntil=ticks()+welcomeShown;
    showFreshPanel();
    return true;
}

// The same panel holds a notice or the card, and what was there before can still be fading out.
void App::showFreshPanel() {
    const bool there=panel==Panel::fresh;
    setPanel(Panel::fresh);
    if(!there||panel!=Panel::fresh)return;
    nameFreshPanel();
    panelWidgets();
    layoutDropdown();
    InvalidateRect(dropdown,nullptr,FALSE);
}

void App::nameFreshPanel() {
    SetWindowTextW(dropdown,uiText(awayUi.card?L"Luardex おかえりなさい":L"Luardex 新しい通知").c_str());
}

SIZE App::freshPanelSize() const {
    if(!awayUi.card)return {328,94};
    return {cardWide,cardHead+cardLine*static_cast<int>(awayUi.card->lines.size())+cardFoot};
}

void App::welcomeWidgets() {
    if(!awayUi.card)return;
    const bool notices=awayUi.card->has(WelcomeLine::Kind::notices),tasks=awayUi.card->tasks();
    const int top=static_cast<int>(freshPanelSize().cy)-cardFoot+6,all=cardWide-2*cardSide,gap=8;
    const int wide=notices&&tasks?(all-gap)/2:all;
    if(notices)panelChildren.push_back(button(dropdown,L"通知を見る",detail+welcomeNotices,cardSide,top,wide,34));
    if(tasks)panelChildren.push_back(button(dropdown,L"作業を見る",detail+welcomeTasks,cardSide+(notices?wide+gap:0),top,wide,34));
}

void App::drawWelcome(HDC dc) {
    const auto c=palette();
    const bool english=cfg.englishInterface,shielded=widgetShieldOn();
    const auto line=[&](std::wstring_view value,int left,int y,int right,int high,HFONT face,COLORREF color,UINT flags=0){
        ui::label(dc,value,dropdownContent({left,p(y),right,p(y+high)}),face,color,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX|flags);
    };
    const int right=static_cast<int>(width(dropdownVisual.bounds))-p(cardSide);
    const auto away=welcomeAway(awayUi.card->away,english);
    const int count=ui::textWidth(away,smallFont)+1;
    line(uiText(L"おかえりなさい"),p(cardSide),12,right-count-p(ui::space::s),26,bold,c.text);
    line(away,right-count,12,right,26,smallFont,c.quiet,DT_RIGHT);
    int y=cardHead;
    for(const auto& each:awayUi.card->lines){
        const auto glyph=each.kind==WelcomeLine::Kind::failed?ui::Glyph::info:each.kind==WelcomeLine::Kind::done?ui::Glyph::check:
            each.kind==WelcomeLine::Kind::waiting?ui::Glyph::play:ui::Glyph::bell;
        const bool calls=each.kind==WelcomeLine::Kind::waiting;
        const RECT sign=dropdownContent({p(cardSide),p(y+12),p(cardSide+18),p(y+30)});
        paintOnDropdown(dc,sign,sign,[&](HDC out,RECT r){ui::icon(out,glyph,r,calls?c.accent:c.quiet);});
        const auto below=shielded?std::wstring{}:welcomeDetail(each,english);
        const int left=p(cardSide+30);
        line(welcomeTitle(each,english),left,below.empty()?y:y+2,right,below.empty()?cardLine:20,font,c.text);
        if(!below.empty())line(below,left,y+21,right,18,smallFont,c.quiet);
        y+=cardLine;
    }
}

void App::welcomePressed(int id) {
    awayUi.lateUntil=0; // It has been seen.
    if(id==welcomeTasks)setPanel(Panel::control,0,ControlPage::activity);
    else setPanel(Panel::notice);
}
} // namespace dx
