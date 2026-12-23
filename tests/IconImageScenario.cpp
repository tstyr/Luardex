#include "graphics/icon_images.h"
#include <cstdio>
#include <objbase.h>
#include <type_traits>

// A late mixer worker can both load and release an icon outside the UI's GDI+ lifetime.
int main() {
    static_assert(std::is_same_v<decltype(dx::DockImages::Image::pixels),std::unique_ptr<BYTE[]>>);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows,MAX_PATH);
    std::vector<dx::DockImages::Image> loaded;
    int failures=0;
    for(const wchar_t* name:{L"\\explorer.exe",L"\\System32\\cmd.exe",L"\\System32\\notepad.exe"}){
        auto image=dx::DockImages{}.load(std::wstring(windows)+name);
        if(!image.pixels)continue;
        const int w=dx::width(image.visible),h=dx::height(image.visible);
        std::printf("%ls: held %d x %d\n",name,w,h);
        if(w<=0||h<=0||w>128||h>128)++failures;
        loaded.push_back(std::move(image));
    }
    CoUninitialize();
    if(loaded.empty()){std::puts("no icon could be loaded");return 1;}

    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput input;
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)return 1;
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=CreateBitmap(64,64,1,32,nullptr);
    auto old=SelectObject(dc,bitmap);
    for(const auto& image:loaded)
        if(!old||!dx::DockImages::draw(dc,{0,0,64,64},image))++failures;
    SelectObject(dc,old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    Gdiplus::GdiplusShutdown(token);
    loaded.clear();
    return failures?1:0;
}
