#include "tools/plugin_drawing.h"

namespace dx::tools {
namespace {
std::wstring inQuotes(std::wstring_view text) { return L" \""+std::wstring(text)+L"\""; }
std::wstring number(double value) {
    wchar_t text[32]{};
    swprintf_s(text,L"%.10g",value);
    return text;
}
std::wstring glyph(wchar_t value) {
    wchar_t text[8]{};
    swprintf_s(text,L"U+%04X",static_cast<unsigned>(value));
    return text;
}
std::wstring colour(const std::optional<COLORREF>& value) {
    if(!value)return {};
    wchar_t text[12]{};
    swprintf_s(text,L" #%02X%02X%02X",static_cast<unsigned>(GetRValue(*value)),static_cast<unsigned>(GetGValue(*value)),
        static_cast<unsigned>(GetBValue(*value)));
    return text;
}
void describe(const ViewNode& node,size_t depth,std::wstring& out) {
    static constexpr const wchar_t* tones[]{L"",L" accent",L" warning",L" danger"};
    static constexpr const wchar_t* styles[]{L"",L" strong",L" title"};
    const auto caption=[&]{return node.text.empty()?std::wstring{}:inQuotes(node.text);};
    const auto id=[&]{return L" "+node.id;};
    std::wstring line;
    switch(node.type){
    case ViewType::column:line=L"column";break;
    case ViewType::row:line=L"row";break;
    case ViewType::group:line=L"group"+caption();break;
    case ViewType::card:line=L"card"+caption();break;
    case ViewType::text:line=L"text"+inQuotes(node.text)+styles[static_cast<size_t>(node.style)];break;
    case ViewType::label:line=L"label"+inQuotes(node.text);break;
    case ViewType::number:line=L"number "+number(node.value)+caption();break;
    case ViewType::icon:line=L"icon "+glyph(node.glyph)+caption();break;
    case ViewType::badge:line=L"badge"+inQuotes(node.text);break;
    case ViewType::separator:line=L"separator";break;
    case ViewType::spacer:line=L"spacer";break;
    case ViewType::progress:line=L"progress "+number(node.value)+caption();break;
    case ViewType::button:line=L"button"+id()+inQuotes(node.text);break;
    case ViewType::toggle:line=L"toggle"+id()+inQuotes(node.text)+(node.on?L" on":L" off");break;
    case ViewType::slider:line=L"slider"+id()+inQuotes(node.text)+L" "+number(node.value)+L" ("+number(node.minimum)+L" to "+
        number(node.maximum)+L")"+(node.valueShown?L"":L" no value");break;
    case ViewType::list:line=L"list"+id()+caption();break;
    case ViewType::image:line=L"image "+std::wstring(luardex::wire::artworkSource)+L" "+number(node.value)+caption();break;
    case ViewType::field:line=L"field"+id()+inQuotes(node.text)+inQuotes(node.typed)+
        (node.hint.empty()?std::wstring{}:L" hint"+inQuotes(node.hint))+(node.live?L" live":L"");break;
    case ViewType::grid:line=L"grid "+std::to_wstring(node.columns)+(node.value>0?L" row "+number(node.value):L"");break;
    case ViewType::chart:
        line=L"chart "+number(node.value)+caption();
        for(const double point:node.points)line+=L" "+number(point);
        break;
    }
    line+=tones[static_cast<size_t>(node.tone)]+colour(node.color);
    if(node.disabled)line+=L" disabled";
    out+=std::wstring(depth*2,L' ')+line+L"\n";
    for(const auto& entry:node.entries)
        out+=std::wstring(depth*2+2,L' ')+L"entry "+entry.id+inQuotes(entry.title)+(entry.detail.empty()?std::wstring{}:inQuotes(entry.detail))+
            (entry.id==node.selected?L" chosen":L"")+L"\n";
    for(size_t i=0;i<node.cells.size();++i){ // One line for each row.
        const auto& cell=node.cells[i];
        const bool first=i%node.columns==0,last=(i+1)%node.columns==0||i+1==node.cells.size();
        if(first)out+=std::wstring(depth*2+2,L' ')+L"cells";
        out+=inQuotes(cell.text)+tones[static_cast<size_t>(cell.tone)]+(cell.strong?L" strong":L"")+(last?L"\n":L"");
    }
    for(const auto& child:node.children)describe(child,depth+1,out);
}
}

std::wstring describeDrawing(const std::vector<PluginItem>& items) {
    std::wstring out;
    for(const auto& item:items){
        switch(item.type){
        case PluginItemType::text:out+=L"text"+inQuotes(item.text);break;
        case PluginItemType::icon:out+=L"icon "+(item.text.empty()?std::wstring{}:glyph(item.text.front()));break;
        case PluginItemType::number:out+=L"number "+number(item.value)+(item.text.empty()?std::wstring{}:inQuotes(item.text));break;
        case PluginItemType::button:out+=L"button "+item.id+inQuotes(item.text)+(item.glyph?L" glyph "+glyph(item.glyph):std::wstring{})+
            (item.panel.empty()?std::wstring{}:L" opens "+item.panel);break;
        }
        out+=colour(item.color)+L"\n";
    }
    return out;
}
std::wstring describeDrawing(const ViewNode& view) {
    std::wstring out;
    describe(view,0,out);
    return out;
}
std::wstring describeDrawing(const std::vector<PluginSearchResult>& results) {
    std::wstring out;
    for(const auto& result:results)
        out+=L"result "+result.id+inQuotes(result.title)+(result.note.empty()?std::wstring{}:inQuotes(result.note))+
            (result.category.empty()?std::wstring{}:inQuotes(result.category))+L"\n";
    return out;
}
}
