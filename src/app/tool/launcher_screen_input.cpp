#include "app/app.h"
#include "app/tool/launcher_screen_shared.h"

// The keys, the mouse and the wheel on the launcher that covers the screen.
namespace dx {
bool App::handleScreenKey(const MSG& msg,size_t item) {
    const auto key=msg.wParam;
    if(launcherUi.gridMatches.empty())return false;
    const bool dot=std::find(launcherUi.gridDots.begin(),launcherUi.gridDots.end(),msg.hwnd)!=launcherUi.gridDots.end();
    if(item==SIZE_MAX){
        if(key==VK_PRIOR||key==VK_NEXT){turnGridPage(launcherUi.gridOffset+(key==VK_NEXT?1:-1),true);return true;}
        if(dot&&(key==VK_LEFT||key==VK_RIGHT)){
            turnGridPage(launcherUi.gridOffset+(key==VK_RIGHT?1:-1),true);
            // The dot of the new page takes the focus, so that the keys go on from it.
            if(!launcherUi.screenDots.text&&launcherUi.gridOffset<static_cast<int>(launcherUi.gridDots.size()))SetFocus(launcherUi.gridDots[launcherUi.gridOffset]);
            return true;
        }
        if(dot&&(key==VK_HOME||key==VK_END)){
            turnGridPage(key==VK_HOME?0:launcherUi.gridPages.pages()-1,true);
            if(!launcherUi.screenDots.text&&launcherUi.gridOffset<static_cast<int>(launcherUi.gridDots.size()))SetFocus(launcherUi.gridDots[launcherUi.gridOffset]);
            return true;
        }
        if(key==VK_DOWN&&msg.hwnd==find){focusGridItem(launcherUi.gridFirst);return true;}
        if(key==VK_UP&&dot&&!launcherUi.visibleGrid.empty()){focusGridItem(launcherUi.gridFirst+launcherUi.visibleGrid.size()-1);return true;}
        return false; // Home, End and the arrows belong to the text of the field.
    }
    if(key!=VK_LEFT&&key!=VK_RIGHT&&key!=VK_UP&&key!=VK_DOWN&&key!=VK_HOME&&key!=VK_END&&key!=VK_PRIOR&&key!=VK_NEXT)return false;
    if(const auto next=launcherUi.gridPages.move(item,key))focusGridItem(*next);
    else if(key==VK_UP)SetFocus(find);
    return true;
}

// The press is over. It is forgotten before the capture is given up: the window hears of that as well
// (WM_CAPTURECHANGED), and must then find nothing left to end.
ScreenPress App::takeScreenPress() {
    const auto press=std::exchange(launcherUi.screenPress,{});
    if(press.held&&GetCapture()==tool)ReleaseCapture();
    return press;
}

// Ends a press that has no button going up: the capture was taken away, the button was let go where the
// window does not hear of it, or what was pressed is about to change. Pages that a hand held must not stay
// where it left them. settle: they come to rest on the nearest page, as if let go without a push; otherwise
// the page is there at once, because the window closes or is built anew.
void App::endScreenPress(bool settle) {
    const auto press=takeScreenPress();
    if(!press.dragging||!launcherUi.pageSlide.active)return;
    if(settle&&tool&&!toolClosing&&launcherUi.gridViewport&&gridMotionEnabled())releaseGridPages(0,0);
    else endPageSlide();
}

// A press arrives while pictures move. They come to rest, and the press goes on to what it met: the field, the
// dots and the buttons stand where they are seen. On the pages (`onPages`: a tile, or the ground between them)
// the tiles are already those of the page that is on its way, so the press would act on something that is not
// seen there. True then: the press is dropped. A page that has all but arrived takes the press
// (launcher::pressMeetsPicture).
bool App::settleScreenForPress(const MSG& msg,bool onPages) {
    if(!launcherUi.pageSlide.active&&!launcherUi.screenSwap.active)return false;
    bool meets=!onPages;
    if(onPages&&!launcherUi.screenSwap.active&&!launcherUi.screenPress.dragging&&!launcherUi.pageSlide.strip.empty()&&launcherUi.gridViewport){
        const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(launcherUi.gridPages.grid);
        POINT at=msg.pt;
        ScreenToClient(launcherUi.gridViewport,&at);
        meets=launcher::pressMeetsPicture(launcherUi.gridPages,launcherUi.gridOffset,at,(launcherUi.pageSlide.strip.target-launcherUi.pageSlide.strip.at.position)*pitch,
            static_cast<int>(launcherScale()));
    }
    stopScreenMotion(true);
    return !meets;
}

// Clicks on empty ground, and a hand that drags the pages. Tiles are buttons that take the mouse for themselves,
// so all of this is seen before the message reaches its window.
bool App::handleScreenMouse(const MSG& msg) {
    if(!launcherScreen()||!tool||toolClosing||launcherUi.gridMenuOpen)return false;
    const bool right=msg.message==WM_RBUTTONDOWN||msg.message==WM_RBUTTONDBLCLK;
    if(msg.message!=WM_LBUTTONDOWN&&msg.message!=WM_LBUTTONUP&&msg.message!=WM_MOUSEMOVE&&msg.message!=WM_LBUTTONDBLCLK&&
        !right&&msg.message!=WM_RBUTTONUP)return false;
    if(msg.hwnd!=tool&&!IsChild(tool,msg.hwnd))return false;
    POINT at=msg.pt;
    ScreenToClient(tool,&at);
    const bool tile=std::find(launcherUi.gridButtons.begin(),launcherUi.gridButtons.end(),msg.hwnd)!=launcherUi.gridButtons.end();
    const bool ground=msg.hwnd==tool||msg.hwnd==launcherUi.gridViewport;
    // The rim of the search field and its glass are the window itself. They stand still like the field.
    const auto field=launcherChrome().field;
    const bool onField=ground&&PtInRect(&field,at),onPages=(tile||ground)&&!onField;
    // The menu of a tile belongs to the app that is seen there. Windows opens it when the button goes up, by
    // which time nothing moves any more: the press that was dropped is remembered until then.
    if(right){launcherUi.screenMenuDropped=settleScreenForPress(msg,onPages);return launcherUi.screenMenuDropped;}
    if(msg.message==WM_RBUTTONUP)return std::exchange(launcherUi.screenMenuDropped,false);
    if(msg.message==WM_LBUTTONDOWN||msg.message==WM_LBUTTONDBLCLK){
        endScreenPress();
        const bool again=std::exchange(launcherUi.screenPressDropped,false);
        if(settleScreenForPress(msg,onPages)){launcherUi.screenPressDropped=true;return true;}
        // Windows counts the press after a dropped one as the second of a double click, of which a button only
        // tells its parent. The tile is pressed as by any first press. A double click that was not dropped stays
        // one, so that two quick presses do not open an app twice.
        if(tile&&again&&msg.message==WM_LBUTTONDBLCLK){
            launcherUi.screenPress.held=true;launcherUi.screenPress.from=msg.hwnd;
            launcherUi.screenPress.start=launcherUi.screenPress.last=msg.pt;launcherUi.screenPress.lastTime=msg.time;
            SendMessageW(msg.hwnd,WM_LBUTTONDOWN,msg.wParam,msg.lParam);
            return true;
        }
        if(!tile&&!ground)return false;
        if(onField)return false; // The window gives the field the focus.
        bool inert=false;
        if(ground&&appSearch){
            const auto card=screenResults(searchStatus()?lp(launcher::searchStatusHeight):0);
            if(PtInRect(&card,at))return true;
        }else if(ground&&!launcherUi.gridFolders.empty())inert=PtInRect(&launcherUi.screenFolder.card,at)!=FALSE;
        launcherUi.screenPress.held=true;launcherUi.screenPress.inert=inert;launcherUi.screenPress.from=tile?msg.hwnd:nullptr;
        launcherUi.screenPress.start=launcherUi.screenPress.last=msg.pt;launcherUi.screenPress.lastTime=msg.time;
        if(tile)return false; // The button presses itself.
        SetCapture(tool);
        return true;
    }
    if(!launcherUi.screenPress.held){
        if(msg.message==WM_MOUSEMOVE&&tile&&launcherUi.gridTooltip&&launcherUi.gridViewport&&
            (screenTileTooltips.pending(launcherUi.gridButtons.size())||
             screenTileTooltips.tooltip!=launcherUi.gridTooltip||
             screenTileTooltips.viewport!=launcherUi.gridViewport))
            screenTileTooltips.registerTile(launcherUi.gridTooltip,launcherUi.gridViewport,msg.hwnd);
        return false;
    }
    const bool across=!appSearch&&!launcherUi.gridMatches.empty();
    if(msg.message==WM_MOUSEMOVE){
        if(!(msg.wParam&MK_LBUTTON)){endScreenPress(true);return false;} // Let go where no message told of it.
        const int moved=msg.pt.x-launcherUi.screenPress.start.x,risen=msg.pt.y-launcherUi.screenPress.start.y;
        if(!launcherUi.screenPress.dragging){
            if(!across||std::abs(moved)<lp(10)||std::abs(moved)<=std::abs(risen))return false;
            // From here on the hand holds the pages, and the tile under it is no longer pressed.
            if(launcherUi.screenPress.from)SendMessageW(launcherUi.screenPress.from,WM_CANCELMODE,0,0);
            SetCapture(tool);
            launcherUi.screenPress.dragging=true;
            launcherUi.screenPress.origin=launcherUi.gridOffset;
            launcherUi.screenPress.start=msg.pt; // No jump by the way that it took to tell a drag from a click.
            holdGridPages();
            return true;
        }
        if(const auto elapsed=msg.time-launcherUi.screenPress.lastTime;elapsed>0){
            const double speed=static_cast<double>(msg.pt.x-launcherUi.screenPress.last.x)/elapsed;
            launcherUi.screenPress.speed=launcherUi.screenPress.speed*.4+speed*.6;
            launcherUi.screenPress.last=msg.pt;launcherUi.screenPress.lastTime=msg.time;
        }
        dragGridPages(moved);
        return true;
    }
    // The button goes up.
    const auto press=takeScreenPress();
    if(press.dragging){
        const int moved=msg.pt.x-press.start.x;
        // A hand that stood still before it let go gives no push.
        releaseGridPages(moved,msg.time-press.lastTime>90?0:press.speed);
        return true;
    }
    if(press.from)return false; // A click on a tile: the button reports it.
    if(press.inert)return true;
    // Empty ground: out of the folder, or out of the launcher.
    if(!launcherUi.gridFolders.empty()&&!appSearch)leaveGridFolder();
    else closeTool();
    return true;
}

// Seen before a message reaches its window. A key, a click or the wheel while the launcher still arrives ends
// the arrival at once, and is then handled as on a launcher that is there.
bool App::handleScreenInput(const MSG& msg) {
    if(!launcherScreen()||!tool||(msg.hwnd!=tool&&!IsChild(tool,msg.hwnd)))return false;
    if(launcherUi.started&&!toolClosing)switch(msg.message){
    case WM_KEYDOWN:case WM_SYSKEYDOWN:case WM_CHAR:case WM_IME_STARTCOMPOSITION:case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:case WM_MBUTTONDOWN:case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:
        finishLauncherMotion();
        break;
    }
    return handleScreenMouse(msg);
}

// A notch of the wheel is a page, down or to the right for the next one. A stroke on a touchpad is one page
// however many parts it sends (launcher::WheelPager).
bool App::turnScreenWheel(const MSG& msg) {
    if(!launcherUi.gridViewport||toolClosing||(msg.hwnd!=tool&&!IsChild(tool,msg.hwnd)))return false;
    if(appSearch)return false; // The list of results scrolls by itself.
    const int delta=GET_WHEEL_DELTA_WPARAM(msg.wParam);
    const int sheets=launcherUi.gridWheel.feed(msg.message==WM_MOUSEHWHEEL?delta:-delta,msg.time);
    if(sheets)turnGridPage(launcherUi.gridOffset+sheets,true);
    return true;
}

void App::pressGridDot(int at) {
    if(toolClosing||at<0||at>=launcherUi.screenDots.boxes())return;
    if(!launcherUi.screenDots.text){turnGridPage(at,true);return;}
    // The number stands for all pages: its left half goes back, its right half on.
    POINT pointer{};
    RECT box{};
    const bool left=at<static_cast<int>(launcherUi.gridDots.size())&&GetCursorPos(&pointer)&&GetWindowRect(launcherUi.gridDots[at],&box)&&
        PtInRect(&box,pointer)&&pointer.x<(box.left+box.right)/2;
    turnGridPage(launcherUi.gridOffset+(left?-1:1),true);
}
}
