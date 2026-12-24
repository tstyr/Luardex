// Candidates that plugins offer for the launcher search. They are listed after the built-in results, and a
// chosen one is only named to the plugin that offered it: nothing is launched by the app.
#include "app/app.h"

namespace dx {
namespace {
constexpr size_t searchRowsMax=16; // Over all plugins; one plugin may offer luardex::wire::searchResults.
}

// Sends the typed text to the plugins that may be given it. Text still being composed is not sent.
void App::askSearchPlugins(const std::wstring& query) {
    if(!plugins||toolClosing||query==pluginQuery||composingLauncherText(find))return;
    pluginQuery=query;
    pluginQueryGeneration=plugins->setSearch(query);
}

// The launcher no longer shows a search: plugins are told, and what they offered can no longer be chosen.
void App::endPluginSearch() {
    if(plugins&&!pluginQuery.empty())plugins->setSearch({});
    pluginQuery.clear();
}

std::vector<App::PluginSearchRow> App::pluginSearchRows() const {
    std::vector<PluginSearchRow> rows;
    // Quick actions are matched here: what is typed is not sent to anyone for them.
    if(!latestSearch.empty())for(const auto& action:pluginQuickActions()){
        if(rows.size()>=searchRowsMax)return rows;
        if(!action.enabled||(!matchesSearch(action.label,latestSearch)&&
            !matchesSearch(action.pluginName,latestSearch)))continue;
        const auto told=action.state==PluginQuickActionState::running?std::wstring(L"実行中…"):
            !action.message.empty()?action.message:
            !action.description.empty()?action.description:std::wstring(L"クイックアクション");
        // The second control character keeps it apart from a candidate with the same id.
        rows.push_back({L"\x1f\x1e"+action.plugin+L"\x1f"+action.id,action.plugin,action.id,action.label,
            action.pluginName+L"  ·  "+told,0,action.glyph,true});
    }
    if(pluginQuery.empty()||pluginQuery!=latestSearch)return rows;
    for(const auto& plugin:pluginSeen){
        if(!plugin.search||plugin.search->generation!=pluginQueryGeneration)continue;
        for(const auto& found:plugin.search->results){
            if(rows.size()>=searchRowsMax)return rows;
            auto secondary=plugin.name.empty()?plugin.id:plugin.name;
            for(const auto* part:{&found.category,&found.note})
                if(!part->empty())secondary+=L"  ·  "+*part;
            // The key starts with a control character, which no path or address does.
            rows.push_back({L"\x1f"+plugin.id+L"\x1f"+found.id,plugin.id,found.id,found.title,std::move(secondary),
                plugin.search->generation,found.glyph});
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
    if(pluginSearchRows()!=searchRows)fillResults();
}

// The end of an input method composition may leave the text as it was, with no change to search for.
LRESULT CALLBACK App::searchInputSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if((message==WM_PAINT||message==WM_PRINTCLIENT)&&!GetWindowTextLengthW(hwnd)&&!composingLauncherText(hwnd)){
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
            // Keep space for the EDIT caret when the field has the keyboard focus.
            RECT text=area;
            text.left+=app.lp(2);
            surfaceText(output,cue,text,app.launcherFont(app.font),ui::readable(colors.quiet,colors.text,face));
        };
        if(message==WM_PAINT){bufferedPaint(dc,ps.rcPaint,paint);EndPaint(hwnd,&ps);}
        else paint(dc);
        return 0;
    }
    if(message==WM_IME_STARTCOMPOSITION)SetPropW(hwnd,launcherImeActive,reinterpret_cast<HANDLE>(1));
    if(message==WM_IME_ENDCOMPOSITION){
        const auto result=DefSubclassProc(hwnd,message,w,l);
        RemovePropW(hwnd,launcherImeActive);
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
