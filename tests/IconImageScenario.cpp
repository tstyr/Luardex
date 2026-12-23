#include "graphics/icon_images.h"
#include "app/tool/launcher_icons.h"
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
        // On request an icon comes larger than the size that is kept, for a picture that is drawn that large:
        // never above what was asked for, and never smaller than the kept one.
        for(const int side:{144,256}){
            const auto large=dx::DockImages{}.load(std::wstring(windows)+name,side);
            const int lw=dx::width(large.visible),lh=dx::height(large.visible);
            std::printf("%ls: at %d held %d x %d\n",name,side,lw,lh);
            if(!large.pixels||lw>side||lh>side||std::max(lw,lh)<std::max(w,h))++failures;
        }
        loaded.push_back(std::move(image));
    }
    // 192 kept icons of 128 pixels are 12.6 MB at most. A larger kept size has to be weighed against the idle target.
    static_assert(dx::DockImages::keptSide==128);
    {
        // The loader of the launcher: asked from here, loaded on its own thread, taken once.
        const UINT ready=WM_APP+1;
        const HWND owner=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
        dx::launcher::SharpIcons icons;
        icons.attach(owner,ready);
        const auto notepad=std::wstring(windows)+L"\\System32\\notepad.exe",missing=std::wstring(windows)+L"\\no such file.exe";
        if(!owner||!icons.ask(notepad,144)||!icons.ask(missing,144)||icons.ask(L"",144)||icons.ask(notepad,0))++failures;
        std::vector<dx::launcher::SharpIcons::Icon> taken;
        const auto until=GetTickCount64()+20000;
        while(taken.size()<2&&GetTickCount64()<until){
            MSG msg{};
            if(MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT)!=WAIT_OBJECT_0)continue;
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
                if(msg.hwnd==owner&&msg.message==ready)for(auto& icon:icons.take())taken.push_back(std::move(icon));
                else DispatchMessageW(&msg);
            }
        }
        bool found=false,blank=false;
        for(const auto& icon:taken){
            const int side=std::max(dx::width(icon.image.visible),dx::height(icon.image.visible));
            if(icon.target==notepad)found=icon.side==144&&icon.image.pixels&&side<=144&&side>0;
            if(icon.target==missing)blank=true; // Answered also where nothing could be loaded.
        }
        std::printf("launcher loader: %zu answers, notepad %d, missing file answered %d\n",taken.size(),found?1:0,blank?1:0);
        if(taken.size()!=2||!found||!blank||!icons.take().empty())++failures;
        // What is cancelled is neither loaded nor handed over later.
        icons.ask(notepad,144);
        icons.cancel();
        Sleep(300);
        if(!icons.take().empty())++failures;
        if(owner)DestroyWindow(owner);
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
