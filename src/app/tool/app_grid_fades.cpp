#include "app/app.h"

// What fades in the launcher: the levels of its controls, the old content of the list, and the scroll bar.
namespace dx {
bool App::gridMotionEnabled() const {
    return animationsEnabled()&&cfg.launcherMotion&&!safe&&!cfg.saver&&!remoteStill();
}

// The level of a control on the way to target. Without motion it is the target itself.
double App::launcherLevel(HWND control,double target) {
    if(!gridMotionEnabled()){launcherUi.fades.erase(control);return target;}
    auto found=launcherUi.fades.find(control);
    if(found==launcherUi.fades.end()){
        if(target==launcher::restLevel)return target;
        found=launcherUi.fades.emplace(control,ControlFade{}).first;
    }
    auto& fade=found->second;
    if(fade.target!=target){
        if(fade.level==fade.target)fade.last=std::chrono::steady_clock::now();
        fade.target=target;
        scheduleFrame();
        if(!frameArmed){launcherUi.fades.erase(found);return target;}
    }
    return fade.level;
}

void App::repaintLauncherControl(HWND control) {
    if(control!=find){InvalidateRect(control,nullptr,FALSE);return;}
    const auto field=launcherChrome().field; // The window draws the surface around the edit control.
    InvalidateRect(tool,&field,FALSE);
}

// Keeps the list as it looks now on top of it, to fade out once the new one is painted. A second change
// while it fades keeps what is on screen, so nothing jumps back.
void App::beginGridFade() {
    // On the whole screen the content changes with pictures on the stage (launcher_screen_motion.cpp).
    if(launcherScreen()){endGridFade();return;}
    if(!launcherUi.gridViewport||toolClosing||launcherUi.started||!IsWindowVisible(launcherUi.gridViewport)||!gridMotionEnabled()){
        endGridFade();return;
    }
    if(!launcherUi.gridFade.capture(launcherUi.gridViewport,0)||!launcherUi.gridFade.show(1)){
        static bool reported;
        if(!std::exchange(reported,true))log(L"Launcher transition image unavailable; changing directly");
        endGridFade();return;
    }
    launcherUi.gridFadeStarted.reset();
    scheduleFrame();
    if(!frameArmed)endGridFade();
}

void App::endGridFade() {
    launcherUi.gridFade.reset();
    launcherUi.gridFadeStarted.reset();
}

void App::showGridBar() {
    if(!launcherUi.gridScroll)return;
    KillTimer(bar,gridBarTimer);
    // Where the timer cannot be set the bar stays, which is how it was before it learned to hide.
    if(!launcherUi.gridBarStays&&!launcherUi.gridScrollHover&&launcherUi.gridThumbGrab<0)SetTimer(bar,gridBarTimer,launcher::scrollBarHoldMs,nullptr);
    fadeGridBar(1);
}

void App::fadeGridBar(double target) {
    if(!launcherUi.gridScroll)return;
    if(launcherUi.gridBarLevel==launcherUi.gridBarTarget)launcherUi.gridBarFrame=std::chrono::steady_clock::now();
    launcherUi.gridBarTarget=target;
    if(launcherUi.gridBarLevel==target)return;
    if(gridMotionEnabled()){
        scheduleFrame();
        if(frameArmed)return;
    }
    launcherUi.gridBarLevel=target;
    InvalidateRect(launcherUi.gridScroll,nullptr,FALSE);
}

bool App::launcherFading() const {
    return screenMoving()||launcherUi.gridFade.active()||launcherUi.gridBarLevel!=launcherUi.gridBarTarget||
        std::any_of(launcherUi.fades.begin(),launcherUi.fades.end(),
            [](const auto& entry){return entry.second.level!=entry.second.target;});
}

void App::animateLauncherFades() {
    if(!tool||toolType==Tool::settings)return;
    animateScreenMotion();
    const auto now=std::chrono::steady_clock::now();
    const double speed=motionSpeed*cfg.launcherSpeed/100.;
    for(auto entry=launcherUi.fades.begin();entry!=launcherUi.fades.end();){
        auto& fade=entry->second;
        if(fade.level!=fade.target){
            const std::chrono::duration<double,std::milli> age=now-std::exchange(fade.last,now);
            fade.level=launcher::approach(fade.level,fade.target,age.count()*speed);
            repaintLauncherControl(entry->first);
        }
        if(fade.level==launcher::restLevel&&fade.target==launcher::restLevel)entry=launcherUi.fades.erase(entry);
        else ++entry;
    }
    if(launcherUi.gridBarLevel!=launcherUi.gridBarTarget){
        const std::chrono::duration<double,std::milli> age=now-std::exchange(launcherUi.gridBarFrame,now);
        launcherUi.gridBarLevel=launcher::fadeBar(launcherUi.gridBarLevel,launcherUi.gridBarTarget,age.count()*speed);
        if(launcherUi.gridScroll)InvalidateRect(launcherUi.gridScroll,nullptr,FALSE);
    }
    if(!launcherUi.gridFade.active())return;
    if(!launcherUi.gridFadeStarted){
        // The new list is painted under the image before any of it shows through.
        RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        GdiFlush();
        launcherUi.gridFadeStarted=std::chrono::steady_clock::now();
        launcherUi.gridFadeOffset=launcherUi.gridOffset;
        return;
    }
    const std::chrono::duration<double,std::milli> age=now-*launcherUi.gridFadeStarted;
    const double progress=age.count()*speed/launcher::contentMs;
    // A list that scrolls on would move under a picture that stays.
    if(progress>=1||launcherUi.gridOffset!=launcherUi.gridFadeOffset||!launcherUi.gridFade.show(1-ui::ease(progress)))endGridFade();
}

// Where no further frame can be asked for, everything takes its final look at once.
void App::finishLauncherFades() {
    // This is also where every frame ends after which nothing moves any more. Pages that a hand holds need no
    // frame: they follow the mouse and stay. Stopped here, a drag lost its pictures as soon as anything else
    // in the app, the fade of a button under the pointer for one, had finished moving.
    if(launcherUi.screenPress.dragging){launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();}
    else stopScreenMotion(true);
    for(auto& [control,fade]:launcherUi.fades){
        if(fade.level==fade.target)continue;
        fade.level=fade.target;
        repaintLauncherControl(control);
    }
    if(launcherUi.gridBarLevel!=launcherUi.gridBarTarget){
        launcherUi.gridBarLevel=launcherUi.gridBarTarget;
        if(launcherUi.gridScroll)InvalidateRect(launcherUi.gridScroll,nullptr,FALSE);
    }
    endGridFade();
}

void App::stopLauncherFades() {
    stopScreenMotion(false);
    launcherUi.fades.clear();
    endGridFade();
    KillTimer(bar,gridBarTimer);
    launcherUi.gridBarLevel=launcherUi.gridBarTarget=0;
}
}
