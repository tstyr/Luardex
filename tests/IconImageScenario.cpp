#include "graphics/icon_images.h"
#include <cstdio>
#include <objbase.h>

// Icons are kept no larger than what can be drawn needs, so the launcher's cache stays small.
int main() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput input;
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)return 1;
    int failures=0,loaded=0;
    {
        wchar_t windows[MAX_PATH]{};
        GetWindowsDirectoryW(windows,MAX_PATH);
        dx::DockImages images;
        for(const wchar_t* name:{L"\\explorer.exe",L"\\System32\\cmd.exe",L"\\System32\\notepad.exe"}){
            const auto image=images.load(std::wstring(windows)+name);
            if(!image.pixels)continue;
            ++loaded;
            const int w=dx::width(image.visible),h=dx::height(image.visible);
            const int held=static_cast<int>(std::max(image.pixels->GetWidth(),image.pixels->GetHeight()));
            std::printf("%ls: drawn %d x %d, held %u x %u\n",name,w,h,image.pixels->GetWidth(),image.pixels->GetHeight());
            if(w<=0||h<=0||w>128||h>128||held>128)++failures;
        }
    }
    Gdiplus::GdiplusShutdown(token);
    CoUninitialize();
    if(!loaded){std::puts("no icon could be loaded");return 1;}
    return failures?1:0;
}
