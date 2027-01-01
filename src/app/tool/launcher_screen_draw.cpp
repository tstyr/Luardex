#include "app/app.h"
#include "app/tool/launcher_screen_shared.h"
#include "app/tool/launcher_trace.h"

// The drawing of the launcher that covers the screen: its ground, its tiles and dots, and the pictures of the tiles,
// which the tiles and the pages that move are copied from.
namespace dx {
// Whether a control stands on the card of the open folder and not on the picture.
bool App::onLauncherCard(HWND control) const {
    if(launcherUi.gridFolders.empty()||appSearch||launcherUi.screenVeil||!control)return false;
    if(control==launcherUi.gridViewport||GetParent(control)==launcherUi.gridViewport)return true;
    const int id=GetDlgCtrlID(control);
    return GetParent(control)==tool&&(id==gridBackId||(id>=gridDotId&&id<gridDotId+launcher::dotLimit));
}

// The colour under a control, for the plate that is mixed from it. The picture is blurred until nothing in it
// has an edge, so that its colour in the middle of a control stands for all of it.
COLORREF App::launcherUnderColor(HWND control) const {
    if(!launcherScreen()||!launcherUi.backdropPicture.pixels||onLauncherCard(control))return launcherBackground();
    RECT area{};
    if(!control||!GetClientRect(control,&area))return launcherBackground();
    POINT middle{width(area)/2,height(area)/2};
    MapWindowPoints(control,tool,&middle,1);
    if(middle.x<0||middle.y<0||middle.x>=launcherUi.backdropPicture.size.cx||middle.y>=launcherUi.backdropPicture.size.cy)return launcherBackground();
    const auto pixel=launcherUi.backdropPicture.pixels[static_cast<size_t>(middle.y)*launcherUi.backdropPicture.size.cx+middle.x];
    return RGB(pixel>>16&255,pixel>>8&255,pixel&255);
}

// Paints what lies under a control into its own drawing: the picture, the card, or the colour of the theme.
void App::paintLauncherUnder(HDC dc,HWND control,const RECT& area) const {
    if(!launcherScreen()||!launcherUi.backdropDc||onLauncherCard(control)){ui::fill(dc,area,launcherBackground());return;}
    POINT origin{};
    if(control!=tool)MapWindowPoints(control,tool,&origin,1);
    if(!BitBlt(dc,area.left,area.top,width(area),height(area),launcherUi.backdropDc,origin.x+area.left,origin.y+area.top,SRCCOPY))
        ui::fill(dc,area,launcherBackground());
}

void App::drawLauncherScreen(HDC dc,RECT area) {
    if(dataProfile()==DataProfile::development&&tool&&!toolClosing&&IsWindowVisible(tool))
        traceFirstPaint(tool,find!=nullptr,indexReady,launcherUi.visibleGrid.size(),launcherUi.backdropPicture.bitmap!=nullptr,
            gridMotionEnabled(),launcherUi.screenVeil);
    const auto colors=palette();
    paintLauncherUnder(dc,tool,area);
    const auto chrome=launcherChrome();
    drawLauncherField(dc,{});
    ui::icon(dc,Glyph::search,chrome.icon,ui::readable(colors.quiet,colors.text,launcherFieldColor()));
    if(const auto caption=screenCaption();!caption.empty())
        ui::label(dc,caption,{launcherUi.screenContent.left+lp(16),chrome.captionTop,launcherUi.screenContent.right-lp(16),chrome.captionBottom},
            launcherFont(bold),colors.text,DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    if(searchVisible()){
        const auto* told=searchStatus();
        const int pad=lp(8),note=told?lp(launcher::searchStatusHeight):0;
        const auto card=screenResults(note);
        ui::card(dc,card,lp(ui::cardRadius+4),launcherBackground(),launcherEdge());
        if(results.empty()){
            const auto message=!indexReady||searchWaiting()?L"検索しています…":latestSearch.empty()?L"表示できるアプリがありません":
                L"一致する項目がありません";
            surfaceText(dc,message,{card.left+pad+lp(13),card.top+pad,card.right-pad,card.top+pad+lp(launcher::searchRowHeight)},
                launcherFont(font),colors.text);
        }
        if(told)surfaceText(dc,told,{card.left+pad+lp(13),card.bottom-pad-note,card.right-pad,card.bottom-pad},
            launcherFont(smallFont),launcherQuiet());
    }else if(!launcherUi.gridFolders.empty()&&!launcherUi.screenVeil){
        ui::card(dc,launcherUi.screenFolder.card,lp(ui::panelRadius),launcherBackground(),launcherEdge());
        ui::label(dc,launcherUi.gridFolders.back().item.name,launcherUi.screenFolder.title,launcherFont(bold),colors.text,
            DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
}

HFONT App::screenLabelFont() {
    const auto source=launcherFont(font);
    const int size=lp(13);
    if(launcherUi.screenLabel.face&&launcherUi.screenLabel.from==source&&launcherUi.screenLabel.size==size)return launcherUi.screenLabel.face;
    if(launcherUi.screenLabel.face)DeleteObject(launcherUi.screenLabel.face);
    launcherUi.screenLabel={};
    LOGFONTW description{};
    if(GetObjectW(source,sizeof(description),&description)){
        description.lfHeight=-size;
        launcherUi.screenLabel={CreateFontIndirectW(&description),source,size};
    }
    return launcherUi.screenLabel.face?launcherUi.screenLabel.face:source; // The normal text where the font cannot be made.
}

// The icon and the name of a tile. pressed: by how many pixels the icon gives way.
void App::drawScreenContent(HDC dc,const AppItem& entry,RECT bounds,int pressed) {
    const int size=launcherUi.gridPages.icon;
    const int left=bounds.left+(width(bounds)-size)/2,top=bounds.top+lp(launcher::tilePadTop);
    drawLauncherIcon(dc,entry,symbolAt(left+pressed/2,top+pressed/2,size-pressed));
    const int labelTop=top+size+lp(launcher::tileLabelGap);
    ui::label(dc,entry.name,{bounds.left+lp(6),labelTop,bounds.right-lp(6),std::min(static_cast<int>(bounds.bottom),labelTop+lp(launcher::tileLabel))},
        screenLabelFont(),palette().text,DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}

bool App::paintScreenIcons(DWORD* pixels,int wide,int tall,const std::function<void(HDC,COLORREF)>& draw) {
    const launcher::HeldIcons::Hold hold(launcherUi.heldIcons);
    return ui::paintTransparent(pixels,wide,tall,draw);
}

// One tile: the plate under the pointer or the focus, then the icon and the name in one line.
void App::drawScreenTile(HDC dc,const AppItem& entry,RECT bounds,COLORREF under,double level,bool focus) {
    const auto colors=palette();
    if(level>0||focus){
        RECT plate=bounds;InflateRect(&plate,-lp(2),-lp(2));
        ui::card(dc,plate,lp(ui::cardRadius),level>0?launcherFace(under,level):CLR_INVALID,focus?colors.focus:CLR_INVALID);
    }
    // A press makes the icon a little smaller, as something that gives way.
    const int size=launcherUi.gridPages.icon,pressed=level>launcher::hoverLevel?
        static_cast<int>(std::lround(size*.04*(level-launcher::hoverLevel)/(launcher::pressLevel-launcher::hoverLevel))):0;
    const auto* tile=pressed||width(bounds)!=launcherUi.gridPages.tileWidth||height(bounds)!=launcherUi.gridPages.tileHeight?nullptr:screenTile(entry);
    if(const auto memory=tile?CreateCompatibleDC(dc):nullptr){
        const auto old=SelectObject(memory,tile->bitmap);
        const bool drawn=AlphaBlend(dc,bounds.left,bounds.top,width(bounds),height(bounds),memory,0,0,width(bounds),height(bounds),
            {AC_SRC_OVER,0,255,AC_SRC_ALPHA})!=FALSE;
        SelectObject(memory,old);
        DeleteDC(memory);
        if(drawn)return;
    }
    drawScreenContent(dc,entry,bounds,pressed);
}

void App::drawScreenItem(const DRAWITEMSTRUCT& item,double level) {
    paintLauncherUnder(item.hDC,item.hwndItem,item.rcItem);
    const auto slot=static_cast<size_t>(static_cast<int>(item.CtlID)-gridItemId);
    // While pictures of the pages move above them, the tiles show nothing of their own.
    if(slot>=launcherUi.visibleGrid.size()||launcherUi.gridBlank||launcherUi.screenVeil)return;
    const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    drawScreenTile(item.hDC,launcherUi.visibleGrid[slot],item.rcItem,launcherUnderColor(item.hwndItem),level,focus);
}

void App::drawGridDot(const DRAWITEMSTRUCT& item) {
    bufferedPaint(item.hDC,item.rcItem,[&](HDC dc){
        const auto colors=palette();
        const auto bounds=item.rcItem;
        paintLauncherUnder(dc,item.hwndItem,bounds);
        // They stay while the pages come and go above them; those of a folder are in the picture of its card.
        if(launcherUi.screenVeil&&!(launcherUi.screenSwap.lift&&launcherUi.gridFolders.empty()))return;
        const auto under=launcherUnderColor(item.hwndItem);
        const int at=static_cast<int>(item.CtlID)-gridDotId;
        const bool current=launcherUi.screenDots.text||at==launcherUi.gridOffset;
        const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
        const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
        if(focus||(launcherUi.screenDots.text&&hover)){
            RECT plate=bounds;InflateRect(&plate,launcherUi.screenDots.text?0:-lp(1),-lp(3));
            ui::card(dc,plate,lp(ui::controlRadius),launcherUi.screenDots.text&&hover?launcherFace(under,launcher::hoverLevel):CLR_INVALID,
                focus?colors.focus:CLR_INVALID);
        }
        if(launcherUi.screenDots.text){
            ui::label(dc,launcher::pageText(launcherUi.gridOffset,launcherUi.gridPages.pages()),bounds,launcherFont(smallFont),colors.text,
                DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            return;
        }
        const int size=lp(launcher::dotSize);
        const RECT dot{bounds.left+(width(bounds)-size)/2,bounds.top+(height(bounds)-size)/2,
            bounds.left+(width(bounds)-size)/2+size,bounds.top+(height(bounds)-size)/2+size};
        // The page on screen in the colour of the text; the others stand back, but never so far that they
        // cannot be told from the ground (launcher::dotContrast).
        ui::card(dc,dot,size/2,current?colors.text:launcher::backdropDot(under,colors.text,highContrast()?.7:hover?.62:.4));
    });
}

// The picture of a tile: its icon and its name, with nothing behind them. Painted when it is first asked for
// and copied from then on, onto the tile itself and into the pictures of the pages that slide: drawing a page
// of icons and names took tens of milliseconds, which was felt as a wait before every page turn.
// Null where the picture cannot be made; the caller then draws the tile itself.
const ScreenTile* App::screenTile(const AppItem& entry) {
    const auto colors=palette();
    const ScreenTileStamp stamp{launcherUi.gridPages.tileWidth,launcherUi.gridPages.tileHeight,launcherUi.gridPages.icon,colors.text,colors.card,colors.accent,
        colors.quiet,screenLabelFont()};
    if(!(stamp==launcherUi.screenTileStamp)){clearScreenTiles();launcherUi.screenTileStamp=stamp;}
    launcherUi.screenTileReach=std::max(launcherUi.screenTileReach,launcherUi.gridPages.perPage());
    auto found=launcherUi.screenTiles.find(entry.target);
    const auto face=entry.kind==AppKind::folder?launcherFolderFace():CLR_INVALID;
    if(found!=launcherUi.screenTiles.end()&&(found->second.item.name!=entry.name||found->second.item.kind!=entry.kind||found->second.face!=face)){
        DeleteObject(found->second.bitmap);
        launcherUi.screenTiles.erase(found);
        found=launcherUi.screenTiles.end();
    }
    if(found!=launcherUi.screenTiles.end()){found->second.used=++launcherUi.screenTileUse;return &found->second;}
    if(stamp.width<=0||stamp.height<=0)return nullptr;
    // No more than the pages around the one on screen are kept. The count goes by the largest page, that of
    // the launcher itself: with the smaller page of a folder, opening one threw away the page behind it.
    if(const size_t most=3*launcherUi.screenTileReach+24;launcherUi.screenTiles.size()>=most)trimScreenTiles(most-most/4);
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=stamp.width;info.bmiHeader.biHeight=-stamp.height;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits{};
    const auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    const bool painted=bitmap&&bits&&paintScreenIcons(static_cast<DWORD*>(bits),stamp.width,stamp.height,[&](HDC canvas,COLORREF){
        drawScreenContent(canvas,entry,{0,0,stamp.width,stamp.height},0);
    });
    if(!painted){
        if(bitmap)DeleteObject(bitmap);
        return nullptr;
    }
    const bool sharp=launcherUi.shelf.side(entry.target)>=launcher::SharpIcons::sideFor(stamp.icon);
    found=launcherUi.screenTiles.emplace(entry.target,ScreenTile{bitmap,static_cast<DWORD*>(bits),entry,++launcherUi.screenTileUse,face}).first;
    // The icons that are kept are too small for this size: a larger one replaces the picture when it is there.
    if(!sharp&&stamp.icon>DockImages::keptSide&&entry.kind==AppKind::application&&launcherUi.sharpAsked.insert(entry.target).second){
        launcherUi.sharpIcons.attach(bar,sharpIconsReady);
        static bool reported;
        if(!launcherUi.sharpIcons.ask(entry.target,stamp.icon)&&!std::exchange(reported,true))
            log(L"Launcher icons could not be loaded at their full size; keeping the smaller ones");
    }
    return &found->second;
}

// Lets go of the pictures that were asked for longest ago, so that `keep` stay.
void App::trimScreenTiles(size_t keep) {
    if(launcherUi.screenTiles.size()<=keep)return;
    std::vector<unsigned long long> uses;
    uses.reserve(launcherUi.screenTiles.size());
    for(const auto& [target,tile]:launcherUi.screenTiles)uses.push_back(tile.used);
    const auto oldestKept=uses.begin()+static_cast<std::ptrdiff_t>(uses.size()-keep);
    std::nth_element(uses.begin(),oldestKept,uses.end());
    const auto limit=*oldestKept;
    for(auto tile=launcherUi.screenTiles.begin();tile!=launcherUi.screenTiles.end();){
        if(tile->second.used>=limit){++tile;continue;}
        if(tile->second.bitmap)DeleteObject(tile->second.bitmap);
        launcherUi.sharpAsked.erase(tile->first); // Painted again, it asks again for its icon at the size drawn.
        tile=launcherUi.screenTiles.erase(tile);
    }
}

void App::clearScreenTiles() {
    for(auto& [target,tile]:launcherUi.screenTiles)if(tile.bitmap)DeleteObject(tile.bitmap);
    launcherUi.screenTiles.clear();
    launcherUi.screenTileReach=0;
    launcherUi.sharpAsked.clear();
    launcherUi.sharpIcons.cancel();
}

// Icons have arrived: the tiles that show them, and the folders that show them among the icons of others, are
// painted anew. A folder with none of them keeps its picture: painted again, it would lose the icons that have
// made way for others since, on a page that shows more icons than are kept.
void App::forgetScreenTiles(const std::vector<std::wstring>& targets) {
    const auto has=[&](const std::wstring& target){return std::find(targets.begin(),targets.end(),target)!=targets.end();};
    for(auto tile=launcherUi.screenTiles.begin();tile!=launcherUi.screenTiles.end();){
        bool stale=has(tile->first);
        if(!stale&&tile->second.item.kind==AppKind::folder){
            const auto group=launcherUi.gridFolderIcons.find(tile->first);
            stale=group==launcherUi.gridFolderIcons.end()||std::any_of(group->second.begin(),group->second.end(),has);
        }
        if(!stale){++tile;continue;}
        launcherUi.sharpAsked.erase(tile->first);
        DeleteObject(tile->second.bitmap);
        tile=launcherUi.screenTiles.erase(tile);
    }
    if(launcherScreen()&&launcherUi.gridViewport)SetTimer(bar,screenWarmTimer,screenWarmPause,nullptr);
}

// The pages beside the one on screen get the pictures of their tiles while nothing else happens, so that the
// first turn to them starts at once. A few tiles for each tick of the timer, which stops when all are there.
void App::warmScreenTiles() {
    constexpr int budget=screenWarmPause/2; // Milliseconds for one tick: half of the time stays free for input.
    const bool wanted=launcherScreen()&&launcherUi.gridViewport&&!toolClosing&&!appSearch&&!launcherUi.gridMatches.empty();
    if(!wanted){KillTimer(bar,screenWarmTimer);return;}
    if(launcherUi.started||screenMoving()||launcherUi.screenPress.held)return; // Later: now every millisecond belongs to the movement.
    const auto since=std::chrono::steady_clock::now();
    if(launcherUi.gridTooltip&&!launcherUi.gridButtons.empty()){
        screenTileTooltips.sync(launcherUi.gridTooltip,launcherUi.gridViewport);
        while(screenTileTooltips.nextSlot<launcherUi.gridButtons.size()){
            const auto tile=launcherUi.gridButtons[screenTileTooltips.nextSlot++];
            if(!screenTileTooltips.has(tile))screenTileTooltips.registerTile(launcherUi.gridTooltip,launcherUi.gridViewport,tile);
            const std::chrono::duration<double,std::milli> spent=std::chrono::steady_clock::now()-since;
            if(spent.count()>=budget)return;
        }
        screenTileTooltips.settled=true;
    }
    for(const int sheet:{launcherUi.gridOffset,launcherUi.gridOffset+1,launcherUi.gridOffset-1}){
        if(sheet<0||sheet>=launcherUi.gridPages.pages())continue;
        for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item){
            if(launcherUi.screenTiles.contains(launcherUi.gridMatches[item].target))continue;
            if(!screenTile(launcherUi.gridMatches[item])){KillTimer(bar,screenWarmTimer);return;} // They cannot be made; the tiles are drawn directly.
            const std::chrono::duration<double,std::milli> spent=std::chrono::steady_clock::now()-since;
            if(spent.count()>=budget)return;
        }
    }
    KillTimer(bar,screenWarmTimer);
}

// Copies the pictures of the tiles of a page into a picture with transparency. origin: where the grid starts in
// it. over: the picture already shows something, which stays where a tile lets it through.
bool App::paintScreenTiles(DWORD* pixels,int wide,int tall,int sheet,POINT origin,bool over) {
    const int tileWidth=launcherUi.gridPages.tileWidth,tileHeight=launcherUi.gridPages.tileHeight;
    for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item){
        const auto* tile=screenTile(launcherUi.gridMatches[item]);
        if(!tile)return false;
        const auto bounds=launcherUi.gridPages.bounds(item);
        const int left=bounds.left+origin.x,top=bounds.top+origin.y;
        const int x0=std::max(0,left),x1=std::min(wide,left+tileWidth),y0=std::max(0,top),y1=std::min(tall,top+tileHeight);
        if(x1<=x0)continue;
        for(int y=y0;y<y1;++y){
            const DWORD* from=tile->pixels+static_cast<size_t>(y-top)*tileWidth+(x0-left);
            DWORD* to=pixels+static_cast<size_t>(y)*wide+x0;
            if(!over){std::memcpy(to,from,static_cast<size_t>(x1-x0)*sizeof(DWORD));continue;}
            for(int x=x0;x<x1;++x,++from,++to){
                const DWORD alpha=*from>>24;
                if(alpha==255){*to=*from;continue;}
                if(!alpha)continue;
                // Both are premultiplied: what is below keeps the share that the tile leaves.
                const DWORD keep=255-alpha;
                DWORD low=(*to&0x00FF00FF)*keep+0x00800080,high=((*to>>8)&0x00FF00FF)*keep+0x00800080;
                low=((low+((low>>8)&0x00FF00FF))>>8)&0x00FF00FF;
                high=(high+((high>>8)&0x00FF00FF))&0xFF00FF00;
                *to=*from+(low|high);
            }
        }
    }
    return true;
}

// Paints the tiles of a page, and nothing else, into a picture as large as the grid.
ui::MotionStage::Paint App::screenPagePaint(int sheet) {
    return [this,sheet](HDC,DWORD* pixels,int wide,int tall){
        std::fill_n(pixels,static_cast<size_t>(wide)*tall,DWORD{0});
        if(paintScreenTiles(pixels,wide,tall,sheet,{0,0},false))return true;
        return paintScreenIcons(pixels,wide,tall,[&](HDC dc,COLORREF){
            for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item)
                drawScreenContent(dc,launcherUi.gridMatches[item],launcherUi.gridPages.bounds(item),0);
        });
    };
}

// A picture of what the launcher shows between its field and its dots: a page of the root, or the card of the
// open folder with its page. Nothing while a search has put both away.
std::optional<ScreenPicture> App::screenPicture(int sheet) {
    if(appSearch||!launcherUi.gridViewport)return std::nullopt;
    if(launcherUi.gridFolders.empty()){
        if(launcherUi.gridMatches.empty())return std::nullopt;
        return ScreenPicture{launcherUi.gridPages.grid,screenPagePaint(sheet)};
    }
    return ScreenPicture{launcherUi.screenFolder.card,[this,sheet](HDC,DWORD* pixels,int wide,int tall){
        const auto card=launcherUi.screenFolder.card;
        const POINT origin{launcherUi.gridPages.grid.left-card.left,launcherUi.gridPages.grid.top-card.top};
        const auto paint=[&](bool tiles){
            return paintScreenIcons(pixels,wide,tall,[&](HDC dc,COLORREF){
                const auto colors=palette();
                const auto moved=[&](RECT box){OffsetRect(&box,-card.left,-card.top);return box;};
                ui::card(dc,{0,0,wide,tall},lp(ui::panelRadius),launcherBackground(),launcherEdge());
                ui::label(dc,launcherUi.gridFolders.back().item.name,moved(launcherUi.screenFolder.title),launcherFont(bold),colors.text,
                    DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
                auto back=moved(launcherUi.screenFolder.back);
                const int glyph=lp(17);
                ui::icon(dc,Glyph::back,symbolAt(back.left+(width(back)-glyph)/2,back.top+(height(back)-glyph)/2,glyph),colors.text);
                if(launcherUi.screenDots.shown()&&!launcherUi.screenDots.text)for(int at=0;at<launcherUi.screenDots.count;++at){
                    const auto box=moved(launcherUi.screenDots.box(at));
                    const int size=lp(launcher::dotSize);
                    const int left=box.left+(width(box)-size)/2,top=box.top+(height(box)-size)/2;
                    ui::card(dc,{left,top,left+size,top+size},size/2,at==sheet?colors.text:
                        launcher::backdropDot(launcherBackground(),colors.text,.4));
                }
                if(tiles)for(auto item=launcherUi.gridPages.first(sheet);item<launcherUi.gridPages.last(sheet)&&item<launcherUi.gridMatches.size();++item){
                    auto bounds=launcherUi.gridPages.bounds(item);
                    OffsetRect(&bounds,origin.x,origin.y);
                    drawScreenContent(dc,launcherUi.gridMatches[item],bounds,0);
                }
            });
        };
        // The card first, then the pictures of the tiles on it; all of it drawn here where those cannot be made.
        return (paint(false)&&paintScreenTiles(pixels,wide,tall,sheet,origin,true))||paint(true);
    }};
}
}
