#include "graphics/design.h"
#include <d2d1.h>
#include <dwrite_2.h>
#include <gdiplus.h>
#include <initializer_list>
#include <list>

namespace dx::ui {
namespace {
using XY=std::pair<float,float>;
ComPtr<ID2D1Factory> factory;
ComPtr<ID2D1DCRenderTarget> target;
ComPtr<IDWriteFactory2> typography;
ComPtr<IDWriteFontFallback> japaneseFallback;
const wchar_t* japaneseFace{}; // The chosen pair's Japanese face; null keeps the default order.
constexpr wchar_t defaultFace[]=L"Segoe UI";
constexpr std::array japaneseFallbackFaces{L"Yu Gothic UI",L"Meiryo UI"}; // In the order they are tried.
constexpr wchar_t typographyLocale[]=L"ja-JP";
constexpr int unboundedTextExtent=32000;
struct TextLayout {
    std::wstring text, face;
    int size{}, weight{}, width{}, height{};
    UINT flags{};
    ComPtr<IDWriteTextLayout> layout;
};
std::list<TextLayout> layouts;
struct Face {
    std::wstring asked;
    LONG weight{};
    std::wstring family;
    DWRITE_FONT_WEIGHT resolved{};
};
std::list<Face> faces;
Gdiplus::Color color(COLORREF value) {return {GetRValue(value),GetGValue(value),GetBValue(value)};}
void path(Gdiplus::GraphicsPath& result,RECT r,float radius) {
    const float left=static_cast<float>(r.left),top=static_cast<float>(r.top);
    const float w=static_cast<float>(width(r)),h=static_cast<float>(height(r));
    const float d=std::max(1.0f,std::min({radius*2,w,h}));
    result.AddArc(left,top,d,d,180,90);result.AddArc(left+w-d,top,d,d,270,90);
    result.AddArc(left+w-d,top+h-d,d,d,0,90);result.AddArc(left,top+h-d,d,d,90,90);
    result.CloseFigure();
}
HDC passDc{}; // Set while onePass() has a pass open over passArea.
RECT passArea{};
HRESULT prepare(HDC dc,const RECT& rect) {
    // Binding again would break the open pass.
    if(passDc)return E_UNEXPECTED;
    if(!factory){
        const auto status=D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf());
        if(FAILED(status))return status;
    }
    if(!target){
        auto prop=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE),96,96);
        const auto status=factory->CreateDCRenderTarget(&prop,&target);
        if(FAILED(status))return status;
    }
    return target->BindDC(dc,&rect);
}
// Runs draw with its coordinates starting at area's corner, inside the open pass or in a pass of its own.
// Returns what failed; the target is the caller's to recreate.
template<class Draw>
HRESULT inPass(HDC dc,const RECT& area,Draw draw) {
    if(passDc&&dc==passDc){
        target->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(area.left-passArea.left),
            static_cast<float>(area.top-passArea.top)));
        // What a pass of its own would have cut off by binding only this area.
        target->PushAxisAlignedClip(D2D1::RectF(0,0,static_cast<float>(width(area)),static_cast<float>(height(area))),
            D2D1_ANTIALIAS_MODE_ALIASED);
        const auto status=draw();
        target->PopAxisAlignedClip();
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        return status;
    }
    const auto bound=prepare(dc,area);
    if(FAILED(bound))return bound;
    target->BeginDraw();
    const auto drawn=draw();
    const auto ended=target->EndDraw();
    return FAILED(drawn)?drawn:ended;
}
void textError(const wchar_t* operation,HRESULT status) {
    const auto message=std::wstring(L"Luardex typography: ")+operation+L" failed ("+errorHex(status)+L")\n";
    OutputDebugStringW(message.c_str());
}
HRESULT createJapaneseFallback() {
    constexpr DWRITE_UNICODE_RANGE ranges[]{
        {0x3000,0x30ff}, // CJK punctuation, hiragana and katakana
        {0x31f0,0x31ff}, {0xff01,0xff9f}, {0x1aff0,0x1b16f}, // Additional kana and full-width forms
        {0x3400,0x4dbf}, {0x4e00,0x9fff}, {0xf900,0xfaff}, {0x20000,0x2fa1f}
    };
    std::vector<const wchar_t*> families(japaneseFallbackFaces.begin(),japaneseFallbackFaces.end());
    if(japaneseFace)families.insert(families.begin(),japaneseFace);
    ComPtr<IDWriteFontFallbackBuilder> builder;
    ComPtr<IDWriteFontFallback> systemFallback;
    HRESULT status=typography->CreateFontFallbackBuilder(&builder);
    if(FAILED(status))return status;
    status=builder->AddMapping(ranges,static_cast<UINT32>(std::size(ranges)),families.data(),
        static_cast<UINT32>(std::size(families)),nullptr,typographyLocale,nullptr,1.f);
    if(FAILED(status))return status;
    status=typography->GetSystemFontFallback(&systemFallback);
    if(FAILED(status))return status;
    status=builder->AddMappings(systemFallback.Get());
    if(FAILED(status))return status;
    return builder->CreateFontFallback(&japaneseFallback);
}
void loadJapaneseFallback() {
    // DirectWrite uses the system mappings when no custom fallback is set.
    const auto status=createJapaneseFallback();
    if(FAILED(status))textError(L"create Japanese font fallback",status);
}
bool typographyReady() {
    if(typography)return true;
    const auto status=DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory2),
        reinterpret_cast<IUnknown**>(typography.GetAddressOf()));
    if(FAILED(status)){
        textError(L"create DirectWrite factory",status);
        return false;
    }
    loadJapaneseFallback();
    return true;
}
// Settings and HFONTs name faces as GDI does ("Yu Gothic UI Semibold"); DirectWrite wants a family and a weight.
bool gdiFace(const LOGFONTW& font,Face& result) {
    if(!typographyReady())return false;
    ComPtr<IDWriteGdiInterop> interop;ComPtr<IDWriteFont> match;ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteLocalizedStrings> names;
    if(FAILED(typography->GetGdiInterop(&interop))||FAILED(interop->CreateFontFromLOGFONT(&font,&match))||
        FAILED(match->GetFontFamily(&family))||FAILED(family->GetFamilyNames(&names)))return false;
    UINT32 index=0;BOOL found=FALSE;
    if(FAILED(names->FindLocaleName(L"en-us",&index,&found))||!found)index=0;
    wchar_t name[128]{};
    if(FAILED(names->GetString(index,name,128)))return false;
    result={font.lfFaceName,font.lfWeight,name,match->GetWeight()};
    return true;
}
bool drawable(const std::wstring& name) {
    LOGFONTW wanted{};wanted.lfWeight=FW_NORMAL;
    wcsncpy_s(wanted.lfFaceName,name.c_str(),_TRUNCATE);
    Face match;
    return !name.empty()&&gdiFace(wanted,match);
}
const FacePair* facePair(std::wstring_view name) {return name==robotoNoto.name?&robotoNoto:nullptr;}
const Face& face(const LOGFONTW& font) {
    for(const auto& known:faces)if(known.weight==font.lfWeight&&known.asked==font.lfFaceName)return known;
    Face result;
    if(!gdiFace(font,result))result={font.lfFaceName,font.lfWeight,defaultFace,
        font.lfWeight?static_cast<DWRITE_FONT_WEIGHT>(std::clamp<LONG>(font.lfWeight,100,950)):
            DWRITE_FONT_WEIGHT_NORMAL};
    return faces.emplace_back(std::move(result));
}
bool fitsFirstLine(IDWriteTextLayout& layout,float height) {
    DWRITE_TEXT_METRICS metrics{};
    auto status=layout.GetMetrics(&metrics);
    if(FAILED(status)){
        textError(L"measure wrapped text",status);
        return false;
    }
    if(metrics.height<=height)return true;
    // DirectWrite can show part of the first line even with vertical trimming enabled.
    std::vector<DWRITE_LINE_METRICS> lines(metrics.lineCount);
    UINT32 count{};
    status=layout.GetLineMetrics(lines.data(),metrics.lineCount,&count);
    if(FAILED(status)){
        textError(L"measure wrapped lines",status);
        return false;
    }
    return count&&lines.front().height<=height;
}
IDWriteTextLayout* textLayout(std::wstring_view input,HFONT font,int w,int h,UINT flags) {
    LOGFONTW description{};
    if(GetObjectW(font,sizeof(description),&description)!=sizeof(description))return nullptr;
    const int size=std::max(1,static_cast<int>(std::abs(description.lfHeight)));
    const UINT options=flags&(DT_CENTER|DT_RIGHT|DT_VCENTER|DT_BOTTOM|DT_END_ELLIPSIS|DT_WORDBREAK);
    auto found=std::find_if(layouts.begin(),layouts.end(),[&](const auto& row) {
        return row.size==size&&row.weight==description.lfWeight&&row.width==w&&row.height==h&&
            row.flags==options&&row.face==description.lfFaceName&&row.text==input;
    });
    if(found!=layouts.end()){
        layouts.splice(layouts.begin(),layouts,found);
        return layouts.front().layout.Get();
    }
    if(!typographyReady())return nullptr;
    const auto& drawn=face(description);
    ComPtr<IDWriteTextFormat> format;
    const auto formatStatus=typography->CreateTextFormat(drawn.family.c_str(),nullptr,drawn.resolved,
        DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,static_cast<float>(size),typographyLocale,&format);
    if(FAILED(formatStatus)){
        textError(L"create text format",formatStatus);
        return nullptr;
    }
    if(japaneseFallback){
        ComPtr<IDWriteTextFormat1> format1;
        auto status=format.As(&format1);
        if(SUCCEEDED(status))status=format1->SetFontFallback(japaneseFallback.Get());
        if(FAILED(status))textError(L"apply Japanese font fallback",status);
    }
    format->SetWordWrapping(options&DT_WORDBREAK?DWRITE_WORD_WRAPPING_WRAP:DWRITE_WORD_WRAPPING_NO_WRAP);
    // DirectWrite's natural line spacing accommodates the ascent and descent of fallback glyphs.
    format->SetTextAlignment(options&DT_CENTER?DWRITE_TEXT_ALIGNMENT_CENTER:options&DT_RIGHT?
        DWRITE_TEXT_ALIGNMENT_TRAILING:DWRITE_TEXT_ALIGNMENT_LEADING);
    format->SetParagraphAlignment(options&DT_VCENTER?DWRITE_PARAGRAPH_ALIGNMENT_CENTER:options&DT_BOTTOM?
        DWRITE_PARAGRAPH_ALIGNMENT_FAR:DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    if(options&(DT_WORDBREAK|DT_END_ELLIPSIS)){
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
        ComPtr<IDWriteInlineObject> sign;
        if(options&DT_END_ELLIPSIS){
            const auto status=typography->CreateEllipsisTrimmingSign(format.Get(),&sign);
            if(FAILED(status))textError(L"create ellipsis",status);
        }
        const auto status=format->SetTrimming(&trim,sign.Get());
        if(FAILED(status))textError(L"set text trimming",status);
    }
    ComPtr<IDWriteTextLayout> layout;
    const auto status=typography->CreateTextLayout(input.data(),static_cast<UINT32>(input.size()),format.Get(),
        static_cast<float>(w),static_cast<float>(h),&layout);
    if(FAILED(status)){
        textError(L"create text layout",status);
        return nullptr;
    }
    if((options&DT_WORDBREAK)&&h!=unboundedTextExtent&&!fitsFirstLine(*layout.Get(),static_cast<float>(h)))layout.Reset();
    if(layouts.size()>=112)layouts.pop_back();
    layouts.push_front({std::wstring(input),description.lfFaceName,size,static_cast<int>(description.lfWeight),w,h,options,std::move(layout)});
    return layouts.front().layout.Get();
}
// DirectWrite breaks at line ends even without wrapping; a single line shows them as spaces.
std::wstring_view oneLine(std::wstring_view value,std::wstring& flat) {
    if(value.find_first_of(L"\r\n\t")==std::wstring_view::npos)return value;
    flat=value;
    std::replace_if(flat.begin(),flat.end(),[](wchar_t c){return c==L'\r'||c==L'\n'||c==L'\t';},L' ');
    return flat;
}
}
COLORREF mix(COLORREF a,COLORREF b,double amount) {
    const auto ch=[&](BYTE x,BYTE y){return static_cast<BYTE>(std::lround(x+(y-x)*std::clamp(amount,0.0,1.0)));};
    return RGB(ch(GetRValue(a),GetRValue(b)),ch(GetGValue(a),GetGValue(b)),ch(GetBValue(a),GetBValue(b)));
}
double contrast(COLORREF a,COLORREF b) {
    const auto light=[](COLORREF color) {
        const auto linear=[](BYTE channel) {const double v=channel/255.;return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);};
        return .2126*linear(GetRValue(color))+.7152*linear(GetGValue(color))+.0722*linear(GetBValue(color));
    };
    const double first=light(a),second=light(b);
    return (std::max(first,second)+.05)/(std::min(first,second)+.05);
}
COLORREF readable(COLORREF color,COLORREF towards,COLORREF under,double least) {
    constexpr int steps=16;
    for(int step=0;step<steps;++step)
        if(const auto tried=mix(color,towards,static_cast<double>(step)/steps);contrast(tried,under)>=least)return tried;
    return towards;
}
void fill(HDC dc,RECT area,COLORREF color) {
    HBRUSH brush=CreateSolidBrush(color);FillRect(dc,&area,brush);DeleteObject(brush);
}
const FacePair* installedPair(std::wstring_view name) {
    const auto pair=facePair(name);
    return pair&&drawable(pair->latin)&&drawable(pair->japanese)?pair:nullptr;
}
std::wstring installedFace(const std::wstring& name) {
    const auto pair=facePair(name);
    const std::wstring wanted=pair?pair->latin:name;
    return drawable(wanted)?wanted:std::wstring(defaultFace);
}
void useJapaneseFace(std::wstring_view name) {
    const auto pair=facePair(name);
    const auto wanted=pair?pair->japanese:nullptr;
    if(wanted==japaneseFace)return;
    japaneseFace=wanted;
    layouts.clear();
    japaneseFallback.Reset();
    // Otherwise typographyReady() makes it with the factory.
    if(typography)loadJapaneseFallback();
}
namespace {
HFONT inputFont(const std::wstring& name,int size,int weight,DWORD quality) {
    return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
        quality,DEFAULT_PITCH,name.c_str());
}
struct InputTraits {bool japanese{},smooth{true};};
// Whether the face has Japanese of its own, and whether it lets GDI smooth it in grey at that size.
InputTraits inputTraits(const std::wstring& name,int size) {
    InputTraits result;
    const auto dc=CreateCompatibleDC(nullptr);
    if(!dc)return result;
    if(const auto font=inputFont(name,size,FW_NORMAL,ANTIALIASED_QUALITY)){
        const auto previous=SelectObject(dc,font);
        constexpr wchar_t sample[]{0x3042,0x30a2,0x8a2d}; // Hiragana, katakana and a kanji.
        std::array<WORD,std::size(sample)> glyphs{};
        result.japanese=GetGlyphIndicesW(dc,sample,static_cast<int>(std::size(sample)),glyphs.data(),
            GGI_MARK_NONEXISTING_GLYPHS)!=GDI_ERROR&&std::ranges::find(glyphs,WORD{0xffff})==glyphs.end();
        // The gasp table: a version and a count, then the largest size and the flags of each range, big-endian.
        constexpr DWORD gasp=0x70736167;
        constexpr int greyFlag=2;
        const DWORD bytes=GetFontData(dc,gasp,0,nullptr,0);
        if(bytes!=GDI_ERROR&&bytes>=8){
            std::vector<BYTE> table(bytes);
            if(GetFontData(dc,gasp,0,table.data(),bytes)==bytes)
                for(size_t at=4;at+4<=table.size();at+=4)
                    if(size<=(table[at]<<8|table[at+1])){result.smooth=(table[at+3]&greyFlag)!=0;break;}
        }
        SelectObject(dc,previous);
        DeleteObject(font);
    }
    DeleteDC(dc);
    return result;
}
}
HFONT createInputFont(const std::wstring& name,int size,int weight) {
    const auto pair=installedPair(name);
    std::wstring chosen=pair?pair->japanese:installedFace(name);
    auto traits=inputTraits(chosen,size);
    if(!traits.japanese)
        for(const auto fallback:japaneseFallbackFaces)
            if(drawable(fallback)){
                chosen=fallback;
                traits=inputTraits(chosen,size);
                break;
            }
    // ClearType smooths at the sizes for which a face, such as Meiryo UI, turns grey smoothing off.
    return inputFont(chosen,size,weight,traits.smooth?ANTIALIASED_QUALITY:CLEARTYPE_QUALITY);
}
std::vector<std::wstring> orderFaces(std::vector<std::wstring> found,std::span<const wchar_t* const> preferred) {
    std::sort(found.begin(),found.end());
    found.erase(std::unique(found.begin(),found.end()),found.end());
    std::vector<std::wstring> ordered;
    ordered.reserve(found.size());
    for(const auto name:preferred){
        const auto at=std::lower_bound(found.begin(),found.end(),name);
        if(at==found.end()||*at!=name)continue;
        ordered.push_back(std::move(*at));
        found.erase(at);
    }
    std::stable_sort(found.begin(),found.end(),[](const std::wstring& a,const std::wstring& b) {
        const int order=CompareStringEx(LOCALE_NAME_USER_DEFAULT,LINGUISTIC_IGNORECASE|SORT_DIGITSASNUMBERS,
            a.c_str(),-1,b.c_str(),-1,nullptr,nullptr,0);
        return order?order==CSTR_LESS_THAN:a<b;
    });
    ordered.insert(ordered.end(),std::make_move_iterator(found.begin()),std::make_move_iterator(found.end()));
    return ordered;
}
std::vector<std::wstring> installedFaces(std::span<const wchar_t* const> preferred) {
    std::vector<std::wstring> found;
    const auto screen=GetDC(nullptr);
    if(!screen){
        textError(L"open the screen to list fonts",HRESULT_FROM_WIN32(GetLastError()));
        return {};
    }
    LOGFONTW every{};every.lfCharSet=DEFAULT_CHARSET;
    // One call per family and character set; only outline fonts reach DirectWrite.
    EnumFontFamiliesExW(screen,&every,[](const LOGFONTW* font,const TEXTMETRICW* metrics,DWORD type,LPARAM context) {
        const std::wstring_view name=font->lfFaceName;
        if(name.empty()||name.front()==L'@'||font->lfCharSet==SYMBOL_CHARSET||(type&RASTER_FONTTYPE))return 1;
        const bool outline=(type&TRUETYPE_FONTTYPE)||
            (reinterpret_cast<const NEWTEXTMETRICW*>(metrics)->ntmFlags&(NTM_PS_OPENTYPE|NTM_TT_OPENTYPE));
        if(outline)reinterpret_cast<std::vector<std::wstring>*>(context)->emplace_back(name);
        return 1;
    },reinterpret_cast<LPARAM>(&found),0);
    ReleaseDC(nullptr,screen);
    if(!found.empty()&&installedPair(robotoNoto.name))found.emplace_back(robotoNoto.name);
    auto ordered=orderFaces(std::move(found),preferred);
    if(!typographyReady())return {};
    ComPtr<IDWriteGdiInterop> interop;
    if(const auto status=typography->GetGdiInterop(&interop);FAILED(status)){
        textError(L"open GDI interop to list fonts",status);
        return {};
    }
    // A name the drawing path would replace with Segoe UI is not offered. Icon fonts such as
    // Segoe Fluent Icons do not report the symbol character set, but DirectWrite marks them.
    std::erase_if(ordered,[&](const std::wstring& name) {
        if(facePair(name))return false;
        LOGFONTW wanted{};wanted.lfWeight=FW_NORMAL;
        wcsncpy_s(wanted.lfFaceName,name.c_str(),_TRUNCATE);
        Face drawn;ComPtr<IDWriteFont> match;
        return !gdiFace(wanted,drawn)||FAILED(interop->CreateFontFromLOGFONT(&wanted,&match))||match->IsSymbolFont();
    });
    return ordered;
}
SIZE textSize(std::wstring_view value,HFONT font,int wrapWidth) {
    if(value.empty())return {};
    std::wstring flat;
    if(!wrapWidth)value=oneLine(value,flat);
    if(auto layout=textLayout(value,font,wrapWidth?wrapWidth:unboundedTextExtent,
        unboundedTextExtent,wrapWidth?DT_WORDBREAK:0)){
        DWRITE_TEXT_METRICS metrics{};
        const auto status=layout->GetMetrics(&metrics);
        if(SUCCEEDED(status))return {static_cast<LONG>(std::ceil(metrics.widthIncludingTrailingWhitespace)),
            static_cast<LONG>(std::ceil(metrics.height))};
        textError(L"measure text layout",status);
    }
    return {};
}
int textWidth(std::wstring_view value,HFONT font) {return textSize(value,font).cx;}
void card(HDC dc,RECT area,int radius,COLORREF background,COLORREF stroke) {
    if(width(area)<=1||height(area)<=1)return;
    --area.right;--area.bottom;
    Gdiplus::Graphics graphics(dc);graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath geometry;path(geometry,area,static_cast<float>(radius));
    if(background!=CLR_INVALID){Gdiplus::SolidBrush fill(color(background));graphics.FillPath(&fill,&geometry);}
    if(stroke!=CLR_INVALID){Gdiplus::Pen pen(color(stroke),1.0f);graphics.DrawPath(&pen,&geometry);}
}
void shadedCard(HDC dc,RECT area,int radius,COLORREF top,COLORREF bottom) {
    if(width(area)<=1||height(area)<=1)return;
    --area.right;--area.bottom;
    Gdiplus::Graphics graphics(dc);graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath geometry;path(geometry,area,static_cast<float>(radius));
    // A pixel larger than the card: the brush repeats, and its first row would show at the last one.
    const Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(0,static_cast<float>(area.top)-1),
        Gdiplus::PointF(0,static_cast<float>(area.bottom)+1),color(top),color(bottom));
    graphics.FillPath(&brush,&geometry);
}
void knob(HDC dc,RECT area,COLORREF under) {
    const int radius=height(area)/2;
    RECT shade=area;OffsetRect(&shade,0,std::max(1,height(area)/14));
    card(dc,shade,radius,mix(under,RGB(0,0,0),.28));
    card(dc,area,radius,RGB(255,255,255));
}
COLORREF strong(COLORREF accent,COLORREF under) {
    double h=0,s=0,l=0;
    const double r=GetRValue(accent)/255.,g=GetGValue(accent)/255.,b=GetBValue(accent)/255.;
    const double high=std::max({r,g,b}),low=std::min({r,g,b}),spread=high-low;
    if(spread>0){
        l=(high+low)/2;
        s=spread/(1-std::abs(2*l-1));
        h=high==r?std::fmod((g-b)/spread+6,6):high==g?(b-r)/spread+2:(r-g)/spread+4;
    }
    s=spread>0?std::clamp(s,.35,.7):0;
    const auto at=[&](double light){
        const double part=(1-std::abs(2*light-1))*s,middle=part*(1-std::abs(std::fmod(h,2)-1)),base=light-part/2;
        const std::array<std::array<double,3>,6> sides{{{part,middle,0},{middle,part,0},{0,part,middle},{0,middle,part},{middle,0,part},{part,0,middle}}};
        const auto& side=sides[static_cast<size_t>(std::clamp(static_cast<int>(h),0,5))];
        const auto channel=[&](double value){return static_cast<int>(std::lround(std::clamp(value+base,0.,1.)*255));};
        return RGB(channel(side[0]),channel(side[1]),channel(side[2]));
    };
    // From the middle towards what stands out from the ground: lighter on a dark one, darker on a light one.
    const double step=contrast(RGB(255,255,255),under)>contrast(RGB(0,0,0),under)?.02:-.02;
    double light=.42;
    while(contrast(at(light),under)<3.2&&light>.08&&light<.92)light+=step;
    return at(light);
}
void cardPart(HDC dc,RECT area,int radius,int wide,COLORREF value) {
    if(width(area)<=1||height(area)<=1||wide<=0)return;
    Gdiplus::Graphics graphics(dc);graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    graphics.SetClip(Gdiplus::Rect(area.left,area.top,wide,static_cast<int>(height(area))));
    Gdiplus::GraphicsPath geometry;path(geometry,area,static_cast<float>(radius));
    Gdiplus::SolidBrush brush(color(value));graphics.FillPath(&brush,&geometry);
}
void bolt(HDC dc,RECT area,COLORREF value) {
    if(width(area)<=1||height(area)<=1)return;
    Gdiplus::Graphics graphics(dc);graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    const auto at=[&](float x,float y){
        return Gdiplus::PointF(static_cast<float>(area.left)+x*static_cast<float>(width(area)),
            static_cast<float>(area.top)+y*static_cast<float>(height(area)));
    };
    const Gdiplus::PointF shape[]{at(.62f,0),at(.05f,.57f),at(.45f,.57f),at(.36f,1),at(.95f,.4f),at(.54f,.4f)};
    Gdiplus::SolidBrush brush(color(value));graphics.FillPolygon(&brush,shape,static_cast<int>(std::size(shape)));
}
namespace {LabelLog* labelLog{};}
LabelLog::LabelLog() {labelLog=this;}
LabelLog::~LabelLog() {labelLog=nullptr;}
LabelLog* LabelLog::current() {return labelLog;}
LabelOrigin::LabelOrigin(const RECT& part) {
    if(labelLog)previous=std::exchange(labelLog->origin,{labelLog->origin.x+part.left,labelLog->origin.y+part.top});
}
LabelOrigin::~LabelOrigin() {if(labelLog)labelLog->origin=previous;}
void label(HDC dc,std::wstring_view value,RECT area,HFONT font,COLORREF color,UINT flags) {
    if(value.empty()||width(area)<=0||height(area)<=0)return;
    if(labelLog){
        OffsetRect(&area,labelLog->origin.x,labelLog->origin.y);
        labelLog->entries.push_back({std::wstring(value),area});
        return;
    }
    std::wstring flat;
    if(flags&DT_SINGLELINE)value=oneLine(value,flat);
    auto layout=textLayout(value,font,width(area),height(area),flags);
    if(!layout)return;
    for(int attempt=0;attempt<2;++attempt){
        const auto status=inPass(dc,area,[&]{
            ComPtr<ID2D1SolidColorBrush> brush;
            const auto made=target->CreateSolidColorBrush(D2D1::ColorF(GetRValue(color)/255.f,
                GetGValue(color)/255.f,GetBValue(color)/255.f),&brush);
            if(FAILED(made))return made;
            target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            target->DrawTextLayout(D2D1::Point2F(0,0),layout,brush.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
            return S_OK;
        });
        if(SUCCEEDED(status))return;
        // In an open pass onePass() recreates the target, as the pass ends.
        const bool recreate=status==D2DERR_RECREATE_TARGET&&!passDc;
        if(!recreate||attempt>0)textError(L"draw text layout",status);
        if(!recreate)return;
        target.Reset();
    }
}
void signal(HDC dc,RECT area,int bars,COLORREF tint,COLORREF rest) {
    if(width(area)<=1||height(area)<=1||FAILED(prepare(dc,area)))return;
    const auto ink=[](COLORREF value){return D2D1::ColorF(GetRValue(value)/255.0f,GetGValue(value)/255.0f,GetBValue(value)/255.0f);};
    ComPtr<ID2D1SolidColorBrush> brush;if(FAILED(target->CreateSolidColorBrush(ink(tint),&brush)))return;
    const float scale=std::min(width(area),height(area))/24.0f,stroke=std::max(1.25f,1.7f*scale);
    constexpr float centerX=12.f,centerY=19.f,diagonal=.70710678f;
    target->BeginDraw();
    for(int arc=3;arc>=1;--arc){
        const float radius=1.f+4.f*arc,reach=radius*diagonal;
        ComPtr<ID2D1PathGeometry> line;
        ComPtr<ID2D1GeometrySink> sink;
        if(FAILED(factory->CreatePathGeometry(&line))||FAILED(line->Open(&sink)))continue;
        sink->BeginFigure(D2D1::Point2F((centerX-reach)*scale,(centerY-reach)*scale),D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F((centerX+reach)*scale,(centerY-reach)*scale),
            D2D1::SizeF(radius*scale,radius*scale),0,D2D1_SWEEP_DIRECTION_CLOCKWISE,D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        brush->SetColor(ink(arc<=bars?tint:rest));
        if(SUCCEEDED(sink->Close()))target->DrawGeometry(line.Get(),brush.Get(),stroke);
    }
    brush->SetColor(ink(tint));
    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(centerX*scale,centerY*scale),1.3f*scale,1.3f*scale),brush.Get());
    const auto status=target->EndDraw();
    if(status==D2DERR_RECREATE_TARGET)target.Reset();
}

void onePass(HDC dc,const RECT& area,const std::function<void()>& draw) {
    struct Open {
        ~Open(){if(passDc){passDc=nullptr;target->EndDraw();}} // Only when draw threw.
    };
    for(int attempt=0;attempt<2;++attempt){
        auto status=prepare(dc,area);
        if(FAILED(status))break;
        {
            const Open open;
            target->BeginDraw();
            passDc=dc;passArea=area;
            draw();
            passDc=nullptr;
            status=target->EndDraw();
        }
        if(SUCCEEDED(status))return;
        if(status!=D2DERR_RECREATE_TARGET){textError(L"draw pass",status);return;}
        target.Reset();
    }
    draw(); // Each call tries a pass of its own.
}
namespace {
void drawGlyph(Glyph glyph,RECT area,const ComPtr<ID2D1SolidColorBrush>& brush);
}
void icon(HDC dc,Glyph glyph,RECT area,COLORREF value) {
    if(width(area)<=1||height(area)<=1)return;
    const auto status=inPass(dc,area,[&]{
        const auto tint=D2D1::ColorF(GetRValue(value)/255.0f,GetGValue(value)/255.0f,GetBValue(value)/255.0f);
        ComPtr<ID2D1SolidColorBrush> brush;
        const auto made=target->CreateSolidColorBrush(tint,&brush);
        if(SUCCEEDED(made))drawGlyph(glyph,area,brush);
        return made;
    });
    if(status==D2DERR_RECREATE_TARGET&&!passDc)target.Reset();
}
namespace {
void drawGlyph(Glyph glyph,RECT area,const ComPtr<ID2D1SolidColorBrush>& brush) {
    const float sx=width(area)/24.0f,sy=height(area)/24.0f;
    auto point=[&](float x,float y){return D2D1::Point2F(x*sx,y*sy);};
    const float stroke=std::max(1.25f,1.7f*std::min(sx,sy));
    auto line=[&](XY a,XY b){target->DrawLine(point(a.first,a.second),point(b.first,b.second),brush.Get(),stroke);};
    auto poly=[&](std::initializer_list<XY> pts){
        if(pts.size()<2)return;
        for(auto first=pts.begin(),second=first+1;second!=pts.end();++first,++second)line(*first,*second);
    };
    auto ell=[&](float x,float y,float rx,float ry){target->DrawEllipse(D2D1::Ellipse(point(x,y),rx*sx,ry*sy),brush.Get(),stroke);};
    auto dot=[&](float x,float y,float radius){target->FillEllipse(D2D1::Ellipse(point(x,y),radius*sx,radius*sy),brush.Get());};
    auto rect=[&](float x,float y,float w,float h,float r=2){
        target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x*sx,y*sy,(x+w)*sx,(y+h)*sy),r*sx,r*sy),brush.Get(),stroke);
    };
    switch(glyph){
    case Glyph::search:ell(10.5f,10.5f,5.8f,5.8f);line({15,15},{20,20});break;
    case Glyph::workspaces:rect(3,5,14,12);poly({{19,8},{21,8},{21,20},{7,20}});line({3,8},{17,8});break;
    case Glyph::music:poly({{9,17},{9,6},{19,4},{19,15}});line({9,9},{19,7});ell(6.5f,17.6f,2.6f,1.9f);ell(16.5f,15.6f,2.6f,1.9f);break;
    case Glyph::chart:rect(3,4,18,16);poly({{5,14},{8,14},{10,9},{13,16},{15,11},{19,11}});break;
    case Glyph::clock:ell(12,12,8,8);poly({{12,7},{12,12},{15.5f,14}});break;
    case Glyph::bell:poly({{5,17},{7,14},{7,10},{8,7},{10,5},{14,5},{16,7},{17,10},{17,14},{19,17},{5,17}});ell(12,19.5f,1.5f,1);break;
    case Glyph::controls:poly({{3,7},{8,7}});line({13,7},{21,7});ell(10.5f,7,2.5f,2.5f);line({3,17},{11,17});line({16,17},{21,17});ell(13.5f,17,2.5f,2.5f);break;
    case Glyph::wallpaper:rect(3,4,18,16,3);ell(9,9,1.5f,1.5f);poly({{4,17},{9,13},{12,16},{16,11},{20,15}});break;
    case Glyph::cloud:poly({{6,18},{3.5f,16},{3.5f,13},{5.5f,11},{8,11},{9,8},{12,6},{15,6},{17,8},{18,11},{20,12},{21,14},{20,17},{18,18},{6,18}});break;
    case Glyph::bug:
        ell(12,14.5f,4.6f,5.4f);ell(12,7.4f,2.5f,2.1f);line({12,10.2f},{12,19.6f});
        for(float side:{-1.f,1.f}){
            line({12+side*4.3f,12},{12+side*8,10.2f});line({12+side*4.6f,15},{12+side*8.4f,15});
            line({12+side*4.1f,18},{12+side*7.6f,20.4f});line({12+side*1.4f,5.6f},{12+side*3.4f,3.2f});
        }
        break;
    case Glyph::droplet:
        poly({{12,3},{17.2f,10},{18,13.5f},{17,16.5f},{14.5f,19},{12,19.5f},{9.5f,19},{7,16.5f},{6,13.5f},{6.8f,10},{12,3}});break;
    case Glyph::lock:rect(5.5f,10.5f,13,9.5f,2);poly({{8.5f,10.5f},{8.5f,7.5f},{10,5},{14,5},{15.5f,7.5f},{15.5f,10.5f}});break;
    case Glyph::mouse:rect(6.5f,3,11,18,5.5f);line({12,6.5f},{12,10});break;
    case Glyph::phone:rect(6.5f,2.5f,11,19,2.5f);line({10.5f,18.5f},{13.5f,18.5f});break;
    case Glyph::gamepad:rect(2.5f,7,19,11,5);line({7.5f,10},{7.5f,15});line({5,12.5f},{10,12.5f});dot(15,14,1.1f);dot(17.8f,11,1.1f);break;
    case Glyph::list:for(float y:{6.f,12.f,18.f}){dot(5,y,1.2f);line({9,y},{20,y});}break;
    case Glyph::apps:case Glyph::grid:for(float y:{4.f,13.f})for(float x:{4.f,13.f})rect(x,y,7,7,1.5f);break;
    case Glyph::dock: // A screen with the apps that stand along its lower edge.
        rect(2.5f,4,19,16,3);
        for(float x:{6.f,10.5f,15.f})target->FillRectangle(D2D1::RectF(x*sx,13.6f*sy,(x+3)*sx,16.6f*sy),brush.Get());
        break;
    case Glyph::widgets:rect(3,4,8.5f,16,1.8f);for(float y:{4.f,13.5f})rect(14.5f,y,6.5f,6.5f,1.5f);break;
    case Glyph::wifi:{
        ComPtr<ID2D1PathGeometry> arcs;
        ComPtr<ID2D1GeometrySink> sink;
        if(SUCCEEDED(factory->CreatePathGeometry(&arcs))&&SUCCEEDED(arcs->Open(&sink))){
            constexpr float centerX=12.f,centerY=19.f,diagonal=.70710678f;
            for(float radius:{13.f,9.f,5.f}){
                const float reach=radius*diagonal;
                sink->BeginFigure(point(centerX-reach,centerY-reach),D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc(D2D1::ArcSegment(point(centerX+reach,centerY-reach),
                    D2D1::SizeF(radius*sx,radius*sy),0,D2D1_SWEEP_DIRECTION_CLOCKWISE,D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            }
            if(SUCCEEDED(sink->Close()))target->DrawGeometry(arcs.Get(),brush.Get(),stroke);
        }
        dot(12,19,1.3f);
        break;
    }
    case Glyph::ethernet:
        rect(2.5f,4.5f,19,15);
        poly({{6,8},{18,8},{18,14},{15,14},{15,16.5f},{9,16.5f},{9,14},{6,14},{6,8}});
        for(float x:{9.f,12.f,15.f})line({x,8},{x,10.5f});
        break;
    case Glyph::bluetooth:poly({{5.5f,6},{18.5f,17},{12,22},{12,2},{18.5f,7},{5.5f,18}});break;
    case Glyph::sound:poly({{3,9},{7,9},{12,5},{12,19},{7,15},{3,15},{3,9}});poly({{15,9},{16.5f,12},{15,15}});poly({{18,7},{20.5f,12},{18,17}});break;
    case Glyph::muted:poly({{3,9},{7,9},{12,5},{12,19},{7,15},{3,15},{3,9}});line({15.5f,9},{21,15});line({21,9},{15.5f,15});break;
    case Glyph::headphones:
        poly({{4,16},{4,12},{5.2f,8.4f},{8,5.6f},{12,4.5f},{16,5.6f},{18.8f,8.4f},{20,12},{20,16}});
        rect(3.4f,13.5f,4.2f,6.5f,1.6f);rect(16.4f,13.5f,4.2f,6.5f,1.6f);break;
    case Glyph::brightness:ell(12,12,4.1f,4.1f);for(float a=0;a<6.27f;a+=0.7854f)line({12.f+6.5f*cosf(a),12.f+6.5f*sinf(a)},{12.f+9.4f*cosf(a),12.f+9.4f*sinf(a)});break;
    case Glyph::chevron:poly({{9,5},{16,12},{9,19}});break;
    case Glyph::chevronDown:poly({{5,9},{12,16},{19,9}});break;
    case Glyph::chevronUp:poly({{5,15},{12,8},{19,15}});break;
    case Glyph::back:poly({{14,5},{7,12},{14,19}});break;
    case Glyph::play:poly({{8,5},{19,12},{8,19},{8,5}});break;
    case Glyph::pause:line({9,6},{9,18});line({15,6},{15,18});break;
    case Glyph::previous:line({5,6},{5,18});poly({{18,6},{8,12},{18,18},{18,6}});break;
    case Glyph::next:line({19,6},{19,18});poly({{6,6},{16,12},{6,18},{6,6}});break;
    case Glyph::close:line({6,6},{18,18});line({18,6},{6,18});break;
    case Glyph::check:poly({{5,12},{10,17},{19,7}});break;
    case Glyph::palette:ell(11.5f,11.5f,8.1f,7.5f);dot(7,12,1);dot(9,8,1);dot(14,7.5f,1);dot(16,11,1);break;
    case Glyph::settings:
        poly({{10.4f,3},{13.6f,3},{14,5.5f},{15.2f,6},{17.2f,4.5f},{19.5f,6.8f},{18,8.8f},{18.5f,10},
            {21,10.4f},{21,13.6f},{18.5f,14},{18,15.2f},{19.5f,17.2f},{17.2f,19.5f},{15.2f,18},{14,18.5f},
            {13.6f,21},{10.4f,21},{10,18.5f},{8.8f,18},{6.8f,19.5f},{4.5f,17.2f},{6,15.2f},{5.5f,14},
            {3,13.6f},{3,10.4f},{5.5f,10},{6,8.8f},{4.5f,6.8f},{6.8f,4.5f},{8.8f,6},{10,5.5f},{10.4f,3}});
        ell(12,12,3,3);
        break;
    case Glyph::shield:poly({{12,3},{20,6},{20,12},{17,17},{12,21},{7,17},{4,12},{4,6},{12,3}});poly({{8.5f,11},{11,14},{16,9}});break;
    case Glyph::info:ell(12,12,8.5f,8.5f);dot(12,8,1);line({12,11},{12,16});break;
    case Glyph::folder:poly({{3,18},{3,6},{10,6},{12,8},{21,8},{21,18},{3,18}});break;
    case Glyph::battery:rect(3,7,16,10,2);line({21,10},{21,14});line({6,12},{14,12});break;
    case Glyph::keyboard:rect(3,6,18,12);for(float x:{7.f,12.f,17.f})dot(x,10,1);line({8,14},{16,14});break;
    case Glyph::pin:poly({{8,5},{16,5},{15,10},{18,14},{6,14},{9,10},{8,5}});line({12,14},{12,21});break;
    case Glyph::trash:line({5,6},{19,6});poly({{7,7},{8,20},{16,20},{17,7}});line({10,4},{14,4});break;
    case Glyph::plus:line({12,5},{12,19});line({5,12},{19,12});break;
    case Glyph::heart:poly({{12,20},{4,12},{3.5f,8},{6,5},{9,5},{12,8},{15,5},{18,5},{20.5f,8},{20,12},{12,20}});break;
    case Glyph::monitor:rect(3,4,18,13);line({12,17},{12,21});line({7,21},{17,21});break;
    case Glyph::minus:line({6,12},{18,12});break;
    case Glyph::power:line({12,3},{12,11});poly({{8,6},{5,9},{4,13},{6,17},{9,20},{15,20},{18,17},{20,13},{19,9},{16,6}});break;
    case Glyph::moon:{
        ComPtr<ID2D1PathGeometry> crescent;
        ComPtr<ID2D1GeometrySink> sink;
        if(SUCCEEDED(factory->CreatePathGeometry(&crescent))&&SUCCEEDED(crescent->Open(&sink))){
            sink->BeginFigure(point(19,14.5f),D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(point(9.5f,5),D2D1::SizeF(7.5f*sx,7.5f*sy),0,
                D2D1_SWEEP_DIRECTION_CLOCKWISE,D2D1_ARC_SIZE_SMALL));
            sink->AddArc(D2D1::ArcSegment(point(19,14.5f),D2D1::SizeF(7.5f*sx,7.5f*sy),0,
                D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,D2D1_ARC_SIZE_LARGE));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if(SUCCEEDED(sink->Close()))target->DrawGeometry(crescent.Get(),brush.Get(),stroke);
        }
        break;
    }
    }
}
}
void progress(HDC dc,RECT track,int rate,const Theme& colors,bool knob) {
    const int radius=std::max(1,height(track)/2);
    card(dc,track,radius,colors.track);
    rate=std::clamp(rate,0,100);
    const int x=track.left+width(track)*rate/100;
    if(rate)card(dc,{track.left,track.top,x+1,track.bottom},radius,colors.accent);
    if(knob){
        const int center=(track.top+track.bottom)/2;
        const int r=radius+2;
        card(dc,{x-r,center-r,x+r+1,center+r+1},r,colors.text);
    }
}
void releaseResources(){layouts.clear();faces.clear();japaneseFallback.Reset();typography.Reset();target.Reset();factory.Reset();}
}
