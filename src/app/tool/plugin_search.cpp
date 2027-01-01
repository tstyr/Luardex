// Candidates that plugins offer for the launcher search. They are listed after the built-in results, and a
// chosen one is only named to the plugin that offered it: nothing is launched by the app. The rows of the
// commands after ">" and of the providers after "@" are made here as well (app/tool/action_palette.h).
#include "app/app.h"

namespace dx {
namespace {
constexpr size_t searchRowsMax=16; // Over all plugins; one plugin may offer luardex::wire::searchResults.
}

// Which running plugins can be named after "@": those that offer search and are given what is typed. Read only
// while a route is typed, and then every time, so that a plugin that was just stopped is not offered.
void App::readSearchProviders(const std::wstring& typed) {
    if(parsePaletteInput(typed).mode!=PaletteMode::routed)return;
    auto next=builtInPaletteProviders();
    if(plugins){
        if(!widgetUi.deskPlugins)widgetUi.deskPlugins=discoverPlugins(pluginFolder());
        for(const auto& seen:pluginSeen){
            // Include on-demand standby search plugins so @provider hints show them and wake them on demand.
            if(seen.state!=PluginState::running&&!(seen.state==PluginState::idle&&seen.hold==PluginHold::none))continue;
            const auto found=std::find_if(widgetUi.deskPlugins->begin(),widgetUi.deskPlugins->end(),
                [&](const PluginManifestResult& entry){return entry.manifest&&entry.manifest->id==seen.id;});
            if(found==widgetUi.deskPlugins->end()||!found->manifest->offers(L"search")||!found->manifest->has(L"launcher:query"))continue;
            const auto stopped=pluginStoppedPermissions(cfg.pluginStops,seen.id);
            if(std::find(stopped.begin(),stopped.end(),L"launcher:query")!=stopped.end())continue;
            addPaletteProvider(next,seen.id,seen.name.empty()?found->manifest->name:seen.name);
        }
    }
    searchProviders=std::move(next);
}

// Who the text in the box is for. Inside a folder or a filtered list it is only searched there, as it is.
PaletteRoute App::searchRoute(const std::wstring& typed) const {
    if(!globalSearch())return {PaletteTarget::all,{},{},typed};
    return routePaletteInput(parsePaletteInput(typed),searchProviders);
}

// Sends the text to the plugins that may be given it: what is typed in a plain search, what follows "@name " for
// a plugin, and nothing for a command or another provider. Text still being composed is not sent.
void App::askSearchPlugins(const std::wstring& query) {
    if(!plugins||toolClosing||composingLauncherText(find))return;
    const auto route=searchRoute(latestSearch);
    std::vector<std::wstring> targets;
    if(route.target==PaletteTarget::plugin&&!route.plugin.empty())targets.push_back(route.plugin);
    const bool retargeted=targets!=pluginSearchTargets;
    if(retargeted){
        pluginSearchTargets=targets;
        plugins->setSearchTargets(std::move(targets));
    }
    if(query==pluginQuery&&!retargeted)return;
    pluginQuery=query;
    pluginQueryGeneration=plugins->setSearch(query);
}

// The launcher no longer shows a search: plugins are told, and what they offered can no longer be chosen.
void App::endPluginSearch() {
    if(plugins){
        if(!pluginSearchTargets.empty())plugins->setSearchTargets({});
        if(!pluginQuery.empty())plugins->setSearch({});
    }
    pluginSearchTargets.clear();
    pluginQuery.clear();
}

std::vector<App::PluginSearchRow> App::pluginSearchRows() const {
    std::vector<PluginSearchRow> rows;
    // Inside a folder or a filtered list the text is only searched there, as it is.
    const auto parsed=globalSearch()?parsePaletteInput(latestSearch):
        ParsedPaletteInput{PaletteMode::normal,{},{},{},latestSearch,false};
    const auto route=routePaletteInput(parsed,searchProviders);
    if(parsed.mode==PaletteMode::command){
        // Commands of the app itself: matched here, and what is typed for them is sent to nobody.
        std::vector<std::wstring> own;
        for(const auto& each:cfg.ownScenes)own.push_back(each.name);
        for(auto& row:paletteCommandRows(parsed,own)){
            auto told=row.detail;
            // Where it would do nothing now, the row says why.
            switch(row.command->id){
            case PaletteCommandId::privacy:
                told=liveUi.privacy.active()?L"プライバシーシールドをオフにします（今はオンです）":L"プライバシーシールドをオンにします（今はオフです）";
                break;
            case PaletteCommandId::wallpaperPause:if(!videoPlays())told=L"動画の壁紙は再生していません";break;
            case PaletteCommandId::wallpaperResume:
                if(videoPlays())told=L"動画の壁紙は再生中です";
                else if(idleVideo().empty())told=L"止めた動画の壁紙はありません";
                break;
            case PaletteCommandId::wallpaperNext:
                if(cfg.favorites.empty()&&cfg.gallery.empty())told=L"お気に入りにもギャラリーにも壁紙がありません";
                break;
            case PaletteCommandId::widgetArrange:
                if(full||arrangingOff())told=L"いまはウィジェットを並べ直せません";
                break;
            case PaletteCommandId::widgetRaise:
                if(full||arrangingOff())told=L"今のシーンではウィジェットを表示しません";
                else if(!anyWidgetPlaced())told=L"ウィジェットを置いていません。設定を開きます";
                break;
            default:break;
            }
            if(!row.completion.empty())told+=L"  ·  選ぶと候補を表示します";
            rows.push_back({std::move(row.key),{},{},std::move(row.title),std::move(told)});
        }
        return rows;
    }
    if(parsed.mode==PaletteMode::routed&&(route.target==PaletteTarget::none||route.query.empty())){
        // Nothing is searched yet: the providers that can be named, or the one that the text will go to.
        auto hints=matchProviderHints(parsed.provider,searchProviders);
        if(route.target!=PaletteTarget::none)
            std::erase_if(hints,[&](const PaletteProvider& hint){return hint.token!=route.token;});
        else if(hints.empty())hints=searchProviders;
        for(const auto& hint:hints)
            rows.push_back({paletteProviderKey(hint.token),{},{},hint.name,
                (hint.id.empty()?std::wstring{}:hint.id+L"  ·  ")+L"@"+hint.token+L" に続けて入力した語を、ここだけで検索します"});
        return rows;
    }
    const bool everyone=route.target==PaletteTarget::all;
    if(!everyone&&route.target!=PaletteTarget::plugin)return rows; // The apps or the files alone.
    // Quick actions are matched here: what is typed is not sent to anyone for them.
    if(!route.query.empty())for(const auto& action:pluginQuickActions()){
        if(rows.size()>=searchRowsMax)return rows;
        if(!action.enabled||(!everyone&&action.plugin!=route.plugin)||(!matchesSearch(action.label,route.query)&&
            !matchesSearch(action.pluginName,route.query)))continue;
        const auto told=action.state==PluginQuickActionState::running?std::wstring(L"実行中…"):
            !action.message.empty()?action.message:
            !action.description.empty()?action.description:std::wstring(L"クイックアクション");
        // The second control character keeps it apart from a candidate with the same id.
        rows.push_back({std::wstring{paletteKeyLead,paletteActionMark}+action.plugin+paletteKeyLead+action.id,action.plugin,
            action.id,action.label,action.pluginName+L"  ·  "+told,0,action.glyph,true});
    }
    if(pluginQuery.empty()||pluginQuery!=route.query)return rows;
    for(const auto& plugin:pluginSeen){
        // After "@name " only the candidates of the named plugin are listed, whatever the others answered.
        if(!plugin.search||plugin.search->generation!=pluginQueryGeneration||(!everyone&&plugin.id!=route.plugin))continue;
        for(const auto& found:plugin.search->results){
            if(rows.size()>=searchRowsMax)return rows;
            auto secondary=plugin.name.empty()?plugin.id:plugin.name;
            for(const auto* part:{&found.category,&found.note})
                if(!part->empty())secondary+=L"  ·  "+*part;
            // The key starts with a control character, which no path or address does.
            rows.push_back({std::wstring{paletteKeyLead}+plugin.id+paletteKeyLead+found.id,plugin.id,found.id,found.title,
                std::move(secondary),plugin.search->generation,found.glyph});
        }
    }
    return rows;
}

const App::PluginSearchRow* App::searchRow(std::wstring_view key) const {
    const auto found=std::find_if(searchRows.begin(),searchRows.end(),
        [&](const PluginSearchRow& row){return row.key==key;});
    return found==searchRows.end()?nullptr:&*found;
}

// Answers arrive after the list was filled. A newer text is left to the search timer.
void App::refreshPluginSearch() {
    if(!tool||toolClosing||toolType==Tool::settings||!searchVisible()||!globalSearch()||!find||windowText(find)!=latestSearch)return;
    readSearchProviders(latestSearch); // A plugin that stopped can no longer be named.
    if(pluginSearchRows()!=searchRows)fillResults();
}

// The end of an input method composition may leave the text as it was, with no change to search for.
LRESULT CALLBACK App::searchInputSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if((message==WM_PAINT||message==WM_PRINTCLIENT)&&!GetWindowTextLengthW(hwnd)){
        wchar_t cue[256]{};
        SendMessageW(hwnd,EM_GETCUEBANNER,reinterpret_cast<WPARAM>(cue),std::size(cue));
        RECT area{};
        GetClientRect(hwnd,&area);
        PAINTSTRUCT ps{};
        const auto dc=message==WM_PAINT?BeginPaint(hwnd,&ps):reinterpret_cast<HDC>(w);
        const auto colors=app.palette();
        const auto paint=[&](HDC output){
            const auto face=app.launcherFieldColor();
            ui::fill(output,area,face);
            if(composingLauncherText(hwnd))return;
            // Keep space for the EDIT caret when the field has the keyboard focus.
            RECT text=area;
            text.left+=app.lp(2);
            surfaceText(output,cue,text,app.launcherFont(app.font),ui::readable(colors.quiet,colors.text,face));
        };
        if(message==WM_PAINT){bufferedPaint(dc,ps.rcPaint,paint);EndPaint(hwnd,&ps);}
        else paint(dc);
        return 0;
    }
    if(message==WM_IME_STARTCOMPOSITION)return composeOverCue(hwnd,message,w,l);
    if(message==WM_IME_ENDCOMPOSITION){
        const auto result=composeOverCue(hwnd,message,w,l);
        SetTimer(app.bar,searchTimer,1,nullptr);
        return result;
    }
    if(message==WM_NCDESTROY){
        RemovePropW(hwnd,launcherImeActive);
        nameControl(hwnd,{});
        RemoveWindowSubclass(hwnd,searchInputSkin,key);
    }
    return DefSubclassProc(hwnd,message,w,l);
}
} // namespace dx
