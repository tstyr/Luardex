// The list of the audio output page, against outputs that exist only here (AudioFakes.h).
#include "AudioFakes.h"
#include "app/panels/output_rows.h"
#include <cstdio>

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
const ListRow* rowOf(const std::vector<ListRow>& rows,const std::wstring& key) {
    for(const auto& row:rows)if(row.key==key)return &row;
    return nullptr;
}
bool says(const std::vector<ListRow>& rows,const std::wstring& key,const std::wstring& detail) {
    const auto* row=rowOf(rows,key);
    return row&&row->detail==detail;
}

void messages() {
    AudioSnapshot now;
    check(!outputRows(now).empty.empty()&&outputRows(now).rows.empty(),"reading is said");
    now.ready=true;now.status=E_FAIL;
    const auto failed=outputRows(now).empty;
    now.status=S_OK;
    const auto none=outputRows(now).empty;
    check(!failed.empty()&&!none.empty()&&failed!=none,"no output and no answer are told apart");
}

void page() {
    auto devices=fake::Make<fake::Devices>();
    auto desk=devices->plug(L"{desk}",L"デスクのスピーカー");
    auto head=devices->plug(L"{head}",L"ヘッドホン",Headphones);
    auto left=devices->plug(L"{left}",L"モニター",DigitalAudioDisplayDevice);
    auto right=devices->plug(L"{right}",L"モニター",DigitalAudioDisplayDevice);
    auto played=desk->play(L"音楽",40,L"music",L"music|1");
    devices->unplug(L"{head}");
    AudioMixer outputs;
    outputs.open(nullptr,0,{.devices=[&](ComPtr<IMMDeviceEnumerator>& out){return devices.As(&out);},.apps=false});
    const auto rows=[&]{return outputRows(*outputs.snapshot()).rows;};
    check(within([&]{return outputs.snapshot()->ready;}),"the outputs are read");
    check(outputs.snapshot()->apps.empty(),"the apps are left alone");
    auto shown=rows();
    const auto* usual=rowOf(shown,L"{desk}");
    check(usual&&usual->current&&usual->checked&&usual->detail==L"既定 ・ 50%"&&usual->action==L"消音",
        "the default output is told by a check and a word");
    const auto* other=rowOf(shown,L"{left}");
    check(other&&!other->current&&!other->checked&&other->glyph==ui::Glyph::monitor,"the others are not marked");
    const auto* second=rowOf(shown,L"{right}");
    check(other&&second&&other->name!=second->name,"outputs of the same name can be told apart");
    const auto* gone=rowOf(shown,L"{head}");
    check(gone&&gone->quiet&&gone->action.empty()&&gone->detail==L"未接続"&&gone->glyph==ui::Glyph::headphones,
        "an output without a plug is shown as such and offers nothing");
    check(std::none_of(shown.begin(),shown.end(),[](const ListRow& row){return row.kind==ListRow::Kind::item&&!row.action.empty()&&
        row.action!=L"消音"&&row.action!=L"消音解除";}),"no row pretends to choose the default output");

    // What the button does, and what others do.
    if(!usual)return;
    const auto pressed=*usual;
    outputs.setMuted(L"{desk}",{},true);
    check(within([&]{return says(rows(),L"{desk}",L"既定 ・ 消音中");})&&desk->mute&&!left->mute,"muting concerns one output");
    check(!stillOffered(rows(),pressed),"a press on the old word does nothing");
    outputs.setMuted(L"{desk}",{},false);
    check(within([&]{return says(rows(),L"{desk}",L"既定 ・ 50%");}),"and back");
    const auto order=[](const std::vector<ListRow>& list){
        std::vector<std::wstring> keys;
        for(const auto& row:list)if(row.kind==ListRow::Kind::item)keys.push_back(row.key);
        return keys;
    };
    const auto before=order(rows());
    devices->choose(L"{right}");
    check(within([&]{const auto now=rows();const auto* row=rowOf(now,L"{right}");return row&&row->checked;}),"a new default is followed");
    check(order(rows())==before,"no row moves when the default changes");
    devices->plug(L"{head}",L"ヘッドホン",Headphones);
    check(within([&]{const auto now=rows();const auto* row=rowOf(now,L"{head}");return row&&!row->quiet;}),"plugging in is followed");
    devices->unplug(L"{right}");
    check(within([&]{return says(rows(),L"{right}",L"未接続");}),"unplugging the default is followed");
    for(const auto* id:{L"{desk}",L"{head}",L"{left}"})devices->unplug(id);
    check(within([&]{return outputs.snapshot()->devices.empty();})&&outputRows(*outputs.snapshot()).empty.empty(),
        "with nothing connected the sockets are still listed");
    check(outputs.finish(3000),"closing ends the worker");
    check(devices->listeners.count()==0&&desk->arrivals.count()==0,"nothing keeps listening");
}
}

int main() {
    messages();
    page();
    std::printf("%d failed\n",failures);
    return failures!=0;
}
