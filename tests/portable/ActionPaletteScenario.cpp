// What the launcher reads out of ">" and "@": the parser, the commands, and who is given a text. The messages
// name the rule only, never the text that was tried.
#include "app/tool/action_palette.h"

#include <cstdio>
#include <set>

namespace {
using namespace dx;

int failures{};
void require(bool condition,const char* rule) {
    if(!condition){std::fprintf(stderr,"%s\n",rule);++failures;}
}

const std::wstring github=L"io.github.luardex.github",fileSearch=L"io.github.luardex.file-search",
    everything=L"io.github.luardex.everything-search",calculator=L"com.example.calculator";

std::vector<PaletteProvider> providers() {
    auto all=builtInPaletteProviders();
    addPaletteProvider(all,github,L"GitHub");
    addPaletteProvider(all,fileSearch,L"ファイル検索");
    addPaletteProvider(all,everything,L"Everything");
    addPaletteProvider(all,calculator,L"Calc");
    return all;
}
std::vector<std::wstring_view> keys(const std::vector<PaletteCommandMatch>& matches) {
    std::vector<std::wstring_view> found;
    for(const auto& match:matches)found.push_back(match.command->key);
    return found;
}
bool only(const std::vector<PaletteCommandMatch>& matches,std::wstring_view key) {
    return matches.size()==1&&matches.front().command->key==key;
}
PaletteRoute route(std::wstring_view text,const std::vector<PaletteProvider>& available) {
    return routePaletteInput(parsePaletteInput(text),available);
}

void parsing() {
    auto parsed=parsePaletteInput(L"");
    require(parsed.mode==PaletteMode::normal&&parsed.query.empty()&&!parsed.showingHints,"an empty box is a plain search");
    parsed=parsePaletteInput(L"firefox");
    require(parsed.mode==PaletteMode::normal&&parsed.query==L"firefox"&&parsed.command.empty()&&parsed.provider.empty(),
        "plain text is searched as it is");
    parsed=parsePaletteInput(L"  \t\u3000");
    require(parsed.mode==PaletteMode::normal&&parsed.query==L"  \t\u3000"&&!parsed.showingHints,
        "spaces alone are neither a command nor a route");
    for(const auto* text:{L" >mute",L"a>b",L"name@example.com",L" @gh x",L"1 > 0"})
        require(parsePaletteInput(text).mode==PaletteMode::normal,"a sign that is not the first character is plain text");

    for(const auto* text:{L">",L"> ",L">\u3000",L"\uFF1E"}){
        parsed=parsePaletteInput(text);
        require(parsed.mode==PaletteMode::command&&parsed.showingHints&&parsed.command.empty()&&parsed.args.empty()&&
            parsed.query.empty(),"a bare command sign lists the commands");
    }
    parsed=parsePaletteInput(L"> ミュート");
    require(parsed.mode==PaletteMode::command&&parsed.command==L"ミュート"&&parsed.args.empty()&&!parsed.showingHints,
        "a command word without arguments");
    parsed=parsePaletteInput(L"> シーン ゲーム");
    require(parsed.mode==PaletteMode::command&&parsed.command==L"シーン"&&parsed.args==L"ゲーム"&&!parsed.showingHints,
        "a command word and its argument");
    parsed=parsePaletteInput(L">  Scene\u3000Game  Mode ");
    require(parsed.command==L"scene"&&parsed.args==L"Game  Mode","the word is folded; the arguments are only trimmed");
    parsed=parsePaletteInput(L"\uFF1E壁紙\u3000一時停止");
    require(parsed.mode==PaletteMode::command&&parsed.command==L"壁紙"&&parsed.args==L"一時停止",
        "the wide sign and the wide space of an input method");
    require(parsed.provider.empty()&&parsed.query.empty(),"a command is given to no search");

    parsed=parsePaletteInput(L"@");
    require(parsed.mode==PaletteMode::routed&&parsed.showingHints&&parsed.provider.empty()&&parsed.query.empty(),
        "a bare route sign lists the providers");
    parsed=parsePaletteInput(L"@gh");
    require(parsed.mode==PaletteMode::routed&&parsed.showingHints&&parsed.provider==L"gh"&&parsed.query.empty(),
        "a name without a space after it is still being typed");
    parsed=parsePaletteInput(L"@gh pr:12");
    require(parsed.mode==PaletteMode::routed&&!parsed.showingHints&&parsed.provider==L"gh"&&parsed.query==L"pr:12",
        "a name and the text for it");
    parsed=parsePaletteInput(L"@GH\u3000pr 12 ");
    require(parsed.provider==L"gh"&&parsed.query==L"pr 12","the name is folded and the text trimmed");
    parsed=parsePaletteInput(L"@gh ");
    require(parsed.mode==PaletteMode::routed&&!parsed.showingHints&&parsed.provider==L"gh"&&parsed.query.empty(),
        "a finished name with no text yet");
    parsed=parsePaletteInput(L"@ secret");
    require(parsed.mode==PaletteMode::routed&&parsed.showingHints&&parsed.provider.empty()&&parsed.query.empty(),
        "text after no name is given to nobody");
    parsed=parsePaletteInput(L"\uFF20\uFF47\uFF48 pr");
    require(parsed.mode==PaletteMode::routed&&parsed.provider==L"gh"&&parsed.query==L"pr","wide letters name the same provider");
    parsed=parsePaletteInput(L"@file 会議メモ 2026");
    require(parsed.provider==L"file"&&parsed.query==L"会議メモ 2026","Japanese text passes through");
    const std::wstring emoji{L"@app caf\u00e9 \U0001F600"};
    parsed=parsePaletteInput(emoji);
    require(parsed.provider==L"app"&&parsed.query==emoji.substr(5),"text outside the basic plane is kept whole");
    require(parsed.command.empty()&&parsed.args.empty(),"a route is no command");
}

void commands() {
    std::set<std::wstring_view> seen;
    for(const auto& command:paletteCommands){
        require(seen.insert(command.key).second&&paletteCommandNamed(command.key)==&command,"every command has its own key");
        require(!command.title.empty()&&!command.detail.empty()&&!command.aliases.front().empty(),"every command can be shown and typed");
        bool japanese{},english{};
        for(const auto alias:command.aliases){
            require(foldPalette(alias)==alias,"names are kept the way typed text is folded");
            if(alias.empty())continue;
            (alias.front()<0x80?english:japanese)=true;
        }
        require(japanese&&english,"every command has a Japanese and an English name");
        for(size_t at=0;at<command.choiceCount;++at)for(const auto alias:command.choices[at].aliases)
            require(foldPalette(alias)==alias,"values are kept the way typed text is folded");
    }
    require(paletteCommandNamed(L"shutdown")==nullptr&&paletteCommandNamed(L"")==nullptr,"an unknown key is no command");
    require(paletteScenes.size()==6,"one scene for each layout profile");

    const auto all=matchPaletteCommands(L"");
    require(all.size()==paletteCommands.size(),"no word finds every command");
    for(size_t at=0;at<all.size()&&at<paletteCommands.size();++at)
        require(all[at].command==&paletteCommands[at],"and lists them in their order");

    for(const auto* word:{L"ミュート",L"mute",L"MUTE",L"消音",L"\uFF4D\uFF55\uFF54\uFF45"}){
        const auto found=matchPaletteCommands(word);
        require(!found.empty()&&found.front().command->id==PaletteCommandId::mute&&found.front().rank==0,
            "the whole name in either language is the best fit");
    }
    auto found=matchPaletteCommands(L"ミュ");
    require(!found.empty()&&found.front().command->id==PaletteCommandId::mute&&found.front().rank==1,"the beginning of a name");
    require(only(matchPaletteCommands(L"mt"),L"mute")&&matchPaletteCommands(L"mt").front().rank==3,"letters in their order");
    require(matchPaletteCommands(L"xyzzy").empty()&&matchPaletteCommands(L"ん").empty(),"a word of no name finds nothing");

    found=matchPaletteCommands(L"壁紙");
    require(keys(found)==std::vector<std::wstring_view>{L"wallpaper-pause",L"wallpaper-resume",L"wallpaper-next"},
        "the first word of a longer name finds all that begin with it");
    found=matchPaletteCommands(L"壁紙",L"一時停止");
    require(only(found,L"wallpaper-pause")&&found.front().rank==0&&found.front().args.empty(),"a name of two words takes both");
    require(only(matchPaletteCommands(L"壁紙",L"再開"),L"wallpaper-resume"),"its second word tells the commands apart");
    require(only(matchPaletteCommands(L"wallpaper",L"next"),L"wallpaper-next"),"so does the English one");
    require(only(matchPaletteCommands(L"wall",L"pau"),L"wallpaper-pause"),"each word may be the beginning of its part");
    require(only(matchPaletteCommands(L"wallpaper-next"),L"wallpaper-next"),"the key itself is a name");
    found=matchPaletteCommands(L" Wallpaper\u3000Pause ");
    require(only(found,L"wallpaper-pause")&&found.front().rank==0&&found.front().args.empty(),"both words may come as one text");
    require(matchPaletteCommands(L"wall",L"pause now").empty()&&matchPaletteCommands(L"sc",L"game").empty(),
        "only a name written out in full is followed by more words");
    found=matchPaletteCommands(L"停止");
    require(only(found,L"wallpaper-pause")&&found.front().rank==2,"a later part of a name");
    require(matchPaletteCommands(L"壁紙",L"削除").empty(),"a second word of no name finds nothing");

    found=matchPaletteCommands(L"シーン",L"ゲーム");
    require(only(found,L"scene")&&found.front().args==L"ゲーム","what follows a whole name is left for the command");
    found=matchPaletteCommands(L"scene",L"Game  Extra");
    require(only(found,L"scene")&&found.front().args==L"Game Extra","as typed, with single spaces");

    found=matchPaletteCommands(L"s");
    const auto order=keys(found);
    require(order.size()>3&&order[0]==L"scene"&&order[1]==L"plugin-store"&&order[2]==L"settings",
        "names that begin with the word come first, in the order of the list");
    for(size_t at=1;at<found.size();++at)require(found[at-1].rank<=found[at].rank,"better fits are never after worse ones");
    found=matchPaletteCommands(L"設定");
    require(!found.empty()&&found.front().command->id==PaletteCommandId::settings,"a whole name beats a part of another");
    found=matchPaletteCommands(L"restore");
    require(!found.empty()&&found.front().command->id==PaletteCommandId::restoreTaskbar,"the taskbar is restored by its English name");
    found=matchPaletteCommands(L"診断");
    require(!found.empty()&&found.front().command->id==PaletteCommandId::diagnostics,"and the diagnostics by their Japanese one");

    require(matchPaletteChoices(paletteCommands[5],L"").size()==6,"no text offers every value");
    const auto scenes=matchPaletteChoices(*paletteCommandNamed(L"scene"),L"ゲ");
    require(scenes.size()==1&&scenes.front()->key==L"game","a value by the beginning of its name");
    const auto presentation=matchPaletteChoices(*paletteCommandNamed(L"scene"),L"プレゼン");
    require(presentation.size()==1&&presentation.front()->key==L"presentation","presentation scene is offered");
    const auto battery=matchPaletteChoices(*paletteCommandNamed(L"scene"),L"省電力");
    require(battery.size()==1&&battery.front()->key==L"battery","battery scene is offered");
    const std::vector<std::wstring> own{L"夜の机",L"Focus"};
    const auto scenesAndOwn=paletteCommandRows(parsePaletteInput(L"> シーン"),own);
    require(scenesAndOwn.size()==8&&scenesAndOwn[6].title==L"シーン: 夜の机"&&parsePaletteKey(scenesAndOwn[7].key).choice==L"own:1","the scenes of the user follow the profiles");
    const auto night=paletteCommandRows(parsePaletteInput(L"> シーン 夜"),own);
    require(night.size()==1&&parsePaletteKey(night[0].key).choice==L"own:0","one of them is found by its name");
    require(paletteCommandRows(parsePaletteInput(L"> シーン focus"),own).size()==1,"whatever the case of the letters");
    require(matchPaletteChoices(*paletteCommandNamed(L"scene"),L"睡眠").empty(),"a scene without a profile is not offered");
    require(matchPaletteChoices(*paletteCommandNamed(L"mute"),L"").empty(),"a command without values has none");
}

void rows() {
    auto listed=paletteCommandRows(parsePaletteInput(L">"));
    require(listed.size()==paletteCommands.size(),"a bare sign shows one row for each command");
    for(const auto& row:listed){
        const auto key=parsePaletteKey(row.key);
        require(key.kind==PaletteKeyKind::command&&row.command&&key.name==row.command->key&&key.choice.empty(),
            "a listed command is known by its key");
        require(row.completion.empty()==(row.command->choiceCount==0),"only a command with values is completed first");
        if(!row.completion.empty()){
            const auto again=parsePaletteInput(row.completion);
            const auto meant=matchPaletteCommands(again.command,again.args);
            require(again.mode==PaletteMode::command&&!meant.empty()&&meant.front().command==row.command&&meant.front().rank==0,
                "the completion is the command itself");
        }
    }
    listed=paletteCommandRows(parsePaletteInput(L"> シーン"));
    require(listed.size()==6&&parsePaletteKey(listed[0].key).choice==L"regular"&&parsePaletteKey(listed[5].key).choice==L"battery",
        "a whole name lists its values");
    listed=paletteCommandRows(parsePaletteInput(L"> シーン ゲーム"));
    require(listed.size()==1&&listed.front().key==paletteCommandKey(L"scene",L"game")&&listed.front().completion.empty(),
        "a named value is the one row, ready to run");
    require(paletteCommandRows(parsePaletteInput(L"> scene gam")).size()==1,"so is one named by its beginning");
    require(paletteCommandRows(parsePaletteInput(L"> シーン プレゼン")).size()==1,"presentation scene is ready to run");
    require(paletteCommandRows(parsePaletteInput(L"> シーン 睡眠")).empty(),"an unknown value shows nothing to run");
    listed=paletteCommandRows(parsePaletteInput(L"> テーマ"));
    require(listed.size()==3&&parsePaletteKey(listed.front().key).choice==L"toggle","the theme is switched by its first row");
    listed=paletteCommandRows(parsePaletteInput(L"> theme dark"));
    require(listed.size()==1&&parsePaletteKey(listed.front().key).choice==L"dark","or set by name");
    listed=paletteCommandRows(parsePaletteInput(L"> s"));
    require(!listed.empty()&&listed.front().command->id==PaletteCommandId::scene&&!listed.front().completion.empty(),
        "among several commands the values are not listed yet");
    listed=paletteCommandRows(parsePaletteInput(L"> ミュート"));
    require(listed.size()==1&&listed.front().key==paletteCommandKey(L"mute")&&listed.front().completion.empty(),
        "a command without values is one row");
    require(paletteCommandRows(parsePaletteInput(L"> ミュート 今すぐ")).empty(),"words it has no use for rule a command out");
    listed=paletteCommandRows(parsePaletteInput(L"> 出力 スピーカー"));
    require(listed.size()==1&&listed.front().command->id==PaletteCommandId::audioOutput,"the output list takes a name after it");
    require(paletteCommandRows(parsePaletteInput(L"mute")).empty()&&paletteCommandRows(parsePaletteInput(L"@mute")).empty()&&
        paletteCommandRows(parsePaletteInput(L"@gh mute")).empty(),"no command without its sign");
}

void providersAndRoutes() {
    const auto all=providers();
    require(all.size()==6&&all[0].token==L"app"&&all[1].token==L"file"&&all[2].token==L"gh"&&all[3].token==L"file-search"&&
        all[4].token==L"everything"&&all[5].token==L"calc","each provider has a short name of its own");
    require(all[0].id.empty()&&all[1].id.empty()&&all[2].id==github&&all[3].id==fileSearch,"only plugins have an id");

    require(matchesProviderAlias(L"gh",github,L"GitHub")&&matchesProviderAlias(L"GH",github,{})&&
        matchesProviderAlias(L"github",github,{})&&matchesProviderAlias(github,github,{}),"a plugin by its short name, its part or its id");
    require(matchesProviderAlias(L"everything",everything,{})&&matchesProviderAlias(L"everything-search",everything,{}),
        "the part of the id with or without -search");
    require(matchesProviderAlias(L"file",fileSearch,{}),"file names file-search where nothing else is asked");
    require(matchesProviderAlias(L"calc",calculator,{})&&matchesProviderAlias(L"ファイル検索",fileSearch,L"ファイル検索")&&
        matchesProviderAlias(L"myplugin",L"a.b.c",L"My Plugin"),"a short name of the list, or the shown name");
    for(const auto* shared:{L"io",L"luardex",L"io.github",L"git",L"g",L"search",L"",L" "})
        require(!matchesProviderAlias(shared,github,L"GitHub")&&!matchesProviderAlias(shared,everything,L"Everything"),
            "what ids share, or a part of a name, names no plugin");
    require(!matchesProviderAlias(L"gh",everything,L"Everything")&&!matchesProviderAlias(L"gh",fileSearch,L"ファイル検索")&&
        !matchesProviderAlias(L"everything",github,L"GitHub")&&!matchesProviderAlias(L"file",github,L"GitHub")&&
        !matchesProviderAlias(L"calc",github,L"GitHub")&&!matchesProviderAlias(L"github",calculator,L"Calc"),
        "the name of one plugin never means another");

    const auto resolved=[&](std::wstring_view name){return resolvePaletteProvider(name,all);};
    require(resolved(L"app")==&all[0]&&resolved(L"APPS")==&all[0]&&resolved(L"アプリ")==&all[0],"the apps by their names");
    require(resolved(L"file")==&all[1]&&resolved(L"ファイル")==&all[1],"file is the search of the app, not the plugin");
    require(resolved(L"file-search")==&all[3]&&resolved(L"gh")==&all[2]&&resolved(L"github")==&all[2]&&
        resolved(L"everything")==&all[4]&&resolved(L"calc")==&all[5]&&resolved(L"calculator")==&all[5],"each plugin by its names");
    for(const auto* none:{L"",L"search",L"unknown",L"io",L"g",L"@gh"})
        require(resolved(none)==nullptr,"a name that is nobody's finds nobody");
    require(resolvePaletteProvider(L"gh",builtInPaletteProviders())==nullptr,"a plugin that is not there cannot be named");

    auto twins=builtInPaletteProviders();
    addPaletteProvider(twins,L"a.one.notes",L"Memo");
    addPaletteProvider(twins,L"b.two.memo",{});
    require(twins.size()==4&&twins[2].token==L"notes"&&twins[3].token==L"b.two.memo","a taken name is not given twice");
    require(resolvePaletteProvider(L"memo",twins)==nullptr&&resolvePaletteProvider(L"notes",twins)==&twins[2]&&
        resolvePaletteProvider(L"b.two.memo",twins)==&twins[3],"a name that two plugins answer to means neither");
    require(route(L"@memo secret",twins).target==PaletteTarget::none&&route(L"@memo secret",twins).query.empty(),
        "and its text is given to nobody");
    auto imposter=builtInPaletteProviders();
    addPaletteProvider(imposter,L"x.y.app",L"file");
    require(imposter.size()==3&&imposter[2].token==L"x.y.app"&&resolvePaletteProvider(L"app",imposter)==&imposter[0]&&
        resolvePaletteProvider(L"file",imposter)==&imposter[1],"a plugin cannot take the names of the app's own searches");

    auto sent=route(L"firefox",all);
    require(sent.target==PaletteTarget::all&&sent.query==L"firefox"&&sent.plugin.empty(),"a plain search asks everyone");
    require(paletteSearches(sent,PaletteTarget::apps)&&paletteSearches(sent,PaletteTarget::files)&&
        paletteSearches(sent,PaletteTarget::plugin),"apps, files and plugins");
    for(const auto* text:{L">",L"> ミュート",L"> シーン ゲーム",L"@",L"@gh",L"@g",L"@ secret",L"@unknown secret",L"@search secret",
        L"@io secret"}){
        sent=route(text,all);
        require(sent.target==PaletteTarget::none&&sent.query.empty()&&sent.plugin.empty(),
            "commands, unfinished names and unknown names give the text to nobody");
        require(!paletteSearches(sent,PaletteTarget::apps)&&!paletteSearches(sent,PaletteTarget::files)&&
            !paletteSearches(sent,PaletteTarget::plugin),"and search nothing");
    }
    sent=route(L"@gh pr:12",all);
    require(sent.target==PaletteTarget::plugin&&sent.plugin==github&&sent.token==L"gh"&&sent.query==L"pr:12",
        "a routed text goes to its plugin without the name");
    require(paletteSearches(sent,PaletteTarget::plugin)&&!paletteSearches(sent,PaletteTarget::apps)&&
        !paletteSearches(sent,PaletteTarget::files),"and to nothing else");
    sent=route(L"@everything report",all);
    require(sent.target==PaletteTarget::plugin&&sent.plugin==everything&&sent.plugin!=github&&sent.query==L"report",
        "another name, another plugin");
    sent=route(L"@app code",all);
    require(sent.target==PaletteTarget::apps&&sent.plugin.empty()&&sent.query==L"code"&&!paletteSearches(sent,PaletteTarget::plugin)&&
        !paletteSearches(sent,PaletteTarget::files),"@app searches the apps alone");
    sent=route(L"@file 報告書",all);
    require(sent.target==PaletteTarget::files&&sent.plugin.empty()&&sent.query==L"報告書"&&!paletteSearches(sent,PaletteTarget::plugin)&&
        !paletteSearches(sent,PaletteTarget::apps),"@file searches the files alone, and not the plugin of a like name");
    sent=route(L"@gh pr:12",builtInPaletteProviders());
    require(sent.target==PaletteTarget::none&&sent.query.empty(),"a plugin that is off is given nothing");

    const auto hinted=[&](std::wstring_view prefix){
        std::vector<std::wstring> tokens;
        for(const auto& provider:matchProviderHints(prefix,all))tokens.push_back(provider.token);
        return tokens;
    };
    using Tokens=std::vector<std::wstring>;
    require(hinted(L"")==Tokens{L"app",L"file",L"gh",L"file-search",L"everything",L"calc"},"no text offers every provider");
    require(hinted(L"g")==Tokens{L"gh"}&&hinted(L"gh")==Tokens{L"gh"}&&hinted(L"GIT")==Tokens{L"gh"},"by the beginning of a name");
    require(hinted(L"f")==Tokens{L"file",L"file-search"}&&hinted(L"file")==Tokens{L"file",L"file-search"},
        "what the name means is first");
    require(hinted(L"e")==Tokens{L"everything"}&&hinted(L"c")==Tokens{L"calc"}&&hinted(L"a")==Tokens{L"app"},"one letter, one provider");
    require(hinted(L"x").empty()&&hinted(L"search").empty()&&hinted(L"luardex").empty(),"what begins no name offers nothing");
    for(const auto& provider:matchProviderHints(L"gh",all))require(provider.id==github,"a hint for one plugin shows no other");
}

void labelsAndKeys() {
    require(paletteCategoryLabel(PaletteCategory::command)==L"コマンド"&&paletteCategoryLabel(PaletteCategory::provider,L"gh")==L"@gh"&&
        paletteCategoryLabel(PaletteCategory::quickAction)==L"クイックアクション"&&paletteCategoryLabel(PaletteCategory::app)==L"アプリ"&&
        paletteCategoryLabel(PaletteCategory::file)==L"ファイル","the labels of the rows");
    require(paletteCategoryLabel(PaletteCategory::command,L"gh")==L"コマンド"&&paletteCategoryLabel(PaletteCategory::provider)==L"@",
        "only a provider is named in its label");

    const auto command=paletteCommandKey(L"scene",L"game"),bare=paletteCommandKey(L"mute"),provider=paletteProviderKey(L"gh");
    auto key=parsePaletteKey(command);
    require(key.kind==PaletteKeyKind::command&&key.name==L"scene"&&key.choice==L"game","a command key gives its command and value back");
    key=parsePaletteKey(bare);
    require(key.kind==PaletteKeyKind::command&&key.name==L"mute"&&key.choice.empty(),"also without a value");
    key=parsePaletteKey(provider);
    require(key.kind==PaletteKeyKind::provider&&key.name==L"gh"&&key.choice.empty(),"a provider key gives its name back");
    require(command!=bare&&provider!=paletteProviderKey(L"file")&&paletteCommandKey(L"gh")!=provider,"keys differ where rows do");
    for(const auto& made:{command,bare,provider})
        require(made.size()>2&&made[0]==paletteKeyLead&&made[1]<L' '&&made[1]!=paletteActionMark&&made[1]!=paletteKeyLead,
            "a key begins with two control characters that no other row uses");
    // The keys of plugin_search.cpp: a candidate of a plugin and a quick action.
    const std::wstring candidate=std::wstring{paletteKeyLead}+github+paletteKeyLead+L"result",
        action=std::wstring{paletteKeyLead,paletteActionMark}+github+paletteKeyLead+L"sync";
    for(const auto& other:{candidate,action,std::wstring{},std::wstring{L"C:\\notes.txt"},std::wstring{L"ms-settings:sound"},
        std::wstring{paletteKeyLead,paletteCommandMark},std::wstring{paletteKeyLead,paletteCommandMark,paletteKeyLead},
        std::wstring{paletteKeyLead,paletteCommandMark,L'x'},std::wstring{paletteKeyLead,paletteProviderMark}})
        require(parsePaletteKey(other).kind==PaletteKeyKind::none,"other rows and broken keys are not the palette's");
}
}

int main() {
    parsing();
    commands();
    rows();
    providersAndRoutes();
    labelsAndKeys();
    return failures?1:0;
}
