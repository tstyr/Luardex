#include "app/app.h"
#include "app/tool/launcher_trace.h"

// The picture behind the launcher that covers the screen: asked for, shown and let go. It is made in
// launcher_backdrop.cpp.
namespace dx {
namespace {
bool sameTone(const launcher::BackdropTone& a,const launcher::BackdropTone& b) { return a.base==b.base&&a.text==b.text; }
}

bool App::backdropWanted() const {
    return launcherScreen()&&cfg.glass&&!opaque&&!safe&&!highContrast();
}

void App::dropBackdropPicture() {
    launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();
    if(launcherUi.backdropDc){
        if(launcherUi.backdropOld)SelectObject(launcherUi.backdropDc,launcherUi.backdropOld);
        DeleteDC(launcherUi.backdropDc);
    }
    if(launcherUi.backdropPicture.bitmap)DeleteObject(launcherUi.backdropPicture.bitmap);
    launcherUi.backdropDc=nullptr;launcherUi.backdropOld=nullptr;launcherUi.backdropPicture={};
}

void App::releaseBackdrop() {
    launcherUi.backdropLoader.cancel();
    launcherUi.backdropAsked=0;
    dropBackdropPicture();
}

// Asks for the picture in the colours of the theme as it is now. Until it is there, and where there is none,
// the launcher has the plain colour of the theme.
void App::requestBackdrop() {
    if(tool&&launcherScreen()&&!toolClosing)traceOpen(tool);
    const launcher::BackdropTone tone{palette().base,palette().text};
    // Where even the plain colour would not carry the text, a picture toned towards it would not either.
    if(!tool||!backdropWanted()||launcher::backdropContrastOn(tone,tone.base)<launcher::backdropContrast){
        const bool shown=launcherUi.backdropPicture.bitmap!=nullptr;
        releaseBackdrop();
        if(tool&&launcherScreen()&&!toolClosing)traceBackdropResult(tool,L"plain",0,false,false,0);
        if(shown&&tool)RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
        return;
    }
    const SIZE size{width(toolFinal),height(toolFinal)};
    const bool fits=launcherUi.backdropPicture.bitmap&&launcherUi.backdropPicture.size.cx==size.cx&&launcherUi.backdropPicture.size.cy==size.cy&&sameTone(tone,launcherUi.backdropTone);
    if(!fits&&launcherUi.backdropPicture.bitmap){
        // A picture for other colours or another size would show text that cannot be read.
        dropBackdropPicture();
        RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
    }
    launcherUi.backdropTone=tone;
    launcherUi.backdropLoader.attach(bar,backdropReady);
    // Opening asks twice: before the window is built, so that the picture is there in time, and while it is built.
    // While the chosen video does not play, as when its file cannot be read, the desktop shows the picture of Windows.
    const bool plays=wallpaper&&wallpaper->loaded();
    const auto number=launcherUi.backdropLoader.request({plays?cfg.video:std::wstring{},cfg.image,size,tone},launcherUi.backdropAsked);
    if(std::exchange(launcherUi.backdropAsked,number)!=number)
        launcherUi.backdropAskedAt=std::chrono::steady_clock::now();
    static bool reported;
    if(!launcherUi.backdropAsked){
        if(tool&&launcherScreen()&&!toolClosing)traceBackdropResult(tool,L"failed",0,false,false,0);
        if(!std::exchange(reported,true))log(L"Launcher backdrop could not be requested; keeping the plain colour");
    }
}

void App::showBackdrop(unsigned number,launcher::BackdropTrouble trouble) {
    // Each reason once: the launcher opens often, and the log names no file.
    static bool reported[5];
    const auto report=[&](launcher::BackdropTrouble why){
        const auto at=static_cast<size_t>(why);
        if(at>=std::size(reported)||std::exchange(reported[at],true))return;
        switch(why){
        case launcher::BackdropTrouble::unreadable:log(L"Launcher backdrop: the wallpaper could not be read; keeping the plain colour");break;
        case launcher::BackdropTrouble::noBitmap:log(L"Launcher backdrop: no bitmap for the picture; keeping the plain colour");break;
        case launcher::BackdropTrouble::failed:log(L"Launcher backdrop: making the picture failed; keeping the plain colour");break;
        default:break; // Windows shows a plain colour itself.
        }
    };
    report(trouble);
    if(!number||number!=launcherUi.backdropAsked)return; // Asked again since, or closed.
    auto picture=launcherUi.backdropLoader.take(number);
    if(!picture.bitmap){
        if(tool&&launcherScreen()&&!toolClosing)
            traceBackdropResult(tool,L"trouble",0,false,false,static_cast<int>(trouble));
        return;
    }
    launcherUi.backdropPatience.came(picture.took,picture.read);
    const bool fits=tool&&!toolClosing&&backdropWanted()&&picture.size.cx==width(toolFinal)&&picture.size.cy==height(toolFinal);
    const auto dc=fits?CreateCompatibleDC(nullptr):nullptr;
    if(!dc){
        if(fits){
            report(launcher::BackdropTrouble::noBitmap);
            traceBackdropResult(tool,L"trouble",picture.took.count(),picture.read,false,
                static_cast<int>(launcher::BackdropTrouble::noBitmap));
        }
        else launcherUi.backdropAsked=0; // It came for a launcher that is closing, which asks again if it turns round.
        DeleteObject(picture.bitmap);
        return;
    }
    // A launcher that is already there keeps its look above the new one for a moment, and lets it through.
    const bool late=!launcherUi.started&&launcherUi.alpha>=1.&&IsWindowVisible(tool)&&gridMotionEnabled()&&
        !launcherUi.pageSlide.active&&!launcherUi.screenSwap.active;
    traceBackdropResult(tool,L"ready",picture.took.count(),picture.read,late,0);
    dropBackdropPicture();
    const bool fade=late&&launcherUi.backdropFade.capture(tool,0)&&launcherUi.backdropFade.show(1);
    if(late&&!fade)launcherUi.backdropFade.reset();
    launcherUi.backdropPicture=picture;
    launcherUi.backdropDc=dc;
    launcherUi.backdropOld=SelectObject(dc,picture.bitmap);
    if(IsWindowVisible(tool)){
        if(find)InvalidateRect(find,nullptr,TRUE); // The field takes its colour from the picture.
        recolorScreenRows();
        RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|(fade?RDW_UPDATENOW:0));
    }
    if(!fade)return;
    GdiFlush();
    launcherUi.backdropFadeStarted=std::chrono::steady_clock::now();
    scheduleFrame();
    if(!frameArmed){launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();}
}

// Before the launcher is painted for the first time. The message that tells of the picture is only read after
// that: the launcher was painted on the plain colour, shown, and at once painted again as a whole, every time
// that it opened. A picture that does not come in time fades in as before.
void App::awaitBackdrop() {
    if(!launcherUi.backdropAsked||launcherUi.backdropPicture.bitmap)return;
    const auto passed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-launcherUi.backdropAskedAt);
    if(const auto told=launcherUi.backdropLoader.wait(launcherUi.backdropAsked,launcherUi.backdropPatience.wait(passed)))showBackdrop(launcherUi.backdropAsked,*told);
    else{
        launcherUi.backdropPatience.missed();
        traceBackdropTimeout(tool);
    }
}
}
