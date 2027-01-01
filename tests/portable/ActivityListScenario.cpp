// The tasks of the top bar: what the command line may say, the message made of it, and which task is shown.
#include "services/activity_list.h"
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
using enum ActivityState;

void names() {
    check(activityName(L"  ビルド \n")==L"ビルド","spaces around a name go");
    check(activityName(L"a\tb\r\nc")==L"a b  c","a name stays in one line");
    check(activityName(L"").empty()&&activityName(L" \n ").empty()&&activityName(L"\u202e\u200b").empty(),"nothing to see is no name");
    check(activityName(L"a\u202eb")==L"ab","what turns the text round goes");
    check(activityName(std::wstring(40,L'x')).size()==40&&activityName(std::wstring(41,L'x')).size()==40,"the length");
    check(activityName(std::wstring(41,L'x')).back()==L'\u2026',"a long name ends in dots");
    if constexpr(sizeof(wchar_t)==2){
        const auto cut=activityName(std::wstring(38,L'x')+L"\U0001F680\U0001F680");
        check(cut.size()==39&&cut[37]==L'x'&&cut.back()==L'\u2026',"no half of a pair is left");
    }
    check(activityName(std::wstring(100000,L'x')).size()==40,"a huge name is only read at its beginning");
}

void words() {
    const auto ok=[](std::vector<std::wstring> given,ActivityUpdate wanted){return parseActivity(given)==wanted;};
    check(ok({L"ビルド"},{L"ビルド",{},running}),"a name alone");
    check(ok({L"ビルド",L"0"},{L"ビルド",0,running})&&ok({L"ビルド",L"100"},{L"ビルド",100,running}),"progress");
    check(ok({L"a",L"wait"},{L"a",{},waiting})&&ok({L"a",L"done"},{L"a",{},done})&&ok({L"a",L"fail"},{L"a",{},failed}),"states");
    check(ok({L"a",L"clear"},{L"a",{},running,true}),"clearing");
    for(const auto* bad:{L"101",L"-1",L"1.5",L"abc",L"",L"0100",L"5%",L"DONE"})check(!parseActivity({L"a",bad}),"other words are refused");
    check(!parseActivity({})&&!parseActivity({L""})&&!parseActivity({L"a",L"1",L"2"}),"too few or too many");
}

void messages() {
    for(const ActivityUpdate& each:{ActivityUpdate{L"ビルド",62,running},ActivityUpdate{L"a",0,running},ActivityUpdate{L"a",100,waiting},
        ActivityUpdate{L"a",{},done},ActivityUpdate{L"a",{},failed},ActivityUpdate{L"a",{},running,true}})
        check(unpackActivity(packActivity(each))==each,"a message arrives as it was sent");
    using namespace std::string_literals;
    check(!unpackActivity(L"")&&!unpackActivity(L"0\0"s)&&!unpackActivity(L"4\0a"s)&&!unpackActivity(L"x\0a"s),"broken messages are refused");
    check(!unpackActivity(L"0\x66" L"g"s)&&!unpackActivity(L"0\xffff" L"g"s),"so is a progress past the end");
    check(!unpackActivity(L"0\0\u202e"s)&&!unpackActivity(L"0\0"s+std::wstring(41,L'x')),"and a name that cannot be shown");
}

void order() {
    ActivityList list;
    check(!list.shown(0)&&!list.next(0)&&list.items().empty(),"at rest there is nothing and no timer");
    list.set(L"",{L"導入",{},running},1000);
    list.set(L"cli",{L"ビルド",10,running},2000);
    check(list.shown(2000)->name==L"ビルド"&&list.others(list.shown(2000))==1,"the one told of last is shown");
    list.set(L"cli",{L"エージェント",{},waiting},3000);
    list.set(L"cli",{L"ビルド",20,running},4000);
    check(list.shown(4000)->name==L"エージェント","what waits for the user comes first");
    list.set(L"cli",{L"エージェント",{},done},5000);
    check(list.shown(5000)->state==done&&list.next(5000)==activityDoneShown,"a success is shown for a moment");
    check(list.shown(5000+activityDoneShown)->name==L"ビルド","then what still runs");
    list.set(L"cli",{L"ビルド",{},failed},6000);
    check(list.shown(6000)->state==failed&&list.shown(6000+activityFailedShown)->name==L"導入","a failure is shown for longer");
    check(list.items().size()==3,"what is over stays in the list");
    list.set(L"cli",{L"エージェント",5,running},7000);
    check(list.items().back().name==L"エージェント"&&list.items().back().percent==5,"one that begins anew comes last");
    list.removeOver();
    check(list.items().size()==2,"what is over can be cleared");
    list.set(L"cli",{L"エージェント",{},running,true},8000);
    check(list.items().size()==1,"and one by its name");
    list.set(L"other",{L"導入",{},running},8000);
    list.removeSource(L"");
    check(list.items().size()==1&&list.items()[0].source==L"other","the same name of two sources is two tasks");
}

void limits() {
    ActivityList list;
    for(std::size_t i=0;i<activityMost;++i)check(list.set(L"cli",{std::to_wstring(i),{},running},i),"there is room");
    check(!list.set(L"cli",{L"more",{},running},100)&&list.items().size()==activityMost,"running ones are not pushed out");
    check(list.set(L"cli",{L"3",50,running},100),"one that is there can go on");
    list.set(L"cli",{L"5",{},done},101);
    check(list.set(L"cli",{L"more",{},running},102)&&list.items().size()==activityMost&&list.items().back().name==L"more","one that is over makes room");
    check(!list.expire(activityKept-1),"nothing is forgotten early");
    check(list.expire(50+activityKept)&&list.items().size()==2,"what nobody told of for long is forgotten");
    ActivityList one;
    one.set(L"cli",{L"a",{},running},500);
    check(one.next(500)==activityKept,"a running task needs no timer but that one");
}
}

int main() {
    names();
    words();
    messages();
    order();
    limits();
    std::printf("activity-list: %d checks, %d failures\n",checks,failures);
    return failures?1:0;
}
