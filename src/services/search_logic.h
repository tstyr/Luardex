#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
enum class FileSearchMode { substring, exact };

inline std::wstring fileSearchSql(std::wstring_view text,FileSearchMode mode=FileSearchMode::substring) {
    // In LIKE, %, _ and [ are literal only inside brackets. A ] with no open set is already literal.
    std::wstring literal;
    for(auto c:text){
        if(c==L'\'')literal+=L"''";
        else if(mode==FileSearchMode::substring&&(c==L'%'||c==L'_'||c==L'[')){literal+=L'[';literal+=c;literal+=L']';}
        else literal+=c;
    }
    const auto condition=mode==FileSearchMode::exact?L"= '"+literal+L"'":L"LIKE '%"+literal+L"%'";
    return L"SELECT TOP 18 System.ItemNameDisplay, System.ItemUrl FROM SYSTEMINDEX "
        L"WHERE System.FileName "+condition+
        L" AND System.ItemType <> 'Directory' ORDER BY System.DateModified DESC";
}
// Commonly used short names for apps whose display names are longer or localized. The key is the whole query
// (lower case, without spaces); the values are names to look for in place of it. Typing "vscode" finds
// "Visual Studio Code", yet "vsco" is an ordinary substring search, so nothing unrelated appears while typing.
inline std::vector<std::wstring_view> abbreviationTerms(std::wstring_view query) {
    struct Alias { std::wstring_view key; std::wstring_view names[3]; };
    static constexpr Alias aliases[]{
        {L"vscode",{L"Visual Studio Code"}},{L"vsc",{L"Visual Studio Code"}},{L"vs",{L"Visual Studio"}},
        {L"wt",{L"Windows Terminal",L"ターミナル"}},{L"cmd",{L"Command Prompt",L"コマンド プロンプト"}},
        {L"ps",{L"PowerShell",L"Photoshop"}},{L"pwsh",{L"PowerShell"}},
        {L"ppt",{L"PowerPoint"}},{L"xl",{L"Excel"}},{L"ol",{L"Outlook"}},{L"onenote",{L"OneNote"}},
        {L"ai",{L"Illustrator"}},{L"pr",{L"Premiere"}},{L"ae",{L"After Effects"}},{L"lr",{L"Lightroom"}},
        {L"ff",{L"Firefox"}},{L"gc",{L"Google Chrome"}},{L"chrome",{L"Google Chrome"}},{L"edge",{L"Microsoft Edge"}},
        {L"taskmgr",{L"Task Manager",L"タスク マネージャー"}},{L"calc",{L"Calculator",L"電卓"}},
        {L"notepad",{L"Notepad",L"メモ帳"}},{L"explorer",{L"File Explorer",L"エクスプローラー"}},
        {L"obs",{L"OBS Studio"}},{L"dc",{L"Discord"}},{L"ghd",{L"GitHub Desktop"}},
    };
    std::wstring key;
    for(auto c:query){
        if(c==L' '||c==L'\u3000')continue;
        key+=c>=L'A'&&c<=L'Z'?static_cast<wchar_t>(c-L'A'+L'a'):c;
    }
    std::vector<std::wstring_view> terms;
    for(const auto& alias:aliases)
        if(alias.key==key)for(const auto name:alias.names)if(!name.empty())terms.push_back(name);
    return terms;
}
// Automatic selection follows the first result. An explicit choice follows its identity, even on row 0.
// If that item disappears, leave the list unselected until the user chooses a replacement.
template<class Item>
std::ptrdiff_t keptRow(const std::vector<Item>& before,std::ptrdiff_t selected,
    const std::vector<Item>& after,bool explicitSelection) {
    if(!explicitSelection)return after.empty()?-1:0;
    if(selected<0||static_cast<size_t>(selected)>=before.size())return -1;
    const auto& chosen=before[static_cast<size_t>(selected)];
    for(size_t row=0;row<after.size();++row)
        if(after[row].kind==chosen.kind&&after[row].target==chosen.target)return static_cast<std::ptrdiff_t>(row);
    return -1;
}
}
