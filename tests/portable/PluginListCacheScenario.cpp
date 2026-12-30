#include "app/tool/plugin_list_cache.h"
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {
int failures=0;
void expect(bool held,const char* what) {
    if(held)return;
    std::fprintf(stderr,"FAIL: %s\n",what);
    ++failures;
}
using List=std::vector<std::string>;
}

int main() {
    using Cache=dx::PluginListCache<List>;
    const std::filesystem::path one="one/plugins",other="other/plugins";
    List files{"a"};
    int readings=0;
    const auto read=[&](const std::filesystem::path&){++readings;return files;};

    Cache cache;
    const auto first=cache.get(one,read);
    expect(readings==1&&*first==List{"a"},"the first use reads");
    files={"a","b"};
    expect(cache.get(one,read)==first&&readings==1,"later uses take what was read, whatever the files say");

    const auto now=cache.reread(one,read);
    expect(readings==2&&*now==files,"reading again takes the files as they are");
    expect(*first==List{"a"},"what was handed out does not change");
    expect(cache.get(one,read)==now&&readings==2,"what was read again is then kept");

    cache.invalidate();
    expect(!cache.kept(one),"nothing is kept after it was dropped");
    expect(*now==files,"a holder keeps what was dropped");
    cache.get(one,read);
    expect(readings==3,"and it is read once more");

    expect(!cache.kept(other),"another folder has its own list");
    cache.get(other,read);
    expect(readings==4&&!cache.kept(one),"only the folder read last is kept");

    // A reading that was under way while the page was left, or the folder changed, is not taken in.
    const auto late=cache.begin(one);
    cache.invalidate();
    expect(!cache.keep(late,std::make_shared<const List>(files))&&!cache.kept(one),
        "a reading begun before the list was dropped is refused");
    const auto before=cache.begin(one);
    cache.begin(other);
    expect(!cache.keep(before,std::make_shared<const List>(files))&&!cache.kept(one)&&!cache.kept(other),
        "a reading of the folder before this one is refused");
    const auto current=cache.begin(other);
    expect(cache.keep(current,std::make_shared<const List>(files))&&cache.kept(other),"a current one is taken");

    // Empty can also mean that the folder could not be read.
    files.clear();
    expect(cache.reread(other,read)->empty()&&!cache.kept(other),"an empty list replaces the old one and is not kept");
    const int sofar=readings;
    cache.get(other,read);
    expect(readings==sofar+1,"so it is read again next time");

    files={"c"};
    cache.get(other,read);
    try {
        cache.reread(other,[](const std::filesystem::path&)->List{throw 1;});
        expect(false,"a failed reading reaches the caller");
    } catch(int) {}
    expect(!cache.kept(other),"a failed reading leaves nothing old behind");

    return failures?1:0;
}
