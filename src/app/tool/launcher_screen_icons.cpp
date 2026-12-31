#include "app/app.h"
#include "app/tool/launcher_screen_shared.h"

// The icons of the pages of the launcher that covers the screen: at the size of its tiles, packed while it is
// closed, and loaded before it is opened (launcher_icons.h).
namespace dx {
namespace {
constexpr UINT launcherRestStep=30; // Between the parts of what is then done, launcherRestPart icons each.
constexpr size_t launcherRestPart=24;
constexpr int launcherRestMost=10; // Tries, this far apart, while icons are still on their way.
constexpr UINT launcherAheadStep=150; // Milliseconds between two looks while icons are loaded ahead,
constexpr size_t launcherAheadMost=2; // and how many loaders read them: one stays free for the Dock (iconLoaders).
constexpr size_t shelfRoom=160;       // Icons at the size of a tile that the shelf has room for.
}

int App::shelfTileSide() const { return std::clamp(launcherUi.gridPages.icon,16,DockImages::keptSide); }
// A folder shows up to nine icons on a tile of the size of an icon (drawLauncherIcon).
int App::shelfSmallSide() const { return std::clamp((launcherUi.gridPages.icon-2*(launcherUi.gridPages.icon/9)-2*(launcherUi.gridPages.icon/18))/3,8,DockImages::keptSide); }
// Room for the icons of four to five pages at the size of a tile: 3 MB at 100 %, 10 MB from 180 % on.
size_t App::shelfBudget() const { return shelfRoom*shelfTileSide()*shelfTileSide()*4; }

// What the items from `first` up to `last` show, and how large: their own icons, and those inside the folders.
std::vector<launcher::IconShelf::Want> App::shelfWants(size_t first,size_t last) const {
    std::vector<launcher::IconShelf::Want> wants;
    const int tileSide=shelfTileSide(),smallSide=shelfSmallSide();
    for(auto at=first;at<last&&at<launcherUi.gridMatches.size();++at){
        const auto& item=launcherUi.gridMatches[at];
        if(item.kind==AppKind::settings||item.kind==AppKind::plugin)continue; // They are drawn as symbols.
        if(item.kind!=AppKind::folder)wants.push_back({item.target,tileSide});
        else if(const auto group=launcherUi.gridFolderIcons.find(item.target);group!=launcherUi.gridFolderIcons.end())
            for(const auto& target:group->second)wants.push_back({target,smallSide});
    }
    return wants;
}

// Icons that the loaders have brought go from the 128 pixels of the app's own store to the size of a tile, and
// leave that store: the Dock has taken what it shows before this.
void App::shelveLauncherIcons(const std::vector<std::wstring>& targets) {
    std::vector<std::pair<std::wstring,launcher::IconShelf::Picture>> taken;
    // The Dock takes its pictures from the same store, when the message of their arrival is handled. One that
    // it still waits for stays there too, or a pinned app that is also on this page would stay without its icon.
    const auto dockWaits=[&](const std::wstring& target){
        return std::any_of(dockItems.begin(),dockItems.end(),[&](const auto& item){return equal(item.exe,target)&&!dockImages.find(item.exe);});
    };
    {
        std::lock_guard lock(index.mutex);
        for(const auto& target:targets){
            const auto found=index.images.find(target);
            if(found==index.images.end())continue;
            taken.emplace_back(target,found->second);
            if(dockWaits(target))continue;
            index.images.erase(found);
            std::erase(index.cachedOrder,target);
        }
    }
    const int side=shelfTileSide();
    const auto budget=shelfBudget();
    for(const auto& [target,picture]:taken)launcherUi.shelf.put(target,picture,side,budget);
}

// The queue of the loaders takes 96 icons, and a page of folders shows more. When icons have arrived, those of
// the page on screen that are still missing are asked for, each once (launcher::iconsToAsk).
void App::askGridImagesLeft() {
    if(!launcherScreen()||!launcherUi.gridViewport||appSearch||toolClosing)return;
    const auto wants=shelfWants(launcherUi.gridFirst,launcherUi.gridFirst+launcherUi.visibleGrid.size());
    std::lock_guard lock(index.mutex);
    if(index.pending.size()>=96)return;
    std::vector<std::wstring> wanted;
    wanted.reserve(wants.size());
    for(const auto& want:wants)
        if(launcherUi.shelf.side(want.target)<want.side&&!index.images.contains(want.target))wanted.push_back(want.target);
    const auto next=launcher::iconsToAsk(wanted,launcherUi.gridImagesAsked,96-index.pending.size(),[&](const std::wstring& target){
        return std::find(index.pending.begin(),index.pending.end(),target)!=index.pending.end();
    });
    if(next.empty())return;
    for(const auto& target:next)index.pending.push_back(target);
    index.work.notify_all();
}

// The launcher has been closed for a while. Its icons are packed, and those that the app keeps at 128 pixels
// join them, so that the app at rest is no heavier for a launcher that shows three pages of icons at once, and
// opened again it has all of them at once. A part of them at a time: the bar and the Dock do not wait for it.
void App::restLauncherIcons() {
    KillTimer(bar,launcherRestTimer);
    if(cfg.launcherStyle!=launcher::styleScreen){
        // The launcher in a window draws from the store of the app, as it always did.
        if(!tool||toolType!=Tool::apps){launcherUi.shelf.clear();launcherUi.shelfRest={};}
        return;
    }
    // Not while a window draws them. Its closing asks again (closeLauncherScreen).
    if(tool)return;
    std::unique_lock lock(index.mutex);
    // Not between the arrival of an icon and the Dock taking it, and not while more are on their way.
    if(index.imagesPosted||!index.arrived.empty()||!index.pending.empty()){
        // Loaders that never answer must not keep a timer running for good: the icons stay then, as they
        // always did, until the launcher has been closed once more.
        const bool again=++launcherUi.restTries<=launcherRestMost;
        lock.unlock();
        if(again)SetTimer(bar,launcherRestTimer,launcherRestDelay,nullptr);
        return;
    }
    std::unordered_set<std::wstring_view> own;
    for(const auto& item:index.menu)own.insert(item.target);
    const auto known=[&](const std::wstring& target){return own.contains(target);};
    // What a search and the Dock have shown besides the apps of the menu is let go, as it always was after the
    // launcher. While that has not been opened, only its own icons are here (loadLauncherAhead), and the others stay.
    if(launcherUi.opened){
        std::erase_if(index.images,[&](const auto& image){return !known(image.first);});
        std::erase_if(index.cachedOrder,[&](const auto& target){return !known(target);});
    }
    launcherUi.shelf.retain(known,launcherUi.shelfRest.first);
    std::vector<std::pair<std::wstring,launcher::IconShelf::Picture>> late;
    auto next=index.images.begin();
    while(launcherUi.shelfRest.side&&next!=index.images.end()&&late.size()<launcherRestPart){
        if(!known(next->first)){++next;continue;}
        auto image=index.images.extract(next++);
        std::erase(index.cachedOrder,image.key());
        late.emplace_back(std::move(image.key()),std::move(image.mapped()));
    }
    bool more=launcherUi.shelfRest.side&&std::any_of(next,index.images.end(),[&](const auto& image){return known(image.first);});
    if(!more&&launcherUi.opened){
        index.images.clear();
        index.cachedOrder.clear();
    }
    lock.unlock();
    for(const auto& [target,picture]:late)launcherUi.shelf.put(target,picture,launcherUi.shelfRest.side,launcherUi.shelfRest.budget);
    if(!more)more=!launcherUi.shelf.rest(launcherUi.shelfRest.first,launcherUi.shelfRest.budget,launcherRestPart);
    if(more)SetTimer(bar,launcherRestTimer,launcherRestStep,nullptr);
}

// The icons of the first page and of the one beside it, which the launcher asks for as soon as it opens
// (queueGridImages). They are found by the steps of an opening, in the members that it uses: no window is open that
// could read them, and they are left as the closing of a launcher leaves them.
std::vector<launcher::IconShelf::Want> App::firstScreenWants() {
    const auto type=std::exchange(toolType,Tool::apps);
    const bool covers=std::exchange(launcherUi.full,true);
    launcherUi.gridFilter=launcher::Filter::all;
    launcherUi.gridOrder=static_cast<launcher::Order>(cfg.launcherOrder);
    collectGridMatches({});
    launcherUi.gridPages=measureRootPages(launcherContent());
    launcherUi.shelfRest={shelfWants(0,launcherUi.gridPages.perPage()),shelfTileSide(),shelfBudget()};
    auto wants=shelfWants(0,2*launcherUi.gridPages.perPage());
    launcherUi.gridMatches.clear();launcherUi.gridSections.clear();launcherUi.gridFolderIcons.clear();
    launcherUi.gridPages={};
    launcherUi.full=covers;
    toolType=type;
    return wants;
}

// Before the launcher has been opened. The catalog brings the first icons of the menu; those that the launcher asks
// for beyond them follow here, behind everything else that the loaders have to do. They go where the icons of a closed
// launcher are (restLauncherIcons), so the app at rest does not hold them at 128 pixels.
void App::loadLauncherAhead() {
    KillTimer(bar,launcherAheadTimer);
    // The launcher in a window draws from the store of the app, which stays as it is.
    if(launcherUi.ahead.over()||safe||exiting||cfg.launcherStyle!=launcher::styleScreen)return;
    if(tool){launcherUi.ahead.forget();return;} // Its closing goes on with this.
    bool arriving;
    size_t waiting,reading,there;
    {
        std::lock_guard lock(index.mutex);
        if(!index.ready)return; // appsReady goes on with this.
        arriving=index.imagesPosted||!index.arrived.empty();
        waiting=index.pending.size();
        reading=index.loading.size();
        there=index.images.size();
    }
    launcherUi.ahead.look(waiting+reading+(arriving?1:0),there);
    if(launcherUi.ahead.over()){
        if(dataProfile()==DataProfile::development)
            log(L"Launcher icons ahead: "+std::to_wstring(launcherUi.ahead.asked())+L" asked for after those of the start");
        if(launcherUi.shelfRest.side){launcherUi.restTries=0;restLauncherIcons();}
        return;
    }
    if(!waiting){
        if(!launcherUi.ahead.planned())launcherUi.ahead.plan(firstScreenWants(),shelfRoom);
        if(!arriving&&there>=launcherRestPart){launcherUi.restTries=0;restLauncherIcons();}
        std::lock_guard lock(index.mutex);
        const auto has=[&](const launcher::IconShelf::Want& want){
            return launcherUi.shelf.side(want.target)>=want.side||index.images.contains(want.target)||
                std::find(index.loading.begin(),index.loading.end(),want.target)!=index.loading.end();
        };
        if(reading<launcherAheadMost)
            for(auto& target:launcherUi.ahead.next(launcherAheadMost-reading,has))index.pending.push_back(std::move(target));
        index.work.notify_all();
    }
    SetTimer(bar,launcherAheadTimer,launcherAheadStep,nullptr);
}

// Icons at the size of the pages have been loaded. Each takes the place of the smaller one on the shelf, and is
// there when the launcher opens again.
void App::showSharpIcons() {
    auto loaded=launcherUi.sharpIcons.take();
    if(!launcherScreen()||!launcherUi.gridViewport)return;
    std::vector<std::wstring> sharper;
    for(auto& icon:loaded){
        // Compared with the size as the loader counts it: above its largest, an icon comes at the largest.
        if(!icon.image.pixels||icon.side!=launcher::SharpIcons::sideFor(launcherUi.gridPages.icon))continue;
        launcherUi.shelf.put(icon.target,std::make_shared<const DockImages::Image>(std::move(icon.image)),icon.side,shelfBudget());
        sharper.push_back(icon.target);
    }
    if(!sharper.empty())showGridImages(sharper);
}
}
