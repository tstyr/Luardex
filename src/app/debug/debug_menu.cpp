#include "app/app.h"

namespace dx {

// Watches the keys typed in the settings window for the sequence that unlocks or hides the debug menu.
// Keys go on to the window as usual, except the B and A that end the sequence: those would otherwise be
// typed into the search box and move to another page.
bool App::watchDebugSequence(const MSG& msg) {
    if(msg.message!=WM_KEYDOWN||dataProfile()!=DataProfile::development)return false;
    if(!tool||toolType!=Tool::settings||(msg.hwnd!=tool&&!IsChild(tool,msg.hwnd)))return false;
    if(msg.lParam&(1LL<<30))return false; // Held keys repeat; each press counts once.
    auto key=static_cast<unsigned>(msg.wParam);
    // With the Japanese IME on, letters arrive as VK_PROCESSKEY. The IME knows which key it was.
    if(key==VK_PROCESSKEY)key=ImmGetVirtualKey(msg.hwnd);
    const bool letter=konami.expectsLetter(key);
    if(konami.press(key)){
        toggleDebugMenu();
        return true;
    }
    return letter;
}

void App::toggleDebugMenu() {
    cfg.debugMenu=!cfg.debugMenu;
    log(cfg.debugMenu?L"Debug menu unlocked":L"Debug menu hidden");
    settingsChanged();
    // The page shown is the debug page on unlocking, and leaves it when the menu is hidden.
    if(cfg.debugMenu)page=debugPage;
    else if(page==debugPage)page=0;
    if(!cfg.debugMenu)closeDebugWindows();
    measureBar();
    if(tool&&toolType==Tool::settings)buildTool(true); // The list of pages has one more or one less.
}

void App::openDebugPage() {
    if(!debugMenuShown())return;
    page=debugPage;
    if(tool&&toolType==Tool::settings&&!toolClosing&&setupStep<0){
        buildTool();
        SetForegroundWindow(tool);
    }else showTool(Tool::settings);
}

void App::drawDebugButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    auto cardBox=paint.cardBox;
    cardBox.top+=p(3);cardBox.bottom-=p(3);
    // Like the icon modules: a plate only while pressed or focused, the icon in the text colour.
    if(paint.pressed||paint.focused)
        ui::card(paint.dc,cardBox,p(12),paint.pressed?c.hover:CLR_INVALID,paint.focused?c.focus:CLR_INVALID);
    const int size=p(barGlyph);
    ui::icon(paint.dc,Glyph::bug,symbolAt((width(paint.rect)-size)/2,(height(paint.rect)-size)/2,size),paint.tint);
}

} // namespace dx
