#pragma once
// What the launcher search reads out of the typed text before anything is searched: a command of Luardex after
// ">", or the one place a text after "@name " is for. Nothing here is Windows': the portable tests use it too.
// What is typed is neither kept nor written anywhere by it.
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dx {
enum class PaletteMode { normal, command, routed };

struct ParsedPaletteInput {
    PaletteMode mode{PaletteMode::normal};
    std::wstring command;  // After ">": the first word, folded as foldPalette does.
    std::wstring args;     // And the rest of it.
    std::wstring provider; // After "@": the word up to the first space, folded.
    std::wstring query;    // What is searched for: after the provider, or the whole text of a plain search.
    bool showingHints{};   // Nothing can be chosen or asked for yet: the commands or the providers are listed.
};

// An input method leaves the wide forms of ASCII and the wide space. They are read as the plain ones.
constexpr wchar_t paletteChar(wchar_t c) {
    if(c==L'\u3000')return L' ';
    if(c>=L'\uFF01'&&c<=L'\uFF5E')c=static_cast<wchar_t>(c-0xFEE0);
    return c>=L'A'&&c<=L'Z'?static_cast<wchar_t>(c-L'A'+L'a'):c;
}
constexpr bool paletteSpace(wchar_t c) { return c==L' '||c==L'\t'||c==L'\u3000'; }
inline std::wstring foldPalette(std::wstring_view text) {
    std::wstring folded;
    folded.reserve(text.size());
    for(const auto c:text)folded+=paletteChar(c);
    return folded;
}
constexpr std::wstring_view trimPalette(std::wstring_view text) {
    while(!text.empty()&&paletteSpace(text.front()))text.remove_prefix(1);
    while(!text.empty()&&paletteSpace(text.back()))text.remove_suffix(1);
    return text;
}
// The words of a text, at spaces of either width.
inline std::vector<std::wstring_view> paletteWords(std::wstring_view text) {
    std::vector<std::wstring_view> words;
    for(size_t at=0;at<text.size();){
        while(at<text.size()&&paletteSpace(text[at]))++at;
        const auto from=at;
        while(at<text.size()&&!paletteSpace(text[at]))++at;
        if(at>from)words.push_back(text.substr(from,at-from));
    }
    return words;
}

// The sign has to be the first character: a text that only contains one is searched for as it is.
inline ParsedPaletteInput parsePaletteInput(std::wstring_view raw) {
    ParsedPaletteInput parsed;
    const auto sign=raw.empty()?L'\0':paletteChar(raw.front());
    if(sign!=L'>'&&sign!=L'@'){
        parsed.query=std::wstring(raw);
        return parsed;
    }
    const auto rest=raw.substr(1);
    if(sign==L'>'){
        parsed.mode=PaletteMode::command;
        const auto text=trimPalette(rest);
        size_t end=0;
        while(end<text.size()&&!paletteSpace(text[end]))++end;
        parsed.command=foldPalette(text.substr(0,end));
        parsed.args=std::wstring(trimPalette(text.substr(end)));
        parsed.showingHints=parsed.command.empty();
        return parsed;
    }
    parsed.mode=PaletteMode::routed;
    size_t end=0;
    while(end<rest.size()&&!paletteSpace(rest[end]))++end;
    parsed.provider=foldPalette(rest.substr(0,end));
    // Until a space ends the name it may still grow, and with no name nothing is aimed at.
    parsed.showingHints=end==rest.size()||parsed.provider.empty();
    if(!parsed.showingHints)parsed.query=std::wstring(trimPalette(rest.substr(end)));
    return parsed;
}

// How well a typed word fits a name: 0 the same, 1 its beginning, 2 a part of it, 3 its letters in their order
// (plain letters only, so that two kana do not find every long name); -1 not at all.
inline int paletteFit(std::wstring_view typed,std::wstring_view name) {
    if(typed.empty())return 1;
    if(typed==name)return 0;
    if(name.size()>typed.size()&&name.substr(0,typed.size())==typed)return 1;
    if(name.find(typed)!=std::wstring_view::npos)return 2;
    if(typed.size()<2||!std::all_of(typed.begin(),typed.end(),[](wchar_t c){return c>=L'a'&&c<=L'z';}))return -1;
    size_t at=0;
    for(const auto c:name)if(at<typed.size()&&c==typed[at])++at;
    return at==typed.size()?3:-1;
}

enum class PaletteCommandId {
    audioOutput,mute,wallpaperPause,wallpaperResume,wallpaperNext,scene,privacy,theme,pluginStore,widgetArrange,
    settings,restoreTaskbar,diagnostics,widgetRaise
};
// One of the values a command takes, as "ゲーム" of "シーン".
struct PaletteChoice {
    std::wstring_view key,title;
    std::array<std::wstring_view,3> aliases; // Lower case; unused ones are empty.
};
struct BuiltInPaletteCommand {
    PaletteCommandId id{};
    std::wstring_view key,title,detail;
    // What may be typed for it, in lower case. One of more words takes them from the text in their order. The first
    // is what completes the command in the box.
    std::array<std::wstring_view,6> aliases;
    const PaletteChoice* choices{};
    size_t choiceCount{};
    bool takesText{}; // Words after its name do not rule it out, though it has no values to choose from.
};
// The profiles of services/layout_profile.h, in their order.
inline constexpr std::array<PaletteChoice,6> paletteScenes{{
    {L"regular",L"通常",{L"通常",L"regular",L"normal"}},{L"work",L"作業",{L"作業",L"work"}},
    {L"game",L"ゲーム",{L"ゲーム",L"game",L"gaming"}},{L"simple",L"シンプル",{L"シンプル",L"simple",L"minimal"}},
    {L"presentation",L"プレゼン",{L"プレゼン",L"presentation",L"present"}},
    {L"battery",L"省電力",{L"省電力",L"battery",L"eco"}}}};
inline constexpr std::array<PaletteChoice,3> paletteThemes{{
    {L"toggle",L"切り替え",{L"切り替え",L"toggle",L"切替"}},{L"light",L"ライト",{L"ライト",L"light"}},
    {L"dark",L"ダーク",{L"ダーク",L"dark"}}}};
inline constexpr std::array<BuiltInPaletteCommand,14> paletteCommands{{
    {PaletteCommandId::audioOutput,L"audio-output",L"出力デバイス",L"音声の出力先の一覧を開きます",
        {L"出力",L"output",L"audio-output",L"音声出力",L"audio"},nullptr,0,true},
    {PaletteCommandId::mute,L"mute",L"ミュート",L"全体の音量の消音を切り替えます",{L"ミュート",L"mute",L"消音"}},
    {PaletteCommandId::wallpaperPause,L"wallpaper-pause",L"壁紙を一時停止",L"動画の壁紙を止めます",
        {L"壁紙 一時停止",L"wallpaper pause",L"wallpaper-pause",L"壁紙 停止"}},
    {PaletteCommandId::wallpaperResume,L"wallpaper-resume",L"壁紙を再開",L"止めた動画の壁紙をもう一度再生します",
        {L"壁紙 再開",L"wallpaper resume",L"wallpaper-resume"}},
    {PaletteCommandId::wallpaperNext,L"wallpaper-next",L"次の壁紙",L"お気に入り、なければギャラリーの次の壁紙にします",
        {L"壁紙 次へ",L"wallpaper next",L"wallpaper-next",L"壁紙 次"}},
    {PaletteCommandId::scene,L"scene",L"シーン",L"レイアウトのプロファイルを切り替えます",
        {L"シーン",L"scene",L"レイアウト",L"layout"},paletteScenes.data(),paletteScenes.size()},
    {PaletteCommandId::privacy,L"privacy",L"プライバシー",L"通知の本文を隠すかどうかを切り替えます",
        {L"プライバシー",L"privacy"}},
    {PaletteCommandId::theme,L"theme",L"テーマ",L"ライトとダークを切り替えます",
        {L"テーマ",L"theme"},paletteThemes.data(),paletteThemes.size()},
    {PaletteCommandId::pluginStore,L"plugin-store",L"プラグインストア",L"プラグインストアを開きます",
        {L"プラグインストア",L"store",L"plugin-store",L"プラグイン",L"ストア",L"plugins"}},
    {PaletteCommandId::widgetArrange,L"widget-arrange",L"ウィジェット配置",L"デスクトップのウィジェットを並べ直します",
        {L"ウィジェット配置",L"widgets",L"widget-arrange",L"ウィジェット"}},
    {PaletteCommandId::widgetRaise,L"widget-raise",L"ウィジェットを手前に",L"デスクトップのウィジェットを、ほかのウィンドウの手前に出します",
        {L"ウィジェットを手前に",L"peek",L"widget-raise",L"ウィジェット 手前"}},
    {PaletteCommandId::settings,L"settings",L"設定",L"Luardex の設定を開きます",{L"設定",L"settings"}},
    {PaletteCommandId::restoreTaskbar,L"restore-taskbar",L"タスクバー復旧",L"Windows 標準のタスクバーを表示します",
        {L"タスクバー復旧",L"restore",L"restore-taskbar",L"タスクバー",L"復旧",L"taskbar"}},
    {PaletteCommandId::diagnostics,L"diagnostics",L"診断レポート",L"設定の「互換性・復旧」にある診断を開きます",
        {L"診断レポート",L"diagnostics",L"診断"}}}};
inline const BuiltInPaletteCommand* paletteCommandNamed(std::wstring_view key) {
    const auto found=std::find_if(paletteCommands.begin(),paletteCommands.end(),
        [&](const BuiltInPaletteCommand& command){return command.key==key;});
    return found==paletteCommands.end()?nullptr:&*found;
}

struct PaletteCommandMatch {
    const BuiltInPaletteCommand* command{};
    std::wstring args; // What the name of the command left over.
    int rank{};        // As paletteFit; the best fit is first.
};
// The commands that the word after ">" and what follows it may mean, the best fit first and otherwise in the
// order of the list. An empty word finds them all.
inline std::vector<PaletteCommandMatch> matchPaletteCommands(std::wstring_view query,std::wstring_view args={}) {
    // The words as they were typed, which is how the rest is handed on, and folded beside them for the names.
    auto original=paletteWords(query);
    const auto more=paletteWords(args);
    original.insert(original.end(),more.begin(),more.end());
    std::vector<std::wstring> typed;
    for(const auto word:original)typed.push_back(foldPalette(word));
    std::vector<PaletteCommandMatch> matches;
    for(const auto& command:paletteCommands){
        int best=-1;
        size_t bestUsed=0;
        const auto take=[&](int rank,size_t used){
            if(rank>=0&&(best<0||rank<best)){best=rank;bestUsed=used;}
        };
        if(typed.empty())take(1,0);
        else for(const auto alias:command.aliases){
            if(alias.empty())continue;
            const auto words=paletteWords(alias);
            // Word by word: each typed one is the word of the name or its beginning. Words that follow the name
            // are for the command, and only a name written out in full is followed by any.
            const auto used=std::min(words.size(),typed.size());
            int rank=used<words.size()?1:0;
            for(size_t at=0;at<used&&rank>=0;++at){
                const auto fit=paletteFit(typed[at],words[at]);
                rank=fit<0||fit>1?-1:std::max(rank,fit);
            }
            if(typed.size()>words.size()&&rank!=0)rank=-1;
            take(rank,used);
            if(typed.size()!=1)continue;
            // One word alone may also be any part of the name, written with or without its spaces.
            std::wstring joined;
            for(const auto word:words)joined+=word;
            take(paletteFit(typed.front(),joined),1);
            for(const auto word:words)if(const auto fit=paletteFit(typed.front(),word);fit>=0)take(std::max(fit,2),1);
        }
        if(best<0)continue;
        std::wstring left;
        for(size_t at=bestUsed;at<original.size();++at){
            if(!left.empty())left+=L' ';
            left+=original[at];
        }
        matches.push_back({&command,std::move(left),best});
    }
    std::stable_sort(matches.begin(),matches.end(),
        [](const PaletteCommandMatch& a,const PaletteCommandMatch& b){return a.rank<b.rank;});
    return matches;
}
// The values of a command that the text after its name may mean; all of them for no text.
inline std::vector<const PaletteChoice*> matchPaletteChoices(const BuiltInPaletteCommand& command,std::wstring_view args) {
    const auto typed=foldPalette(trimPalette(args));
    std::vector<std::pair<int,const PaletteChoice*>> found;
    for(size_t at=0;at<command.choiceCount;++at){
        const auto& choice=command.choices[at];
        int best=typed.empty()?1:-1;
        for(const auto alias:choice.aliases){
            if(alias.empty()||typed.empty())continue;
            if(const auto fit=paletteFit(typed,alias);fit>=0&&fit<=2&&(best<0||fit<best))best=fit;
        }
        if(best>=0)found.push_back({best,&choice});
    }
    std::stable_sort(found.begin(),found.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    std::vector<const PaletteChoice*> choices;
    for(const auto& entry:found)choices.push_back(entry.second);
    return choices;
}

// The rows of the results list are told apart by what they open. A row of a plugin has a key that begins with
// keyLead and the id of the plugin (app/tool/plugin_search.cpp); these begin with keyLead and a second control
// character, which no id of a plugin, path or address has.
inline constexpr wchar_t paletteKeyLead=L'\x1f',paletteActionMark=L'\x1e',paletteCommandMark=L'\x1d',
    paletteProviderMark=L'\x1c';
inline std::wstring paletteCommandKey(std::wstring_view command,std::wstring_view choice={}) {
    std::wstring key{paletteKeyLead,paletteCommandMark};
    key+=command;
    key+=paletteKeyLead;
    key+=choice;
    return key;
}
inline std::wstring paletteProviderKey(std::wstring_view token) {
    std::wstring key{paletteKeyLead,paletteProviderMark};
    key+=token;
    return key;
}
enum class PaletteKeyKind { none, command, provider };
struct PaletteKey {
    PaletteKeyKind kind{PaletteKeyKind::none};
    std::wstring name;   // The key of the command, or what is typed after "@".
    std::wstring choice; // Of a command; empty when it has none or it is still to be chosen.
};
inline PaletteKey parsePaletteKey(std::wstring_view key) {
    if(key.size()<3||key[0]!=paletteKeyLead)return {};
    const auto body=key.substr(2);
    if(key[1]==paletteProviderMark)return {PaletteKeyKind::provider,std::wstring(body),{}};
    if(key[1]!=paletteCommandMark)return {};
    const auto split=body.find(paletteKeyLead);
    if(split==std::wstring_view::npos||!split)return {};
    return {PaletteKeyKind::command,std::wstring(body.substr(0,split)),std::wstring(body.substr(split+1))};
}

// A row for the results list. One with a completion is not run: choosing it writes that text into the box, where
// the value is then typed or chosen.
struct PaletteRow {
    std::wstring key,title,detail,completion;
    const BuiltInPaletteCommand* command{};
};
// What the scenes of the user are called in a key: this and their place.
inline constexpr std::wstring_view paletteOwnScene=L"own:";
inline std::vector<PaletteRow> paletteCommandRows(const ParsedPaletteInput& parsed,const std::vector<std::wstring>& ownScenes={}) {
    std::vector<PaletteRow> rows;
    if(parsed.mode!=PaletteMode::command)return rows;
    const auto matches=matchPaletteCommands(parsed.command,parsed.args);
    for(const auto& match:matches){
        const auto& command=*match.command;
        if(!command.choiceCount){
            if(!match.args.empty()&&!command.takesText)continue; // Words that it has no use for: it is not meant.
            rows.push_back({paletteCommandKey(command.key),std::wstring(command.title),std::wstring(command.detail),{},&command});
            continue;
        }
        // Its values are listed once the text can only mean this command; until then one row leads to them.
        if(match.args.empty()&&match.rank!=0&&matches.size()!=1){
            rows.push_back({paletteCommandKey(command.key),std::wstring(command.title),std::wstring(command.detail),
                L"> "+std::wstring(command.aliases.front())+L" ",&command});
            continue;
        }
        for(const auto* choice:matchPaletteChoices(command,match.args))
            rows.push_back({paletteCommandKey(command.key,choice->key),
                std::wstring(command.title)+L": "+std::wstring(choice->title),std::wstring(command.detail),{},&command});
        if(command.id!=PaletteCommandId::scene)continue;
        const auto typed=foldPalette(trimPalette(match.args));
        for(size_t at=0;at<ownScenes.size();++at)
            if(typed.empty()||paletteFit(typed,foldPalette(ownScenes[at]))>=0)
                rows.push_back({paletteCommandKey(command.key,std::wstring(paletteOwnScene)+std::to_wstring(at)),
                    std::wstring(command.title)+L": "+ownScenes[at],L"保存した外観、壁紙、Dock、ウィジェットにします",{},&command});
    }
    return rows;
}

// Where a text after "@" may go.
enum class PaletteTarget { all, none, apps, files, plugin };
struct PaletteProvider {
    std::wstring token; // What is typed after "@" for it.
    std::wstring id;    // Of the plugin; empty for what the app searches itself.
    std::wstring name;  // As shown.
    PaletteTarget target{PaletteTarget::plugin};
    bool operator==(const PaletteProvider&) const=default;
};
struct BuiltInPaletteProvider {
    std::wstring_view token,name;
    PaletteTarget target{};
    std::array<std::wstring_view,3> aliases; // Beside the token.
};
inline constexpr std::array<BuiltInPaletteProvider,2> builtInProviders{{
    {L"app",L"アプリ",PaletteTarget::apps,{L"apps",L"アプリ"}},
    {L"file",L"ファイル",PaletteTarget::files,{L"files",L"ファイル"}}}};
inline std::vector<PaletteProvider> builtInPaletteProviders() {
    std::vector<PaletteProvider> providers;
    for(const auto& provider:builtInProviders)
        providers.push_back({std::wstring(provider.token),{},std::wstring(provider.name),provider.target});
    return providers;
}
// Short names that are not a part of the id they stand for.
struct ProviderShortName { std::wstring_view alias,segment; };
inline constexpr std::array<ProviderShortName,2> providerShortNames{{{L"gh",L"github"},{L"calc",L"calculator"}}};
constexpr std::wstring_view providerSegment(std::wstring_view pluginId) {
    const auto dot=pluginId.rfind(L'.');
    return dot==std::wstring_view::npos?pluginId:pluginId.substr(dot+1);
}
constexpr std::wstring_view providerStem(std::wstring_view segment) {
    constexpr std::wstring_view suffix{L"-search"};
    return segment.size()>suffix.size()&&segment.substr(segment.size()-suffix.size())==suffix?
        segment.substr(0,segment.size()-suffix.size()):segment;
}
// Whether a name typed after "@" means this plugin. Only whole names do: the last part of its id, that part
// without "-search", a short name of the list above, its whole id, or the name it shows without its spaces. The
// parts all ids share ("io", "github", "luardex") therefore name no plugin.
inline bool matchesProviderAlias(std::wstring_view alias,std::wstring_view pluginId,std::wstring_view pluginName) {
    const auto typed=foldPalette(trimPalette(alias));
    if(typed.empty())return false;
    const auto id=foldPalette(pluginId);
    const auto segment=providerSegment(id);
    if(segment.empty())return false;
    if(typed==id||typed==segment||typed==providerStem(segment))return true;
    for(const auto& known:providerShortNames)if(typed==known.alias&&segment==known.segment)return true;
    std::wstring shown;
    for(const auto c:pluginName)if(!paletteSpace(c))shown+=paletteChar(c);
    return !shown.empty()&&typed==shown;
}
inline bool matchesBuiltInProvider(std::wstring_view typed,const BuiltInPaletteProvider& provider) {
    return typed==provider.token||
        std::any_of(provider.aliases.begin(),provider.aliases.end(),[&](std::wstring_view alias){return !alias.empty()&&typed==alias;});
}
// Adds a plugin under the shortest name that nothing before it answers to.
inline void addPaletteProvider(std::vector<PaletteProvider>& providers,std::wstring_view pluginId,std::wstring_view pluginName) {
    const auto id=foldPalette(pluginId);
    const auto segment=providerSegment(id);
    if(segment.empty())return;
    std::wstring_view known=providerStem(segment);
    for(const auto& name:providerShortNames)if(segment==name.segment)known=name.alias;
    for(const auto candidate:{known,segment,std::wstring_view(id)}){
        const bool taken=std::any_of(providers.begin(),providers.end(),[&](const PaletteProvider& other){
                return other.token==candidate||(!other.id.empty()&&matchesProviderAlias(candidate,other.id,other.name));})||
            std::any_of(builtInProviders.begin(),builtInProviders.end(),[&](const BuiltInPaletteProvider& builtIn){
                return matchesBuiltInProvider(candidate,builtIn);});
        if(taken)continue;
        providers.push_back({std::wstring(candidate),std::wstring(pluginId),
            std::wstring(pluginName.empty()?pluginId:pluginName),PaletteTarget::plugin});
        return;
    }
}
// The one provider a finished name means. What the app searches itself comes first, then the name a plugin is
// listed under. A name that two plugins answer to means neither.
inline const PaletteProvider* resolvePaletteProvider(std::wstring_view alias,const std::vector<PaletteProvider>& available) {
    const auto typed=foldPalette(trimPalette(alias));
    if(typed.empty())return nullptr;
    for(const auto& builtIn:builtInProviders){
        if(!matchesBuiltInProvider(typed,builtIn))continue;
        for(const auto& provider:available)if(provider.id.empty()&&provider.target==builtIn.target)return &provider;
        return nullptr;
    }
    for(const auto& provider:available)if(!provider.id.empty()&&provider.token==typed)return &provider;
    const PaletteProvider* found=nullptr;
    for(const auto& provider:available){
        if(provider.id.empty()||!matchesProviderAlias(typed,provider.id,provider.name))continue;
        if(found)return nullptr;
        found=&provider;
    }
    return found;
}
// The providers to offer while a name is typed: those it means first, then those whose name begins with it. All
// of them for no text.
inline std::vector<PaletteProvider> matchProviderHints(std::wstring_view prefix,const std::vector<PaletteProvider>& available) {
    const auto typed=foldPalette(trimPalette(prefix));
    const auto begins=[&](std::wstring_view name){return name.size()>=typed.size()&&name.substr(0,typed.size())==typed;};
    const auto* exact=resolvePaletteProvider(typed,available);
    std::vector<PaletteProvider> hints;
    if(exact)hints.push_back(*exact);
    for(const auto& provider:available){
        if(&provider==exact)continue;
        bool fits=begins(provider.token);
        if(provider.id.empty()){
            for(const auto& builtIn:builtInProviders)if(builtIn.target==provider.target)
                for(const auto alias:builtIn.aliases)fits|=!alias.empty()&&begins(alias);
        }else{
            const auto id=foldPalette(provider.id);
            std::wstring shown;
            for(const auto c:provider.name)if(!paletteSpace(c))shown+=paletteChar(c);
            fits|=begins(providerSegment(id))||begins(shown);
        }
        if(fits)hints.push_back(provider);
    }
    return hints;
}

// Who is searched for a text, and for what. Anything but the one target is given nothing.
struct PaletteRoute {
    PaletteTarget target{PaletteTarget::all};
    std::wstring plugin; // The id, for PaletteTarget::plugin.
    std::wstring token;  // What "@" was followed by, as its provider lists it.
    std::wstring query;  // Empty for PaletteTarget::none.
};
inline PaletteRoute routePaletteInput(const ParsedPaletteInput& parsed,const std::vector<PaletteProvider>& available) {
    if(parsed.mode==PaletteMode::normal)return {PaletteTarget::all,{},{},parsed.query};
    if(parsed.mode==PaletteMode::command||parsed.showingHints)return {PaletteTarget::none,{},{},{}};
    const auto* provider=resolvePaletteProvider(parsed.provider,available);
    if(!provider)return {PaletteTarget::none,{},{},{}};
    return {provider->target,provider->id,provider->token,parsed.query};
}
constexpr bool paletteSearches(const PaletteRoute& route,PaletteTarget source) {
    return route.target==PaletteTarget::all||route.target==source;
}

// The label at the end of a row that says what kind of result it is.
enum class PaletteCategory { command, provider, quickAction, app, file };
inline std::wstring paletteCategoryLabel(PaletteCategory category,std::wstring_view provider={}) {
    switch(category){
    case PaletteCategory::command:return L"コマンド";
    case PaletteCategory::provider:return L"@"+std::wstring(provider);
    case PaletteCategory::quickAction:return L"クイックアクション";
    case PaletteCategory::app:return L"アプリ";
    case PaletteCategory::file:return L"ファイル";
    }
    return {};
}
}
