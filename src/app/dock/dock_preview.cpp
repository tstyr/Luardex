// The windows of an app over its button in the Dock.
#include "app/app.h"
#include "app/display_area.h"
#include "app/dock/dock_shared.h"

namespace dx {
namespace {
constexpr int dockPreviewPollMs=45;
}

void App::closePreview() {
    dockUi.previewDue=0;
    dockUi.previewHeld={};
    if(bar)KillTimer(bar,dockPreviewTimer);
    hideTip(dockTip);
    if(previewImage&&IsWindowVisible(previewImage))ShowWindow(previewImage,SW_HIDE);
    if(preview&&IsWindowVisible(preview))ShowWindow(preview,SW_HIDE);
    for(auto& tile:previewTiles){
        if(tile.thumbnail)DwmUnregisterThumbnail(tile.thumbnail);
        tile.thumbnail=nullptr;tile.target=nullptr;
    }
    previewWindows.clear();
}
bool App::overDockPreview(POINT point) const {
    if (previewWindows.empty() || !IsWindowVisible(preview)) return false;
    const auto slot = dockUi.hovered;
    if (slot < 0 || static_cast<size_t>(slot) >= dockChildren.size()) return false;
    RECT bounds{}, anchor{};
    return GetWindowRect(preview, &bounds) && GetWindowRect(dockChildren[slot], &anchor) &&
        (dockPreviewContains(bounds, anchor.top, point) || dockPreviewContains(dockUi.previewHeld, anchor.top, point));
}
bool App::pressingDockPreview() const {
    const auto captured = GetCapture();
    return captured && preview && GetParent(captured) == preview;
}
// Called with every new position, and by the preview's timer while the pointer rests.
bool App::reachingDockPreview(int at, POINT point) {
    if (previewWindows.empty() || !IsWindowVisible(preview)) return false;
    const auto now = ticks();
    if (at == dockUi.hovered) {
        dockUi.previewFrom = dockUi.previewReach = point;
        dockUi.previewReachAt = now;
        return false;
    }
    RECT bounds{};
    if (!GetWindowRect(preview, &bounds) || !dockPreviewAhead(bounds, dockUi.previewFrom, point)) return false;
    if (point.y < dockUi.previewReach.y) {
        dockUi.previewReach = point;
        dockUi.previewReachAt = now;
    }
    return now - dockUi.previewReachAt < dockPreviewReachMs;
}

void App::dockPreviewCommand(HWND control) {
    const auto tile = std::find_if(previewTiles.begin(), previewTiles.end(),
        [&](const auto& entry) { return entry.open == control || entry.close == control; });
    if (tile == previewTiles.end() || !IsWindowVisible(preview)) return;
    // Closing the preview clears the tile.
    const auto target = tile->target;
    const bool closing = tile->close == control;
    const auto windows = dockPreviewWindows();
    if (!target || std::find(windows.begin(), windows.end(), target) == windows.end()) return;
    // The list comes from the last window scan. The HWND may since have gone to another app.
    const auto exe = dockItems[dockUi.hovered - 1].exe;
    // With other windows left the preview stays, and is laid out again once this one is gone.
    if (!closing || windows.size() == 1) hoverDock(-1);
    if (closing) {
        if (!matchesDockWindow(target, exe)) return;
        if (!PostMessageW(target, WM_CLOSE, 0, 0)) log(L"Could not close the Dock preview window");
        return;
    }
    if (tool && toolType == Tool::apps) closeTool();
    if (matchesDockWindow(target, exe)) activate(target);
}

std::vector<HWND> App::dockPreviewWindows() const {
    std::vector<HWND> result;
    if(dockUi.hovered<=0||static_cast<size_t>(dockUi.hovered)>dockItems.size())return result;
    // DWM keeps the last picture of a minimized window, or stands in its icon if it was never shown.
    for(const auto hwnd:dockItems[dockUi.hovered-1].windows)
        if(IsWindowVisible(hwnd))result.push_back(hwnd);
    // The Dock lists windows by Z-order. Those on the open preview keep their places when it changes.
    orderDockPreview(result,previewWindows);
    return result;
}
void App::showDockPreview() {
    if(dockUi.hovered<0||static_cast<size_t>(dockUi.hovered)>=dockChildren.size()||!dockUi.shown||dockUi.menuOpen||GetCapture())return;
    RECT anchor{};
    if(!GetWindowRect(dockChildren[dockUi.hovered],&anchor))return;
    auto windows=dockPreviewWindows();
    POINT cursor{};
    RECT held{};
    if(GetCursorPos(&cursor)&&overDockPreview(cursor)&&GetWindowRect(preview,&held))
        UnionRect(&held,&held,&dockUi.previewHeld);
    closePreview();
    previewWindows=std::move(windows);
    dockTip.lines[0]=windowText(dockChildren[dockUi.hovered]);
    const int centerX=anchor.left+width(anchor)/2;
    if(showPreviewTiles(centerX,anchor.top)){
        dockUi.previewHeld=held;
        return;
    }
    placeTip(dockTip,centerX,anchor.top-p(tooltipHeight)-p(13),width(screen.rcMonitor)-2*p(9));
}
bool App::showPreviewTiles(int centerX,LONG anchorTop) {
    if(previewWindows.empty())return false;
    if(!preview)preview=window(previewClass,L"Dock プレビュー",WS_POPUP|WS_CLIPCHILDREN,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
    if(preview&&!previewImage){
        previewImage=window(previewClass,L"Dock キャプチャ",WS_POPUP,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
        if(previewImage)SetWindowLongPtrW(previewImage,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(preview));
    }
    if(!preview||!previewImage)return false;

    const int inset=p(ui::dockPreviewInset),header=p(ui::dockPreviewHeader),gap=p(13);
    const SIZE limit{width(screen.rcMonitor)-2*p(9),anchorTop-screen.rcMonitor.top-gap};
    const SIZE imageLimit{std::min<LONG>(p(250),limit.cx-2*inset),std::min<LONG>(p(166),limit.cy-header-inset)};
    const int minWidth=std::min<LONG>(p(126),limit.cx);
    const auto capacity=dockPreviewCapacity(limit,minWidth,inset,header);
    if(!capacity)return false;
    // The tile takes ownership only after DWM, both buttons and the clipping region are ready.
    using Thumbnail=std::unique_ptr<std::remove_pointer_t<HTHUMBNAIL>,decltype(&DwmUnregisterThumbnail)>;
    struct Capture { HWND window; Thumbnail thumbnail; };
    std::vector<Capture> captures;
    std::vector<SIZE> sizes;
    for(const auto source:previewWindows){
        HTHUMBNAIL handle{};
        if(FAILED(DwmRegisterThumbnail(previewImage,source,&handle)))continue;
        Thumbnail thumbnail(handle,DwmUnregisterThumbnail);
        SIZE natural{};
        if(FAILED(DwmQueryThumbnailSourceSize(handle,&natural))||natural.cx<=0||natural.cy<=0)continue;
        captures.push_back({source,std::move(thumbnail)});
        sizes.push_back(natural);
        if(sizes.size()>capacity)break; // One extra tells the layout that even the smallest grid must be cut.
    }
    const auto grid=dockPreviewGrid(sizes,imageLimit,limit,minWidth,inset,header);
    if(grid.cells.empty())return false;
    const int w=grid.card.cx,h=grid.card.cy;
    const int radius=std::max(0,p(cardCorner())-inset),closeSize=p(ui::dockPreviewClose),edge=p(ui::dockPreviewEdge);
    // One window shows every capture, cut to the pictures so that the titles below stay visible.
    std::unique_ptr<std::remove_pointer_t<HRGN>,decltype(&DeleteObject)> pictures(CreateRectRgn(0,0,0,0),DeleteObject);
    if(!pictures)return false;
    size_t shown=0;
    for(size_t i=0;i<grid.cells.size();++i){
        auto& [source,thumbnail]=captures[i];
        const auto& [cell,image]=grid.cells[i];
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags=DWM_TNP_RECTDESTINATION|DWM_TNP_VISIBLE|DWM_TNP_OPACITY;
        props.fVisible=TRUE;
        props.opacity=255;
        props.rcDestination=image;
        if(FAILED(DwmUpdateThumbnailProperties(thumbnail.get(),&props)))continue;
        if(shown==previewTiles.size()){
            DockPreviewTile added;
            added.open=button(preview,L"",previewOpenId,0,0,0);
            added.close=button(preview,L"",previewCloseId,0,0,0);
            if(!added.open||!added.close){
                if(added.open)DestroyWindow(added.open);
                if(added.close)DestroyWindow(added.close);
                break;
            }
            previewTiles.push_back(added);
        }
        const int iw=width(image),ih=height(image);
        const auto shape=ui::SurfaceShape{iw,ih,std::min(radius,std::min(iw,ih)/2)}.region();
        if(!shape)continue;
        const bool clipped=OffsetRgn(shape,image.left,image.top)!=ERROR&&
            CombineRgn(pictures.get(),pictures.get(),shape,RGN_OR)!=ERROR;
        DeleteObject(shape);
        if(!clipped){closePreview();return false;}
        auto& tile=previewTiles[shown++];
        tile.target=source;tile.thumbnail=thumbnail.release();
        // The app's name is enough for its only window; several are told apart by their titles.
        auto title=previewWindows.size()>1?windowText(source):dockTip.lines[0];
        if(title.empty())title=dockTip.lines[0];
        SetWindowTextW(tile.open,title.c_str());
        SetWindowTextW(tile.close,(title+L" を閉じる").c_str());
        RemovePropW(tile.open,buttonHover);
        SetWindowPos(tile.close,HWND_TOP,cell.right-inset-closeSize,cell.top+inset,closeSize,closeSize,
            SWP_NOACTIVATE|SWP_SHOWWINDOW);
        SetWindowPos(tile.open,tile.close,cell.left+edge,cell.top+edge,width(cell)-2*edge,height(cell)-2*edge,
            SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
    for(size_t i=shown;i<previewTiles.size();++i){
        ShowWindow(previewTiles[i].open,SW_HIDE);
        ShowWindow(previewTiles[i].close,SW_HIDE);
    }
    if(!shown)return false;
    if(!SetWindowRgn(previewImage,pictures.get(),TRUE)){closePreview();return false;}
    pictures.release(); // Owned by Windows from here.
    const int x=std::clamp(centerX-w/2,static_cast<int>(screen.rcMonitor.left)+p(9),
        static_cast<int>(screen.rcMonitor.right)-w-p(9));
    const int y=anchorTop-h-gap;
    crop(preview,w,h,p(cardCorner()));
    if(!SetWindowPos(preview,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW)||
       !SetWindowPos(previewImage,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW)){
        closePreview();return false;
    }
    RedrawWindow(preview,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    SetTimer(bar,dockPreviewTimer,dockPreviewPollMs,nullptr);
    return true;
}
void App::drawPreviewButton(const DRAWITEMSTRUCT& item) {
    const auto rect=item.rcItem;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    ui::fill(item.hDC,rect,materialFor(true).tone);
    const int inset=p(ui::dockPreviewInset);
    if(item.CtlID==previewCloseId){
        ui::card(item.hDC,rect,std::max(0,p(cardCorner())-inset),pressed?RGB(151,28,42):RGB(190,35,55),CLR_INVALID);
        const int size=p(14);
        ui::icon(item.hDC,Glyph::close,
            symbolAt((width(rect)-size)/2,(height(rect)-size)/2,size),RGB(255,255,255));
        return;
    }
    const auto& colors=palette();
    const int edge=p(ui::dockPreviewEdge);
    if(pressed||GetPropW(item.hwndItem,buttonHover))
        ui::card(item.hDC,rect,std::max(0,p(cardCorner())-edge),CLR_INVALID,colors.accent);
    ui::label(item.hDC,windowText(item.hwndItem),
        {inset-edge,-edge,rect.right+edge-2*inset-p(ui::dockPreviewClose),p(ui::dockPreviewHeader)-edge},
        smallFont,colors.text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}
} // namespace dx
