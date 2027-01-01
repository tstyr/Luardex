#pragma once
// Small helpers that the App implementation files share: drawing, texts, picking a file, and searching.
#include "app/shell_tables.h"
#include "core/common.h"
#include "core/data_profile.h"
#include "core/storage.h"
#include "graphics/capsule_trace.h"
#include "graphics/design.h"
#include "graphics/glass.h"
#include "services/search_logic.h"
#include "services/system_data.h"
#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <iterator>
#include <string>
#include <string_view>
#include <uxtheme.h>

namespace dx {
inline void fill(HDC dc, RECT rect, COLORREF color) {
    auto brush=CreateSolidBrush(color);
    FillRect(dc,&rect,brush);
    DeleteObject(brush);
}
inline void rounded(HDC dc,RECT r,int radius,COLORREF c,bool outline=false) {
    auto brush=CreateSolidBrush(c);
    auto pen=CreatePen(PS_SOLID,1,c);
    auto oldBrush=SelectObject(dc,outline ? GetStockObject(NULL_BRUSH) : brush);
    auto oldPen=SelectObject(dc,outline ? pen : GetStockObject(NULL_PEN));
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius*2,radius*2);
    SelectObject(dc,oldBrush); SelectObject(dc,oldPen);
    DeleteObject(brush); DeleteObject(pen);
}
inline void crop(HWND window,int w,int h,int radius) { ui::clipSurface(window,w,h,radius); }
inline std::wstring clockText(const SYSTEMTIME* local=nullptr) {
    wchar_t time[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,0,local,L"HH':'mm",time,64);
    return time;
}
inline std::wstring pct(int value) { return value<0?L"—":std::to_wstring(value)+L"%"; }
inline std::wstring filename(const std::wstring& value) { return fs::path(value).filename().wstring(); }
inline fs::path pluginFolder() { const auto data=dataPath(); return data.empty()?fs::path{}:data/L"plugins"; }
// extension: what a name typed without one is saved as.
inline std::wstring selectFile(HWND owner,const wchar_t* filter,bool save=false,const wchar_t* extension=L"json") {
    std::wstring value(32768,L'\0');
    OPENFILENAMEW of{sizeof(of)};
    of.hwndOwner=owner; of.lpstrFile=value.data(); of.nMaxFile=static_cast<DWORD>(value.size());
    of.lpstrFilter=filter; of.lpstrDefExt=save?extension:nullptr;
    of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(save?GetSaveFileNameW(&of):GetOpenFileNameW(&of))) {
        if (const auto error=CommDlgExtendedError()) {
            const auto message=L"ファイル選択画面でエラーが発生しました。\n"+errorHex(static_cast<HRESULT>(error));
            log(message);
            MessageBoxW(owner,message.c_str(),L"ファイルの選択",MB_OK|MB_ICONWARNING);
        }
        return {};
    }
    value.resize(wcslen(value.c_str()));
    return value;
}
inline bool isVideo(const std::wstring& path) {
    auto ext=fs::path(path).extension().wstring();
    constexpr std::wstring_view options[]{L".mp4",L".m4v",L".mov",L".webm",L".wmv",L".mkv",L".avi"};
    return std::any_of(std::begin(options),std::end(options),[&](auto option){return equal(ext,option);});
}
inline void activate(HWND window) {
    if (!IsWindow(window)) return;
    if (IsIconic(window)) ShowWindowAsync(window,SW_RESTORE);
    SetForegroundWindow(window);
}
inline void logCapsuleTrace(ui::CapsuleTrace* trace,std::wstring_view surface,std::wstring_view reason) {
    if(trace){
        const auto report=trace->finish(ticks(),reason,surface);
        if(!report.empty())log(report);
    }
}
template<class Paint>
void bufferedPaint(HDC target,const RECT& dirty,Paint paint) {
    if(IsRectEmpty(&dirty))return;
    HDC bufferDc{};
    const auto buffer=BeginBufferedPaint(target,&dirty,BPBF_COMPATIBLEBITMAP,nullptr,&bufferDc);
    if(!buffer){paint(target);return;}
    paint(bufferDc);
    EndBufferedPaint(buffer,TRUE);
}
inline constexpr int mediaSliderMax=1000;
inline int mediaSliderValue(long long position,long long length) {
    return length>0?static_cast<int>(std::lround(mediaSliderMax*(static_cast<double>(position)/length))):0;
}
inline RECT symbolAt(int x,int y,int s) {return {x,y,x+s,y+s};}
// The line of a slider inside its control, inset by pad at both ends.
inline RECT sliderTrack(RECT area,int pad,int line) {
    const int middle=height(area)/2;
    return {pad,middle-line/2,area.right-pad,middle+line/2+1};
}
inline Glyph networkGlyph(const RadioStatus& radio) {return radio.usesEthernet()?Glyph::ethernet:Glyph::wifi;}
bool composingLauncherText(HWND edit); // Whether an input method is still composing in it.
// Passes the start or the end of a composition on to a field that draws its own cue, and draws the empty field
// again: the input method shows its text in a window over the field, and the cue must not stand out beside it.
LRESULT composeOverCue(HWND edit,UINT message,WPARAM w,LPARAM l);
inline void surfaceText(HDC dc,std::wstring_view text,RECT area,HFONT font,COLORREF color) {
    ui::label(dc,text,area,font,color,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
}
inline bool containsText(std::wstring_view text,std::wstring_view needle) {
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text.data(),
        static_cast<int>(text.size()),needle.data(),static_cast<int>(needle.size()),nullptr,nullptr,nullptr,0)>=0;
}
// The typed text itself is always searched; a well-known abbreviation such as "vscode" adds the full names.
inline bool matchesSearch(std::wstring_view text,const std::wstring& query) {
    if(query.empty()||containsText(text,query))return true;
    for(const auto term:abbreviationTerms(query))if(containsText(text,term))return true;
    return false;
}
} // namespace dx
