#pragma once
#include <cwchar>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

// Which symbols a name or a description of a plugin may not carry: those that change the order text is read in,
// that cannot be seen, or that break a line. The application, LuardexPluginTool and the reader of the list of
// plugins judge by this file. registry/Registry.Common.ps1 says the same for the script that builds the list, and
// both are tested with tests/registry/text-cases.json. docs/plugins.md gives the reasons.
namespace dx {
struct PluginShownText {
    std::wstring text;   // Without what is refused. The same as what was written when nothing is.
    char32_t refused{};  // The first symbol left out, when there is one.
    bool altered{};      // Something was left out. (The symbol can be U+0000.)
    bool blank{};        // Nothing that can be seen is left.
    bool plain() const { return !altered&&!blank; }
};

inline PluginShownText pluginShownText(std::wstring_view written) {
    std::vector<char32_t> points;
    for(size_t at=0;at<written.size();++at){
        char32_t c=written[at];
        if(c>=0xd800&&c<=0xdbff&&at+1<written.size()&&written[at+1]>=0xdc00&&written[at+1]<=0xdfff)
            c=0x10000+((c-0xd800)<<10)+(written[++at]-0xdc00);
        points.push_back(c); // Half of a pair stays as it is and is refused below.
    }
    const auto within=[](char32_t c,char32_t from,char32_t to){return c>=from&&c<=to;};
    const auto hidden=[&](char32_t c){
        return c<32||within(c,0x7f,0x9f)||c==0x00ad||c==0x034f||c==0x061c||c==0x115f||c==0x1160||
            within(c,0x17b4,0x17b5)||c==0x180e||c==0x200b||within(c,0x200e,0x200f)||within(c,0x2028,0x202e)||
            within(c,0x2060,0x2064)||within(c,0x2066,0x206f)||c==0x3164||within(c,0xd800,0xdfff)||c==0xfeff||
            c==0xffa0||within(c,0xfff0,0xfffb)||within(c,0x1bca0,0x1bca3)||within(c,0x1d173,0x1d17a)||
            within(c,0xe0000,0xe007f)||within(c,0xfdd0,0xfdef)||(c&0xfffe)==0xfffe; // The last two are no characters.
    };
    PluginShownText result;
    const auto refuse=[&](char32_t c){
        if(!result.altered)result.refused=c;
        result.altered=true;
    };
    std::vector<char32_t> kept;
    for(size_t at=0;at<points.size();++at){
        const char32_t c=points[at];
        // Tag characters stand only in a flag: U+1F3F4, the tags of a region, U+E007F.
        if(c==0x1f3f4){
            size_t end=at+1;
            while(end<points.size()&&within(points[end],0xe0020,0xe007e))++end;
            if(end>at+1&&end<points.size()&&points[end]==0xe007f){
                kept.insert(kept.end(),points.begin()+at,points.begin()+end+1);
                at=end;
                continue;
            }
        }
        if(hidden(c))refuse(c);
        else kept.push_back(c);
    }
    const auto space=[&](char32_t c){
        return c==0x20||c==0xa0||c==0x1680||within(c,0x2000,0x200a)||c==0x202f||c==0x205f||c==0x3000;
    };
    const auto joiner=[](char32_t c){return c==0x200c||c==0x200d;};
    // A joiner shapes the letters or pictures on both sides of it (joined emoji, Persian, Indic scripts). Anywhere
    // else it is only something that cannot be seen. Judged with the other refused symbols already gone.
    const auto joins=[&](char32_t c){return c>0x7f&&!space(c)&&!joiner(c);};
    bool visible=false;
    for(size_t at=0;at<kept.size();++at){
        const char32_t c=kept[at];
        if(joiner(c)&&!(at>0&&at+1<kept.size()&&joins(kept[at-1])&&joins(kept[at+1]))){
            refuse(c);
            continue;
        }
        // A space, a variation selector or the blank braille pattern shows nothing by itself.
        visible=visible||!(space(c)||joiner(c)||c==0x2800||within(c,0x180b,0x180d)||c==0x180f||
            within(c,0xfe00,0xfe0f)||within(c,0xe0100,0xe01ef));
        if(c<0x10000)result.text+=static_cast<wchar_t>(c);
        else{
            result.text+=static_cast<wchar_t>(0xd800+((c-0x10000)>>10));
            result.text+=static_cast<wchar_t>(0xdc00+((c-0x10000)&0x3ff));
        }
    }
    result.blank=!visible;
    return result;
}

// The text to show for a field of plugin.json, or fallback where nothing to see is left. What is wrong with the
// first such field goes into problem, naming the field and the symbol and never repeating the text: whoever adds
// or makes a plugin is refused with it, and a plugin already there is shown without the symbols.
inline std::wstring pluginFieldText(std::wstring_view written,std::wstring_view fallback,std::wstring_view field,
    std::wstring& problem) {
    const auto shown=pluginShownText(written);
    if(problem.empty()&&!written.empty()){
        if(shown.altered){
            wchar_t symbol[16]{};
            swprintf(symbol,std::size(symbol),L"U+%04X",static_cast<unsigned>(shown.refused));
            problem=L"名前や説明に、見えないか文字の向きを変える記号があります: "+std::wstring(field)+L"（"+symbol+L"）";
        }else if(shown.blank)problem=L"名前や説明に、見える文字がありません: "+std::wstring(field);
    }
    return shown.blank?std::wstring(fallback):shown.text;
}
}
