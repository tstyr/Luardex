#include "app/app.h"
#include "app/tool/app_grid_shared.h"
#include <ctime>

// The drawing of the launcher: its colours, the tiles of the list, the icons, and the field with what surrounds it.
namespace dx {
// One colour for the whole picture behind the launcher, or that of the theme where there is none.
COLORREF App::launcherPictureTone() const {
    if(!launcherScreen()||!launcherUi.backdropPicture.pixels)return palette().base;
    constexpr int across=8,down=5;
    int r=0,g=0,b=0;
    for(int row=0;row<down;++row)for(int column=0;column<across;++column){
        const auto x=static_cast<size_t>(launcherUi.backdropPicture.size.cx)*(2*column+1)/(2*across);
        const auto y=static_cast<size_t>(launcherUi.backdropPicture.size.cy)*(2*row+1)/(2*down);
        const auto pixel=launcherUi.backdropPicture.pixels[y*static_cast<size_t>(launcherUi.backdropPicture.size.cx)+x];
        r+=pixel>>16&255;g+=pixel>>8&255;b+=pixel&255;
    }
    constexpr int count=across*down;
    return RGB(r/count,g/count,b/count);
}

// What the content lies on where it does not lie on the picture itself: the window, or a card on the picture.
COLORREF App::launcherBackground() const {
    const auto colors=palette();
    if(highContrast()||!launcherScreen()||!launcherUi.backdropPicture.pixels)return colors.base;
    const auto under=launcherPictureTone();
    return launcher::backdropReadable(launcherUi.backdropTone,lightTheme()?ui::mix(under,RGB(255,255,255),launcher::cardBaseLight):
        ui::mix(ui::mix(under,colors.base,launcher::cardBase),colors.text,launcher::cardTint));
}

// The tile that holds the small icons of a folder.
COLORREF App::launcherFolderFace() const {
    const auto colors=palette();
    if(highContrast())return colors.card;
    const bool onPicture=launcherScreen()&&launcherUi.gridFolders.empty()&&!searchVisible()&&launcherUi.backdropPicture.pixels;
    if(!onPicture)return ui::mix(launcherBackground(),colors.text,.07);
    const auto under=launcherPictureTone();
    return lightTheme()?ui::mix(under,RGB(255,255,255),.6):ui::mix(under,colors.text,.12);
}

// The edge of such a card or window, which only helps where the two sides are alike.
COLORREF App::launcherEdge() const {
    const auto colors=palette();
    return highContrast()?colors.line:ui::mix(launcherBackground(),colors.text,.08);
}

// Secondary text and signs on it.
COLORREF App::launcherQuiet() const {
    const auto colors=palette();
    return ui::readable(colors.quiet,colors.text,launcherBackground());
}

// The plate under the pointer (level 1) or under a press (level 2), on top of what lies beneath it. The
// theme's raised colour is close to the launcher's own surface, where a plate in it cannot be seen.
COLORREF App::launcherFace(COLORREF under,double level) const {
    const auto colors=palette();
    if(highContrast())return level<=launcher::hoverLevel?ui::mix(under,colors.raised,level):
        ui::mix(colors.raised,colors.hover,level-launcher::hoverLevel);
    return ui::mix(under,colors.text,level<=launcher::hoverLevel?.065*level:.065+.045*(level-launcher::hoverLevel));
}

void App::paintGridTile(const DRAWITEMSTRUCT& item) {
    // A button draws itself at once when it is renamed, also where the list has scrolled it out of sight.
    if(!RectVisible(item.hDC,&item.rcItem))return;
    const double level=launcherLevel(item.hwndItem,(item.itemState&ODS_SELECTED)?launcher::pressLevel:
        GetPropW(item.hwndItem,buttonHover)?launcher::hoverLevel:launcher::restLevel);
    auto frame=item;
    if(launcherUi.gridScrollMotion.active)if(const auto source=CreateCompatibleDC(item.hDC)){
        auto& picture=launcherUi.gridPictures[item.hwndItem];
        const bool fresh=!picture.bitmap;
        if(fresh)picture.bitmap=CreateCompatibleBitmap(item.hDC,width(item.rcItem),height(item.rcItem));
        const auto old=picture.bitmap?SelectObject(source,picture.bitmap):nullptr;
        if(old){
            if(fresh||picture.state!=item.itemState||picture.level!=level){
                frame.hDC=source;
                drawGridItem(frame,level);
                picture.state=item.itemState;picture.level=level;
            }
            BitBlt(item.hDC,0,0,width(item.rcItem),height(item.rcItem),source,0,0,SRCCOPY);
            SelectObject(source,old);
        }
        DeleteDC(source);
        if(old)return;
        launcherUi.gridPictures.erase(item.hwndItem);
    }
    bufferedPaint(item.hDC,item.rcItem,[&](HDC output){
        frame.hDC=output;
        drawGridItem(frame,level);
    });
}

void App::drawGridItem(const DRAWITEMSTRUCT& item,double level) {
    const auto colors=palette();
    const auto bounds=item.rcItem;
    const auto dc=item.hDC;
    const int id=static_cast<int>(item.CtlID);
    const auto slot=static_cast<size_t>(id-gridItemId);
    if(launcherScreen()){drawScreenItem(item,level);return;}
    ui::fill(dc,bounds,launcherBackground());
    if(slot>=launcherUi.visibleGrid.size())return;
    const auto& entry=launcherUi.visibleGrid[slot];
    const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    if(level>0||focus){
        RECT fill=bounds;InflateRect(&fill,-lp(3),-lp(2));
        ui::card(dc,fill,lp(12),level>0?launcherFace(launcherBackground(),level):CLR_INVALID,
            focus?colors.focus:CLR_INVALID);
    }
    const auto at=launcherUi.gridLayout.sectionOf(launcherUi.gridFirst+slot);
    const bool recent=at<launcherUi.gridSections.size()&&launcherUi.gridSections[at].kind==launcher::sectionRecent;
    const bool line=cfg.launcherList||recent;
    const int size=lp(recent?std::min(cfg.launcherIcon,30):cfg.launcherIcon);
    const int iconX=line?lp(13):(width(bounds)-size)/2;
    const int iconY=line?(height(bounds)-size)/2:lp(11);
    const auto iconArea=symbolAt(iconX,iconY,size);
    drawLauncherIcon(dc,entry,iconArea);
    if(line){
        RECT title{iconArea.right+lp(10),bounds.top,bounds.right-lp(10),bounds.bottom};
        const auto used=recent?std::find_if(launcherUi.uses.begin(),launcherUi.uses.end(),
            [&](const LauncherUse& use){return sameTarget(entry,use.target);}):launcherUi.uses.end();
        wchar_t date[64]{};
        if(used!=launcherUi.uses.end()&&used->last<=static_cast<std::uint64_t>(INT64_MAX)){
            const auto stamp=static_cast<std::time_t>(used->last);
            std::tm local{};
            if(localtime_s(&local,&stamp)==0){
                const SYSTEMTIME day{static_cast<WORD>(local.tm_year+1900),static_cast<WORD>(local.tm_mon+1),0,
                    static_cast<WORD>(local.tm_mday)};
                GetDateFormatEx(LOCALE_NAME_USER_DEFAULT,DATE_SHORTDATE,&day,nullptr,date,static_cast<int>(std::size(date)),nullptr);
            }
        }
        if(date[0])title.bottom=bounds.top+height(bounds)/2+lp(3);
        surfaceText(dc,entry.name,title,launcherFont(font),colors.text);
        if(date[0])surfaceText(dc,date,{title.left,title.bottom-lp(2),title.right,bounds.bottom-lp(4)},launcherFont(smallFont),launcherQuiet());
    }else{
        const int labelTop=iconArea.bottom+lp(6);
        ui::label(dc,entry.name,{lp(6),labelTop,bounds.right-lp(6),std::min(bounds.bottom-lp(2),static_cast<LONG>(labelTop+lp(36)))},
            launcherFont(smallFont),colors.text,DT_CENTER|DT_WORDBREAK|DT_END_ELLIPSIS|DT_EDITCONTROL|DT_NOPREFIX);
    }
}

void App::drawLauncherIcon(HDC dc, const AppItem& entry, RECT iconArea) {
    const auto colors=palette();
    const int size=width(iconArea),iconX=iconArea.left,iconY=iconArea.top;
    const auto paintIcon=[&](const std::wstring& target,RECT area){
        std::shared_ptr<const DockImages::Image> image;
        // The icons of the pages come first where the launcher covers the screen, in the search window too: the
        // store of the app has given them up.
        const auto* shelved=cfg.launcherStyle==launcher::styleScreen?launcherUi.shelf.find(target):nullptr;
        if(!shelved)image=launcherUi.heldIcons.find(target,[&]()->std::shared_ptr<const DockImages::Image>{
            std::lock_guard lock(index.mutex);
            if(const auto found=index.images.find(target);found!=index.images.end())return found->second;
            if(searchVisible()&&index.pending.size()<96&&
                std::find(index.pending.begin(),index.pending.end(),target)==index.pending.end()){
                index.pending.push_back(target);
                index.work.notify_one();
            }
            return nullptr;
        });
        // An icon that was asked for and could not be loaded is there without pixels, and is not asked for again.
        const auto* picture=shelved?shelved:image.get();
        if(!picture||!DockImages::draw(dc,area,*picture)){
            InflateRect(&area,-width(area)/7,-height(area)/7);
            ui::icon(dc,entry.kind==AppKind::file?Glyph::folder:Glyph::apps,area,colors.quiet);
        }
    };
    if(entry.kind==AppKind::folder){
        // In the window four small icons; on the whole screen up to nine on a rounded tile of the size of an icon.
        const bool wide=launcherScreen();
        const int across=wide?3:2;
        ui::card(dc,iconArea,wide?size*2/9:lp(10),launcherFolderFace());
        const auto children=launcherUi.gridFolderIcons.find(entry.target);
        if(children==launcherUi.gridFolderIcons.end()||children->second.empty()){
            auto glyph=iconArea;InflateRect(&glyph,-size/5,-size/5);
            ui::icon(dc,Glyph::folder,glyph,colors.accent);
        }else{
            const int inset=wide?size/9:lp(4), gap=wide?size/18:lp(2), cell=std::max(1,(size-2*inset-(across-1)*gap)/across);
            for(size_t i=0;i<children->second.size()&&i<static_cast<size_t>(across*across);++i){
                const int x=iconX+inset+static_cast<int>(i%across)*(cell+gap);
                const int y=iconY+inset+static_cast<int>(i/across)*(cell+gap);
                paintIcon(children->second[i],symbolAt(x,y,cell));
            }
        }
    }else paintIcon(entry.target,iconArea);
}

// The colour of the search field and of everything in it. It is one tone of what lies behind the field, so that
// the text box in it, which can only have a plain colour, has no edges of its own.
COLORREF App::launcherFieldColor() const {
    const auto colors=palette();
    if(highContrast())return colors.card;
    const auto plain=ui::mix(colors.base,colors.text,launcher::fieldTint);
    if(!launcherScreen()||!launcherUi.backdropPicture.pixels)return plain;
    const auto field=launcherChrome().field;
    constexpr int across=7,down=3;
    int r=0,g=0,b=0;
    for(int row=0;row<down;++row)for(int column=0;column<across;++column){
        const int x=field.left+width(field)*(2*column+1)/(2*across),y=field.top+height(field)*(2*row+1)/(2*down);
        if(x<0||y<0||x>=launcherUi.backdropPicture.size.cx||y>=launcherUi.backdropPicture.size.cy)return plain;
        const auto pixel=launcherUi.backdropPicture.pixels[static_cast<size_t>(y)*launcherUi.backdropPicture.size.cx+x];
        r+=pixel>>16&255;g+=pixel>>8&255;b+=pixel&255;
    }
    constexpr int count=across*down;
    const COLORREF under=RGB(r/count,g/count,b/count);
    return launcher::backdropReadable(launcherUi.backdropTone,lightTheme()?ui::mix(under,RGB(255,255,255),launcher::fieldTintLight):
        ui::mix(under,colors.text,launcher::fieldTint));
}

// The field is a part of the surface behind it, a little brighter, and has no frame. origin: where the drawing
// starts in the window, for the buttons that stand in the field and draw the piece of it that they cover.
void App::drawLauncherField(HDC dc,POINT origin) {
    const auto colors=palette();
    auto field=launcherChrome().field;
    OffsetRect(&field,-origin.x,-origin.y);
    const bool focused=GetFocus()==find;
    const double glow=find?launcherLevel(find,focused?launcher::hoverLevel:launcher::restLevel):0;
    const auto face=launcherFieldColor();
    // High contrast always has a frame. Elsewhere the caret shows where the text goes, and the edge only helps.
    ui::card(dc,field,height(field)/2,face,highContrast()?focused?colors.focus:colors.line:
        ui::mix(face,colors.text,.05+.09*glow));
}

void App::drawLauncher(HDC dc,RECT area) {
    if(launcherScreen()){drawLauncherScreen(dc,area);return;}
    const auto colors=palette();
    ui::fill(dc,area,launcherBackground());
    const auto chrome=launcherChrome();
    const int left=lp(launcher::inset),right=area.right-left;
    drawLauncherField(dc,{});
    ui::icon(dc,Glyph::search,chrome.icon,ui::readable(colors.quiet,colors.text,launcherFieldColor()));
    if(const auto caption=launcherCaption();toolType==Tool::apps&&!caption.empty())
        surfaceText(dc,caption,{left+lp(4),chrome.captionTop,right,chrome.captionBottom},launcherFont(bold),colors.text);
    if(searchVisible()){
        const RECT line{left+lp(13),chrome.listBottom-lp(22),right,chrome.listBottom+lp(3)};
        if(results.empty()){
            const auto message=!indexReady||searchWaiting()?L"検索しています…":latestSearch.empty()?L"表示できるアプリがありません":
                L"一致する項目がありません";
            surfaceText(dc,message,{left+lp(13),chrome.listTop,right,chrome.listTop+lp(launcher::searchRowHeight)},launcherFont(font),colors.text);
        }
        if(const auto* told=searchStatus())surfaceText(dc,told,line,launcherFont(smallFont),launcherQuiet());
    }
    ui::card(dc,area,lp(ui::panelRadius),CLR_INVALID,launcherEdge());
}
}
