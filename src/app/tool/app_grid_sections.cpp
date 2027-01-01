#include "app/app.h"
#include "app/tool/app_grid_shared.h"
#include "app/tool/launcher_initials.h"

// What the list of the launcher holds: the apps and folders that match, their sections with the headings, and the
// record of what was opened.
namespace dx {
namespace {
constexpr int headingHeight=32, headingGap=8, letterHeight=24;
// An app is "often used" once it has been opened this many times.
constexpr std::uint32_t frequentUses=2;

template<class List,class Predicate>
int rank(const List& items,Predicate match) {
    const auto found=std::find_if(items.begin(),items.end(),match);
    return found==items.end()?INT_MAX:static_cast<int>(found-items.begin());
}
}

// Puts the apps and folders of the folder and filter on screen into gridMatches: all of them, or those a query
// finds there and below.
void App::collectGridMatches(const std::wstring& query) {
    const auto folder=launcherUi.gridFolders.empty()?std::wstring{}:launcherUi.gridFolders.back().item.target;
    const auto prefix=folder+L"\\";
    const bool root=folder.empty(), global=root&&(launcherUi.gridFilter==launcher::Filter::favorites||launcherUi.gridFilter==launcher::Filter::recent);
    const bool sectioned=root&&query.empty()&&launcherUi.gridFilter==launcher::Filter::all&&launcherUi.gridOrder==launcher::Order::name;
    const bool needRecent=launcherUi.gridOrder==launcher::Order::recent||(root&&launcherUi.gridFilter==launcher::Filter::recent);
    const bool needFrequent=launcherUi.gridOrder==launcher::Order::frequent;
    const bool needUsage=needRecent||needFrequent||(sectioned&&!launcherScreen()&&(cfg.launcherRecent||cfg.launcherFrequent));
    if(needUsage&&!launcherUi.usesRead&&!safe){
        launcherUi.uses=loadLauncherUsage(dataPath(),&launcherUi.usesFile);
        launcherUi.usesRead=launcherUi.usesFile!=LauncherUsageFile::unread; // Else it is tried again.
    }
    const auto recents=needRecent?recentTargets():std::vector<std::wstring>{};
    const auto frequents=needFrequent?frequentTargets(launcherUi.uses,1):std::vector<std::wstring>{};
    const auto recentRank=[&](const AppItem& item){
        return rank(recents,[&](const auto& target){return sameTarget(item,target);});
    };
    const auto frequentRank=[&](const AppItem& item){
        return rank(frequents,[&](const auto& target){return sameTarget(item,target);});
    };
    const auto favoriteRank=[&](const AppItem& item){
        return rank(cfg.launcherFavorites,[&](const auto& saved){return sameTarget(item,saved);});
    };
    launcherUi.gridMatches.clear();launcherUi.gridSections.clear();
    {
        std::lock_guard lock(index.mutex);
        indexReady=index.ready;
        for(const auto& item:index.menu){
            const bool inFolder=equal(item.group,folder);
            const bool inSubfolder=!query.empty()&&(root||
                (item.group.size()>=prefix.size()&&equal(item.group.substr(0,prefix.size()),prefix)));
            if(!(global||inFolder||inSubfolder)||!matchesSearch(item.name,query))continue;
            if(root){
                if(launcherUi.gridFilter==launcher::Filter::folders&&item.kind!=AppKind::folder)continue;
                if(launcherUi.gridFilter==launcher::Filter::recent&&(item.kind!=AppKind::application||recentRank(item)==INT_MAX))continue;
                if(launcherUi.gridFilter==launcher::Filter::favorites&&(item.kind!=AppKind::application||favoriteRank(item)==INT_MAX))continue;
            }
            launcherUi.gridMatches.push_back(item);
        }
        // A folder on the whole screen shows up to nine of its apps, three in a row.
        if(query.empty()||launcherUi.gridFolderIcons.empty())launcherUi.gridFolderIcons=folderIconTargets(index.menu,launcherScreen()?9:4);
        if(sectioned&&!launcherUi.gridMatches.empty()){
            if(launcherScreen())orderScreenPages();
            else buildGridSections(index.menu);
        }
    }
    // The catalog is already ordered by the user's Windows collation. Equal ranks preserve that order.
    if(launcherUi.gridOrder!=launcher::Order::name){
        std::stable_sort(launcherUi.gridMatches.begin(),launcherUi.gridMatches.end(),[&](const auto& a,const auto& b){
            return launcherUi.gridOrder==launcher::Order::recent?recentRank(a)<recentRank(b):
                launcherUi.gridOrder==launcher::Order::frequent?frequentRank(a)<frequentRank(b):favoriteRank(a)<favoriteRank(b);
        });
    }
}

int App::gridRecentColumns() const {
    return std::clamp(gridViewportWidth()/std::max(1,lp(205)),1,3);
}

std::vector<std::wstring> App::recentTargets() const {
    // The apps opened since the start, from here or from the search window, then those of earlier runs.
    std::vector<std::wstring> targets;
    for(const auto& app:recentApps)targets.push_back(app.target);
    for(auto& target:latestTargets(launcherUi.uses))
        if(std::none_of(targets.begin(),targets.end(),[&](const auto& known){return equal(known,target);}))
            targets.push_back(std::move(target));
    return targets;
}

// Splits the list of the root, which gridMatches holds in name order, into its sections.
void App::buildGridSections(const std::vector<AppItem>& catalog) {
    auto all=std::move(launcherUi.gridMatches);
    launcherUi.gridMatches.clear();
    const auto folded=[&](int kind){return (cfg.launcherCollapsed>>kind&1)!=0;};
    // One row of the grid, a few lines of the list, for the sections that would otherwise grow without end.
    const auto row=cfg.launcherList?size_t{4}:static_cast<size_t>(launcher::measure(
        gridViewportWidth(),1,lp(launcher::tileWidths[cfg.launcherDensity]),1,0,false).columns);
    std::vector<std::wstring> placed; // Shown by a section further up.
    const auto add=[&](int kind,const std::vector<std::wstring>& targets,size_t most){
        std::vector<AppItem> found;
        for(const auto& target:targets){
            if(found.size()>=most)break;
            if(std::any_of(placed.begin(),placed.end(),[&](const auto& shown){return equal(shown,target);}))continue;
            const auto item=std::find_if(catalog.begin(),catalog.end(),[&](const AppItem& entry){
                return entry.kind==AppKind::application&&sameTarget(entry,target);
            });
            if(item==catalog.end())continue;
            found.push_back(*item);
            placed.push_back(target);
        }
        if(found.empty())return;
        launcherUi.gridSections.push_back({launcherUi.gridMatches.size(),folded(kind)?0:found.size(),kind,{}});
        if(!folded(kind))launcherUi.gridMatches.insert(launcherUi.gridMatches.end(),found.begin(),found.end());
    };
    if(cfg.launcherPinned)add(launcher::sectionPinned,cfg.launcherFavorites,SIZE_MAX);
    if(cfg.launcherRecent)add(launcher::sectionRecent,recentTargets(),cfg.launcherList?4:2*gridRecentColumns());
    if(cfg.launcherFrequent)add(launcher::sectionFrequent,frequentTargets(launcherUi.uses,frequentUses),row);
    if(!cfg.launcherAll)return;
    if(folded(launcher::sectionAll)){
        launcherUi.gridSections.push_back({launcherUi.gridMatches.size(),0,launcher::sectionAll,{}});
        return;
    }
    // Names of one group need not be neighbours in the order of Windows.
    std::stable_sort(all.begin(),all.end(),[](const AppItem& a,const AppItem& b){
        return launcher::initialGroup(a.name)<launcher::initialGroup(b.name);
    });
    // Letter headings suit the list. In the grid most letters would leave a row with a single tile, so the
    // tiles follow one another in the same order.
    if(!cfg.launcherList){
        launcherUi.gridSections.push_back({launcherUi.gridMatches.size(),all.size(),launcher::sectionAll,{}});
        launcherUi.gridMatches.insert(launcherUi.gridMatches.end(),all.begin(),all.end());
        return;
    }
    int kind=launcher::sectionAll; // The heading stands above the first letter.
    for(size_t first=0;first<all.size();){
        const int group=launcher::initialGroup(all[first].name);
        size_t end=first+1;
        while(end<all.size()&&launcher::initialGroup(all[end].name)==group)++end;
        launcherUi.gridSections.push_back({launcherUi.gridMatches.size(),end-first,kind,launcher::initialTitle(group)});
        launcherUi.gridMatches.insert(launcherUi.gridMatches.end(),all.begin()+first,all.begin()+end);
        kind=-1;first=end;
    }
}

int App::gridHeadingHeight(const GridSection& section) const {
    // A heading below another section keeps a little away from it.
    const bool below=!launcherUi.gridSections.empty()&&&section!=launcherUi.gridSections.data();
    return (section.kind>=0?lp(headingHeight+(below?headingGap:0)):0)+(section.letter.empty()?0:lp(letterHeight));
}

// Where the button of a section's heading stands in the list: below the gap, above its letter.
int App::gridHeadingTop(size_t at) const {
    const auto& section=launcherUi.gridSections[at];
    return launcherUi.gridLayout.sectionTop(at)+gridHeadingHeight(section)-lp(headingHeight)
        -(section.letter.empty()?0:lp(letterHeight));
}

void App::placeGridHeadings() {
    for(int kind=0;kind<launcher::sectionKinds;++kind){
        const auto button=launcherUi.gridHeadings[kind];
        if(!button)continue;
        const auto section=std::find_if(launcherUi.gridSections.begin(),launcherUi.gridSections.end(),
            [kind](const GridSection& entry){return entry.kind==kind;});
        const bool shown=(GetWindowLongPtrW(button,GWL_STYLE)&WS_VISIBLE)!=0;
        if(section==launcherUi.gridSections.end()){
            if(shown)ShowWindow(button,SW_HIDE);
            continue;
        }
        // The name says that a section is folded, also to a screen reader.
        const auto name=std::wstring(sectionNames[kind])+((cfg.launcherCollapsed>>kind&1)?L"（折りたたみ中）":L"");
        if(windowText(button)!=name){SetWindowTextW(button,name.c_str());InvalidateRect(button,nullptr,FALSE);}
        const int top=gridHeadingTop(static_cast<size_t>(section-launcherUi.gridSections.begin()))-launcherUi.gridOffset;
        const RECT bounds{0,top,launcherUi.gridLayout.width,top+lp(headingHeight)};
        RECT placed{};
        if(shown&&GetWindowRect(button,&placed)){
            MapWindowPoints(nullptr,launcherUi.gridViewport,reinterpret_cast<POINT*>(&placed),2);
            if(EqualRect(&placed,&bounds))continue;
        }
        SetWindowPos(button,nullptr,bounds.left,bounds.top,width(bounds),height(bounds),
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
    }
}

// The letters of the list of all apps are painted by the viewport, so that they move with its picture.
void App::drawGridLetters(HDC dc,const RECT& dirty) {
    for(size_t i=0;i<launcherUi.gridSections.size()&&i<launcherUi.gridLayout.sections.size();++i){
        const auto& section=launcherUi.gridSections[i];
        if(section.letter.empty())continue;
        const int top=launcherUi.gridLayout.sectionTop(i)-launcherUi.gridOffset+gridHeadingHeight(section)-lp(letterHeight);
        const RECT line{lp(13),top,launcherUi.gridLayout.width-lp(8),top+lp(letterHeight)};
        if(line.bottom<=dirty.top||line.top>=dirty.bottom)continue;
        surfaceText(dc,section.letter,line,launcherFont(smallFont),palette().quiet);
    }
}

void App::drawGridHeading(const DRAWITEMSTRUCT& item) {
    if(!RectVisible(item.hDC,&item.rcItem))return;
    const auto kind=static_cast<int>(item.CtlID)-gridSectionId;
    if(kind<0||kind>=launcher::sectionKinds)return;
    bufferedPaint(item.hDC,item.rcItem,[&](HDC dc){
        const auto colors=palette();
        const auto bounds=item.rcItem;
        const double level=launcherLevel(item.hwndItem,
            GetPropW(item.hwndItem,buttonHover)?launcher::hoverLevel:launcher::restLevel);
        const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
        ui::fill(dc,bounds,launcherBackground());
        RECT face=bounds;InflateRect(&face,-lp(3),-lp(3));
        if(level>0||focus)ui::card(dc,face,lp(8),level>0?launcherFace(launcherBackground(),level):CLR_INVALID,
            focus?colors.focus:CLR_INVALID);
        SIZE text{};
        const auto old=SelectObject(dc,launcherFont(bold));
        const std::wstring_view name=sectionNames[kind];
        GetTextExtentPoint32W(dc,name.data(),static_cast<int>(name.size()),&text);
        SelectObject(dc,old);
        const int left=lp(13),right=std::min(static_cast<int>(bounds.right)-lp(32),left+static_cast<int>(text.cx)+lp(2));
        ui::label(dc,std::wstring(name),{left,bounds.top,right,bounds.bottom},launcherFont(bold),colors.text,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        const int size=lp(12);
        ui::icon(dc,(cfg.launcherCollapsed>>kind&1)?Glyph::chevron:Glyph::chevronDown,
            symbolAt(right+lp(6),(height(bounds)-size)/2+bounds.top,size),colors.quiet);
    });
}

void App::revealGridHeading(int kind) {
    const auto section=std::find_if(launcherUi.gridSections.begin(),launcherUi.gridSections.end(),
        [kind](const GridSection& entry){return entry.kind==kind;});
    if(section==launcherUi.gridSections.end())return;
    const int top=gridHeadingTop(static_cast<size_t>(section-launcherUi.gridSections.begin()));
    if(top<launcherUi.gridOffset)scrollGrid(top,false);
    else if(top+lp(headingHeight)>launcherUi.gridOffset+launcherUi.gridLayout.height)scrollGrid(top+lp(headingHeight)-launcherUi.gridLayout.height,false);
}

void App::toggleGridSection(int kind) {
    if(toolClosing||kind<0||kind>=launcher::sectionKinds)return;
    cfg.launcherCollapsed^=1<<kind;
    settingsChanged();
    stopGridScroll();
    beginGridFade();
    filterGrid();
}

void App::forgetLauncherUses() {
    launcherUi.uses.clear();
    recentApps.clear();
    // A file that cannot be removed now must not bring back what was cleared: the next record goes over it.
    launcherUi.usesRead=true;
    launcherUi.usesFile=LauncherUsageFile::read;
    if(safe||dataPath().empty())return;
    std::error_code error;
    auto kept=dataPath()/launcherUsageFile;
    fs::remove(kept,error);
    kept+=L".bak"; // Of a damaged one, which may still name apps.
    std::error_code backup;
    fs::remove(kept,backup);
    if(!error)error=backup;
    if(error)log(L"Could not remove the record of opened apps.");
}
}
