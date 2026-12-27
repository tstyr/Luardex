#pragma once
#include "core/common.h"
#include <memory>

namespace dx {
inline constexpr UINT WM_THUMBNAILS=WM_APP+26;
class Thumbnails {
public:
    struct State;
    explicit Thumbnails(HWND owner);
    ~Thumbnails();
    enum class Look { waiting,ready,none,missing }; // none: Windows has no picture of it. missing: there is no such file.
    // wide: large enough for the preview of the current wallpaper. Only the latest one of those is kept.
    void request(const std::wstring& file,bool wide=false);
    Look look(const std::wstring& file,bool wide=false) const;
    bool draw(HDC dc,RECT area,const std::wstring& file,bool wide=false);
    // With smooth round corners, over what dc shows there, and darker by shade of 255.
    bool drawRound(HDC dc,RECT area,const std::wstring& file,int radius,BYTE shade=0,bool wide=false);
    void setTile(SIZE size); // Pixels. Pictures of this size are drawn without scaling.
    void acknowledge(); // At the start of WM_THUMBNAILS, before reading the cache.
    void retry();   // Asks again for the files without a picture: a drive may be back.
    void release(); // Lets go of every picture.
    COLORREF tint(const std::wstring& file);
private:
    std::shared_ptr<State> state_;
};
}
