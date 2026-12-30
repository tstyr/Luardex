// The rules of the pills on the top bar: the privacy shield, the microphone in use and a running task.
#include "app/bar/activity_pill.h"
#include "services/mic_monitor.h"
#include "services/privacy_shield.h"
#include <cstdio>

using namespace dx;
namespace {
int checks{},failures{};
void check(bool passed,const char* what) {
    ++checks;
    if(passed)return;
    ++failures;
    std::printf("FAILED: %s\n",what);
}

void captureApps() {
    const auto& usual=defaultCaptureApps();
    for(const auto* name:{L"obs64.exe",L"obs32.exe",L"ShareX.exe",L"Discord.exe",L"Teams.exe",L"ms-teams.exe",L"Zoom.exe",
        L"Webex.exe",L"CiscoCollabHost.exe"})check(findCaptureApp(name,usual)!=nullptr,"a program of the usual list is known");
    check(findCaptureApp(L"OBS64.EXE",usual)&&findCaptureApp(L"sharex.exe",usual),"upper and lower case are the same");
    check(findCaptureApp(L"C:\\Program Files\\obs-studio\\bin\\64bit\\obs64.exe",usual)!=nullptr,"a path is matched by its file name");
    check(findCaptureApp(L"D:/tools/ShareX.exe",usual)!=nullptr,"either slash separates folders");
    for(const auto* name:{L"",L"obs64",L"obs64.exe.bak",L"myobs64.exe",L"notepad.exe",L"C:\\obs64.exe\\notepad.exe",L"C:\\obs64.exe\\"})
        check(!findCaptureApp(name,usual),"other programs are not matched");
    check(exeName(L"a\\b.exe")==L"b.exe"&&exeName(L"b.exe")==L"b.exe"&&exeName(L"a\\").empty(),"the file name of a path");

    check(captureDetected({L"notepad.exe",L"OBS64.exe"},{},usual),"a recorder that runs is found");
    check(!captureDetected({L"notepad.exe"},{},usual)&&!captureDetected({},{},usual),"nothing is found without one");
    check(!captureDetected({L"Discord.exe"},{},usual),"Discord in the background does not count");
    check(captureDetected({L"Discord.exe"},{L"discord.exe"},usual),"Discord in a call counts");
    check(!captureDetected({L"Discord.exe"},{L"chrome.exe"},usual),"the call of another program does not count for it");
    check(!captureDetected({},{L"obs64.exe"},usual),"only a program that runs is found");

    const std::vector<CaptureApp> own{{L"Recorder.exe"},{L"Talk.exe",true}};
    check(captureDetected({L"recorder.exe"},{},own)&&!captureDetected({L"obs64.exe"},{},own),"a list of one's own replaces the usual one");
    check(!captureDetected({L"talk.exe"},{},own)&&captureDetected({L"talk.exe"},{L"TALK.EXE"},own),"its entries can wait for the microphone");
    check(!captureDetected({L"obs64.exe"},{},{}),"an empty list finds nothing");
}

void shield() {
    using enum ShieldMode;
    const auto active=[](ShieldMode mode,bool detected){return PrivacyShield{mode,detected}.active();};
    check(!active(automatic,false)&&active(automatic,true),"automatic follows what was found");
    check(active(forceOn,false)&&active(forceOn,true),"on by hand wins");
    check(!active(forceOff,false)&&!active(forceOff,true),"off by hand wins");

    PrivacyShield one;
    check(!one.shown(),"at rest there is no pill");
    one.toggle();
    check(one.mode==forceOn&&one.active()&&one.shown(),"a press switches it on");
    one.found(false);
    check(one.mode==forceOn,"finding nothing does not end that");
    one.toggle();
    check(one==PrivacyShield{},"the next press goes back to automatic");
    one.found(true);
    check(one.active()&&one.shown()&&one.mode==automatic,"a recorder switches it on by itself");
    one.toggle();
    check(one.mode==forceOff&&!one.active()&&one.shown(),"a press switches it off and leaves the pill");
    one.found(true);
    check(!one.active(),"it stays off during this recording");
    one.toggle();
    check(one.mode==automatic&&one.active(),"and can be switched on again");
    one.toggle();
    one.found(false);
    check(one==PrivacyShield{},"the end of the recording ends the exception");
    one.found(true);
    check(one.active(),"the next recording is hidden from again");
    one.set(true);
    check(one.mode==automatic,"asking for what is there changes nothing");
    one={forceOn,true};
    one.toggle();
    check(!one.active(),"a press always changes what is hidden");
}

void privateThings() {
    check(!effectiveHideNoticeText(false,false)&&effectiveHideNoticeText(true,false)&&effectiveHideNoticeText(false,true)&&
        effectiveHideNoticeText(true,true),"the setting or the shield hides the text");
    for(const auto* id:{L"notes",L"todo",L"calendar",L"github",L"Notes",L"io.github.luardex.notes",L"io.github.luardex.todo",
        L"io.github.luardex.calendar",L"io.github.luardex.github",L"com.example.team-notes",L"example.todo_list"})
        check(isPrivateWidgetId(id),"a private widget is known");
    for(const auto* id:{L"",L"clock",L"weather",L"io.github.luardex.clock",L"io.github.luardex.gpu-monitor",L"notesmith",L"notes.clock"})
        check(!isPrivateWidgetId(id),"other widgets are not private");
    check(isPrivateWidgetId(L"clock",true)&&isPrivateWidgetId(L"",true),"any widget can be marked");
}

void microphone() {
    const MicApp talk{L"40",L"Talk",L"Talk.exe",false},game{L"50",L"Game",L"Game.exe",false};
    auto mutedTalk=talk;mutedTalk.muted=true;
    const MicSnapshot idle{true,0,true,false,false,{}};
    auto call=idle;call.activeApps={talk};
    check(!micInUse(idle)&&!micShown(idle)&&!micMuted(idle),"an unused microphone shows nothing");
    check(micInUse(call)&&micShown(call)&&!micMuted(call),"an app that records is shown");
    auto silent=call;silent.defaultMuted=true;
    check(micMuted(silent)&&micShown(silent),"a muted microphone in use is shown as muted");
    auto away=idle;away.defaultMuted=true;
    check(!micShown(away),"one that was muted elsewhere is not shown while nobody uses it");
    away.mutedHere=true;
    check(micShown(away)&&micMuted(away),"one that was muted from here stays in sight after the call");
    auto quiet=call;quiet.activeApps={mutedTalk};
    check(micMuted(quiet),"an app that is muted hears nothing");
    auto both=quiet;both.activeApps.push_back(game);
    check(!micMuted(both),"one app that hears is enough");

    using Keys=std::vector<std::wstring>;
    check(micToggleKeys(call)==Keys{L""}&&micToggleKeys(silent)==Keys{L""}&&micToggleKeys(away)==Keys{L""}&&
        micToggleKeys(both)==Keys{L""},"a press goes to the microphone");
    check(micToggleKeys(quiet)==Keys{L"40"},"or to the apps where only they are muted");

    check(!micChange(call,call)&&!micChange(idle,idle),"the same twice is no change");
    auto change=micChange(idle,call);
    check(change.visibility&&change.apps&&!change.muting,"a call begins");
    change=micChange(call,silent);
    check(change.muting&&!change.visibility&&!change.apps,"it is muted");
    change=micChange(call,quiet);
    check(change.muting&&!change.apps,"or its app is");
    change=micChange(quiet,both);
    check(change.apps&&change.muting&&!change.visibility,"another app joins");
    change=micChange(silent,away);
    check(change.apps&&!change.visibility&&!change.muting,"the call ends and the pill stays");
    change=micChange(MicSnapshot{},idle);
    check(!change,"the first reading of an unused microphone is no change to see");
}

void task() {
    const auto percent=[](std::optional<int> value){return activityPercent({L"更新",value});};
    check(percent(-5)==0&&percent(0)==0&&percent(42)==42&&percent(100)==100&&percent(250)==100,"progress stays between 0 and 100");
    check(!percent({}),"a task may have no progress");
    check(!activityShown({})&&!activityShown({L"",50})&&activityShown({L"更新",{}})&&activityShown({L"更新",0})&&
        activityShown({L"更新",100}),"a task is shown from its beginning until it is taken away");
    check(activityText({L"更新",142})==L"更新 100%"&&activityText({L"更新",{}})==L"更新","the text");
    check(activityWidestText({L"更新",3})==L"更新 100%"&&activityWidestText({L"更新",{}})==L"更新","its room does not depend on the progress");
    check(activitySpan(0)==48&&activitySpan(1000)==168&&activitySpan(60)%8==0&&activitySpan(60)>=76,"the width");

    using enum ActivityChange;
    check(activityChange({},{})==none&&activityChange({},{L"",50})==none,"nothing to show changes nothing");
    check(activityChange({},{L"更新",0})==layout&&activityChange({L"更新",100},{})==layout,"it comes and goes");
    check(activityChange({L"更新",10},{L"更新",11})==repaint,"progress only draws again");
    check(activityChange({L"更新",10},{L"更新",10})==none&&activityChange({L"更新",100},{L"更新",130})==none,"the same progress does nothing");
    check(activityChange({L"更新",10},{L"保存",10})==layout&&activityChange({L"更新",{}},{L"更新",0})==layout,"another text is measured");
}
}

int main() {
    captureApps();
    shield();
    privateThings();
    microphone();
    task();
    std::printf("%d checks, %d failed\n",checks,failures);
    return failures?1:0;
}
