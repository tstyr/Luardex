// The model behind the mixer, against outputs and apps that exist only here (AudioFakes.h), and the list it
// shows. "--devices" prints what this PC really has, without names.
#include "AudioFakes.h"
#include "app/panels/mixer_layout.h"
#include "services/audio_mixer.h"
#include <atomic>
#include <cstdio>
#include <new>
#include <stdexcept>

using namespace dx;
namespace {
int failures{};
void check(bool passed,const char* what) {
    if(passed)return;
    ++failures;
    std::printf("FAILED: %s\n",what);
}
template<class F> bool within(F&& done,int ms=3000) {
    for(const auto end=GetTickCount64()+ms;GetTickCount64()<end;Sleep(2))if(done())return true;
    return done();
}
bool close(float a,float b){return std::abs(a-b)<.002f;}
const AudioDevice* output(const AudioSnapshot& audio,const std::wstring& id) {
    for(const auto& d:audio.devices)if(d.id==id)return &d;
    return nullptr;
}
const AudioApp* app(const AudioSnapshot& audio,const std::wstring& device,const std::wstring& name) {
    for(const auto& a:audio.apps)if(a.device==device&&a.name==name)return &a;
    return nullptr;
}

void model() {
    auto devices=fake::Make<fake::Devices>();
    auto desk=devices->plug(L"{desk}",L"デスクのスピーカー");
    auto head=devices->plug(L"{head}",L"ヘッドホン",Headphones);
    devices->choose(L"{head}");
    auto system=desk->play(L"",0,L"system",L"system|1");
    system->system=true;
    auto music=desk->play(L"音楽",40,L"music",L"music|1",.8f);
    auto browser=desk->play(L"ブラウザー",50,L"browser",L"browser|1",.6f);
    auto second=desk->play(L"ブラウザー",51,L"browser",L"browser|2",.4f); // Another process of the same program.
    auto elsewhere=head->play(L"音楽",40,L"music",L"music|3",.3f);        // The same process on another output.
    auto locked=head->play(L"変更不可",70,L"locked",L"locked|1");
    locked->locked=true;
    AudioMixer mixer;
    mixer.open(nullptr,0,{[&](ComPtr<IMMDeviceEnumerator>& out){return devices.As(&out);},{}});
    check(within([&]{return mixer.snapshot()->ready;}),"the outputs are read");
    auto audio=mixer.snapshot();
    check(audio->devices.size()==2&&audio->devices[0].id==L"{head}","the usual output comes first");
    check(audio->devices.size()==2&&audio->devices[0].isDefault&&!audio->devices[1].isDefault,"one output is the usual one");
    check(audio->devices[0].kind==AudioDeviceKind::headphones,"the kind of an output is known");
    check(audio->apps.size()==6,"every process on every output has a row");
    check(app(*audio,L"{desk}",L"システム サウンド")&&audio->apps.back().system,"system sounds come after the apps");
    const auto* refused=app(*audio,L"{head}",L"変更不可");
    check(refused&&!refused->adjustable,"an app that Windows does not let change is marked");
    const auto* a=app(*audio,L"{desk}",L"音楽");
    const auto* b=app(*audio,L"{head}",L"音楽");
    check(a&&b&&a->key()!=b->key(),"the same process on two outputs is told apart");
    if(!a||!b)return;
    const auto deskMusic=a->key(),headMusic=b->key();

    // Each app on its own.
    auto number=mixer.setVolume(L"{desk}",deskMusic,.25f);
    check(within([&]{return mixer.snapshot()->applied>=number;}),"a change is made");
    check(close(music->volume,.25f)&&close(elsewhere->volume,.3f)&&close(browser->volume,.6f)&&close(second->volume,.4f),
        "only that app on that output changes");
    check(close(app(*mixer.snapshot(),L"{desk}",L"音楽")->volume,.25f),"the snapshot shows it");
    number=mixer.setMuted(L"{head}",headMusic,true);
    check(within([&]{return mixer.snapshot()->applied>=number;})&&elsewhere->mute&&!music->mute,"muting concerns one app");
    number=mixer.setVolume(L"{desk}",{},.9f);
    check(within([&]{return mixer.snapshot()->applied>=number;})&&close(desk->volume,.9f)&&close(head->volume,.5f),
        "the volume of an output is its own");
    const int before=music->sets;
    for(int i=0;i<=1000;++i)number=mixer.setVolume(L"{desk}",deskMusic,i/1000.f);
    check(within([&]{return mixer.snapshot()->applied>=number;})&&close(music->volume,1),"a drag ends where it stopped");
    check(music->sets-before<=1001,"changes in between may be left out");
    std::printf("a drag of 1001 steps made %d changes\n",music->sets-before);
    // A refusal is read back, so that the row does not show a volume that is not there.
    number=mixer.setVolume(L"{head}",refused->key(),.1f);
    check(within([&]{return mixer.snapshot()->applied>=number;}),"a refused change is answered too");

    // Changes from elsewhere.
    browser->outside(.15f,true);
    check(within([&]{const auto* now=app(*mixer.snapshot(),L"{desk}",L"ブラウザー");return now&&close(now->volume,.15f)&&now->muted;}),
        "a change by another program is followed");
    desk->outside(.2f,true);
    check(within([&]{const auto* now=output(*mixer.snapshot(),L"{desk}");return now&&close(now->volume,.2f)&&now->muted;}),
        "so is one of the output");
    // Apps that come and go.
    auto game=desk->play(L"ゲーム",90,L"game",L"game|1");
    check(within([&]{return app(*mixer.snapshot(),L"{desk}",L"ゲーム")!=nullptr;}),"a new app appears");
    check(mixer.snapshot()->apps.back().system,"system sounds stay last");
    auto again=desk->play(L"ゲーム",90,L"game",L"game|2");
    Sleep(60);
    audio=mixer.snapshot();
    check(std::count_if(audio->apps.begin(),audio->apps.end(),[](const auto& x){return x.name==L"ゲーム";})==1,
        "two sounds of one session of a process are one row");
    number=mixer.setVolume(L"{desk}",app(*audio,L"{desk}",L"ゲーム")->key(),.5f);
    check(within([&]{return mixer.snapshot()->applied>=number;})&&close(game->volume,.5f)&&close(again->volume,.5f),"and change together");
    game->end();
    Sleep(60);
    check(app(*mixer.snapshot(),L"{desk}",L"ゲーム")!=nullptr,"the row stays for the sound that goes on");
    again->end();
    check(within([&]{return app(*mixer.snapshot(),L"{desk}",L"ゲーム")==nullptr;}),"and goes with the last one");
    // Outputs that come and go.
    devices->choose(L"{desk}");
    check(within([&]{const auto* now=output(*mixer.snapshot(),L"{desk}");return now&&now->isDefault;}),"the usual output changes");
    check(mixer.snapshot()->devices[0].id==L"{head}","without moving the list");
    devices->unplug(L"{head}");
    check(within([&]{return mixer.snapshot()->devices.size()==1;}),"an output that is unplugged goes");
    check(!app(*mixer.snapshot(),L"{head}",L"音楽")&&!elsewhere->listeners.count(),"with its apps and their listeners");
    number=mixer.setVolume(L"{head}",headMusic,.5f);
    check(within([&]{return mixer.snapshot()->applied>=number;}),"a change for something gone does no harm");
    auto monitor=devices->plug(L"{tv}",L"モニター",DigitalAudioDisplayDevice);
    check(within([&]{return output(*mixer.snapshot(),L"{tv}")!=nullptr;}),"a new output appears");
    devices->unplug(L"{desk}");devices->unplug(L"{tv}");
    check(within([&]{return mixer.snapshot()->devices.empty();})&&mixer.snapshot()->ready&&SUCCEEDED(mixer.snapshot()->status),
        "no output is a state of its own");
    devices->plug(L"{desk}",L"デスクのスピーカー");
    check(within([&]{return mixer.snapshot()->devices.size()==1;}),"and ends when one returns");
    mixer.close();
    check(within([&]{return !devices->listeners.count()&&!music->listeners.count()&&!desk->arrivals.count()&&!desk->listeners.count();}),
        "closing takes every listener back");
    check(!mixer.isOpen()&&!mixer.snapshot()->ready,"a closed mixer shows nothing");

    // Opened and closed at once, over and over.
    for(int i=0;i<50;++i){
        mixer.open(nullptr,0,{[&](ComPtr<IMMDeviceEnumerator>& out){return devices.As(&out);},{}});
        if(i%3==0)within([&]{return mixer.snapshot()->ready;});
        mixer.close();
    }
    check(within([&]{return !devices->listeners.count();}),"nothing is left after many openings");

    // An unresponsive shell may outlive the wait. Its snapshot must eventually be released.
    std::atomic<int> alive{};
    std::atomic<bool> loading{},go{};
    const auto icon=[&](const std::wstring&)->std::shared_ptr<const void>{
        loading=true;
        while(!go)Sleep(5);
        ++alive;
        return {new int,[&](const void* p){delete static_cast<const int*>(p);--alive;}};
    };
    check(mixer.finish(1000),"nothing is waited for when all have ended");
    auto last=devices->plug(L"{last}",L"出力");
    auto player=last->play(L"プレーヤー",GetCurrentProcessId(),L"player",L"player|1");
    mixer.open(nullptr,0,{[&](ComPtr<IMMDeviceEnumerator>& out){return devices.As(&out);},icon});
    check(within([&]{return loading.load();}),"an icon is asked for");
    check(!mixer.finish(50),"a loader that hangs does not hold the end for long");
    go=true;
    check(mixer.finish(5000)&&!alive,"the end waits for the icon and its release");

    mixer.open(nullptr,0,{[](ComPtr<IMMDeviceEnumerator>&){return E_ACCESSDENIED;},{}});
    check(within([&]{return mixer.snapshot()->ready;})&&mixer.snapshot()->status==E_ACCESSDENIED,"a failure is not an empty list");

    // A fault on the worker must not end the program. A picture that cannot be made costs only the picture.
    check(mixer.finish(5000),"the failed worker has ended");
    std::atomic<int> asked{};
    mixer.open(nullptr,0,{[&](ComPtr<IMMDeviceEnumerator>& out){return devices.As(&out);},
        [&](const std::wstring&)->std::shared_ptr<const void>{++asked;throw std::runtime_error("no picture");}});
    check(within([&]{return asked>0;}),"a picture is asked for");
    audio=mixer.snapshot();
    const auto* pictureless=app(*audio,L"{last}",L"プレーヤー");
    check(pictureless&&!pictureless->icon,"the app is listed without it");
    if(pictureless){
        number=mixer.setVolume(L"{last}",pictureless->key(),.35f);
        check(within([&]{return mixer.snapshot()->applied>=number;})&&close(player->volume,.35f),"and can be changed");
        check(asked==1,"the picture is not asked for again");
    }
    check(mixer.finish(5000)&&!devices->listeners.count(),"closing still takes every listener back");
    // Anything else ends the worker, and the list says so.
    mixer.open(nullptr,0,{[](ComPtr<IMMDeviceEnumerator>&)->HRESULT{throw std::bad_alloc();},{}});
    check(within([&]{return mixer.snapshot()->ready;})&&mixer.snapshot()->status==E_OUTOFMEMORY,"a fault is told as a failure");
    check(mixer.finish(5000),"and the worker has ended");
}

void list() {
    AudioSnapshot audio;
    audio.devices.resize(2);
    audio.devices[0].id=L"a";audio.devices[1].id=L"b";
    for(int i=0;i<3;++i){AudioApp one;one.device=L"a";one.session=L"s"+std::to_wstring(i);one.name=i?L"音楽":L"会議";audio.apps.push_back(one);}
    const MixerSizes sizes;
    auto open=mixerRows(audio,{},sizes);
    check(open.rows.size()==8&&open.rows[2].kind==MixerRow::Kind::app&&open.rows.back().kind==MixerRow::Kind::none,"rows by output");
    check(open.height==2*(sizes.output+sizes.row)+3*sizes.row+sizes.none+sizes.gap,"the height is that of the rows");
    check(sizes.row>=38&&sizes.row<=42,"a row has the agreed height");
    for(size_t i=1;i<open.rows.size();++i)check(open.rows[i].top>=open.rows[i-1].top+open.rows[i-1].height,"rows do not overlap");
    auto folded=mixerRows(audio,{L"a"},sizes);
    check(folded.rows.size()==5&&folded.rows[1].kind==MixerRow::Kind::master,"a folded output keeps its own volume");
    check(sameMixerRows(open.rows,mixerRows(audio,{},sizes).rows)&&!sameMixerRows(open.rows,folded.rows),"rows are compared");
    const auto names=mixerNames(audio);
    check(names[0]==L"会議"&&names[1]==L"音楽"&&names[2]==L"音楽 (2)","equal names get a number");
    check(mixerPercent(.545f)==55&&mixerPercent(1.4f)==100&&mixerPercent(-1)==0,"percent");
    check(mixerScrollClamp(500,300,200)==100&&mixerScrollClamp(-5,300,200)==0&&mixerScrollClamp(5,100,200)==0,"scrolling has ends");
    check(mixerScrollTo(0,100,120,40)==60&&mixerScrollTo(60,100,20,40)==20&&mixerScrollTo(10,100,20,40)==10,"a row is brought into view");
    check(!mixerThumb(0,100,100,20).height&&mixerThumb(0,10000,100,20).height==20,"the thumb");
    for(int at=0;at<=300;at+=50){
        const auto thumb=mixerThumb(at,400,100,20);
        check(thumb.top>=0&&thumb.top+thumb.height<=100&&std::abs(mixerScrollAtThumb(thumb.top,400,100,20)-at)<=4,"the thumb and the list agree");
    }
    MixerWheel wheel;
    wheel.turn({},1000);wheel.turn(L"s",1200);
    check(wheel.slider.empty(),"scrolling goes on over a slider");
    wheel.turn(L"s",1200+MixerWheel::pauseMs+1);
    check(wheel.slider==L"s","after a pause the slider takes the wheel");
    wheel.turn({},1700);
    check(wheel.slider==L"s","and keeps it");
}

void devices() {
    AudioMixer mixer;
    const auto start=GetTickCount64();
    mixer.open(nullptr,0);
    within([&]{return mixer.snapshot()->ready;},10000);
    const auto audio=mixer.snapshot();
    std::printf("ready=%d after %llu ms status=%08lx outputs=%zu apps=%zu\n",audio->ready,GetTickCount64()-start,
        static_cast<unsigned long>(audio->status),audio->devices.size(),audio->apps.size());
    for(const auto& d:audio->devices)std::printf("output kind=%d usual=%d volume=%d muted=%d apps=%zu\n",static_cast<int>(d.kind),
        d.isDefault,mixerPercent(d.volume),d.muted,mixerAppCount(*audio,d.id));
    for(const auto& a:audio->apps)std::printf("app named=%d system=%d adjustable=%d volume=%d muted=%d icon=%d\n",!a.name.empty(),
        a.system,a.adjustable,mixerPercent(a.volume),a.muted,!a.target.empty());
}
}

int wmain(int argc,wchar_t** argv) {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    if(argc>1&&std::wstring_view(argv[1])==L"--devices"){devices();return 0;}
    list();
    model();
    std::printf("%d failures\n",failures);
    return failures?1:0;
}
