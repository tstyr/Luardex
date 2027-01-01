#include "app/tool/settings_page_builder.h"
#include "app/tool/plugin_list_cache.h"
#include "plugins/plugin_gallery_source.h"
#include "plugins/plugin_reason.h"
#include "plugins/plugin_state_text.h"
// The page of the plugins in the settings: what is installed, the store, and a repository that the user names.

namespace dx {
namespace {
int storeTileOf(std::wstring_view category) {
    const auto known=pluginStoreCategories();
    const auto at=std::find(known.begin(),known.end(),category);
    return at==known.end()?0:static_cast<int>(at-known.begin());
}
}

void App::SettingsPageBuilder::pluginSettings(const PluginManifest& manifest) {
    const auto current=loadPluginValues(dataPath(),manifest);
    if(current.recovered)text(L"設定の一部を既定値またはバックアップから復旧しました。",{},0,0,SettingsText::note);
    settingsFields(*manifest.settings,current.values);
}

// The editor of a plugin's settings or of one placed widget's.
void App::SettingsPageBuilder::settingsFields(const PluginSettings& definition,const std::vector<PluginValue>& values) {
    app.pluginPage.editDefinition=definition;
    int fieldIndex=0;
    for(const auto& field:definition.fields){
        const auto& value=values[static_cast<size_t>(fieldIndex)];
        const int id=pluginValue+fieldIndex++;
        const std::wstring title=field.label+(field.type==PluginField::Type::integer?app.uiText(L"（整数）"):
            field.type==PluginField::Type::number?app.uiText(L"（数値）"):std::wstring{});
        const auto caption=label(title);
        HWND input{};
        const auto* on=std::get_if<bool>(&value);
        const bool listed=on||field.type==PluginField::Type::choice;
        if(listed){
            // The plugin's own choices as they are, without uiText(): saving reads them back from the button.
            const auto shown=on?app.uiText(switchChoices[*on]):pluginChoiceShown(field,std::get<std::wstring>(value));
            input=app.button(body,shown.c_str(),setting+id,0,0,1);
            SetPropW(input,settingChoice,reinterpret_cast<HANDLE>(1));
        }else if(const auto valueText=std::get_if<std::wstring>(&value)){
            input=edit(*valueText,id);
            SendMessageW(input,EM_SETLIMITTEXT,field.maxLength,0);
        }else{
            wchar_t numberText[64]{};
            swprintf_s(numberText,L"%.17g",std::get<double>(value));
            input=edit(numberText,id);
            SendMessageW(input,EM_SETLIMITTEXT,48,0);
        }
        add(listed?Kind::choice:Kind::command,{caption,input});
    }
    add(Kind::buttons,{action(L"保存",pluginSave),action(L"戻る",pluginCloseEditor)});
}

void App::SettingsPageBuilder::pluginWidget(const std::wstring& plugin,const PluginWidget& widget) {
    if(app.pluginPage.widgetRows.size()>=static_cast<size_t>(pluginWidgetRowLimit))return;
    const int row=static_cast<int>(app.pluginPage.widgetRows.size());
    app.pluginPage.widgetRows.emplace_back(plugin,widget.id);
    const auto placed=std::find_if(app.cfg.pluginWidgets.begin(),app.cfg.pluginWidgets.end(),
        [&](const PluginWidgetPlacement& each){return each.plugin==plugin&&each.widget==widget.id;});
    const bool on=placed!=app.cfg.pluginWidgets.end();
    const bool english=app.cfg.englishInterface;
    toggle((english?L"Place on the desktop: "+widget.name:widget.name+L"をデスクトップに置く").c_str(),pluginWidgetPlace+row,on);
    if(!on)return;
    toggle((english?L"Show: "+widget.name:widget.name+L"を表示").c_str(),pluginWidgetShow+row,placed->visible);
    if(!widget.settings)return;
    if(app.pluginPage.editId!=plugin||app.pluginPage.editWidget!=widget.id){
        command(widget.name.c_str(),L"ウィジェットの設定",pluginWidgetEdit+row);
        return;
    }
    winrt::Windows::Data::Json::JsonObject stored;
    if(!winrt::Windows::Data::Json::JsonObject::TryParse(placed->settings,stored))stored={};
    settingsFields(*widget.settings,pluginValuesFrom(*widget.settings,stored));
}

// What a plugin is given, with a switch for each, and the picture it brings of itself.
void App::SettingsPageBuilder::pluginDetail(const std::wstring& id,const PluginManifest& manifest) {
    const auto stopped=pluginStoppedPermissions(app.cfg.pluginStops,id);
    for(const auto& permission:manifest.permissions){
        const auto told=describePluginPermission(permission,app.cfg.englishInterface);
        const bool given=std::find(stopped.begin(),stopped.end(),permission)==stopped.end();
        toggle(told.name.c_str(),pluginPermission+static_cast<int>(app.pluginPage.permissionRows.size()),given,told.detail);
        app.pluginPage.permissionRows.push_back(permission);
    }
    if(!manifest.permissions.empty())
        text(L"オフにすると、本体はその情報を渡しません。プログラムの動作は制限せず、ファイルの読み書きや通信はできます。",
            {},0,0,SettingsText::note);
    if(manifest.preview.empty())return;
    std::wstring problem; // LuardexPluginTool tells it to the author.
    app.pluginPage.sample=parsePluginPreview(manifest.preview,problem);
    if(!app.pluginPage.sample){
        text(L"見本を表示できません",L"プラグインが用意した見本に誤りがあります。動作には関係しません。");
        return;
    }
    text(L"見本",L"プラグインが用意した例です。実際の値ではなく、押しても何も起きません。");
    app.pluginPage.sampleWindow=app.child(body,L"STATIC",L"見本",setting+pluginSampleView,0,0,1,1,0);
    if(app.pluginPage.sampleWindow)SetWindowSubclass(app.pluginPage.sampleWindow,App::pluginSampleSkin,0,
        reinterpret_cast<DWORD_PTR>(&app));
    add(Kind::text,{app.pluginPage.sampleWindow});
}

// While a listed plugin is fetched; nothing otherwise. Its own ids: what notePackageWork says later is not
// written here.
void App::SettingsPageBuilder::fetchProgress() {
    const auto [doing,hint]=pluginGalleryProgress(app.pluginPage.gallery.fetch,app.packageNote(),app.fetchFromStore);
    if(doing.empty())return;
    const auto first=label(doing,SettingsText::body,setting+galleryProgress);
    add(Kind::text,{first,label(hint,SettingsText::note,setting+galleryProgressHint)});
}

// The list of published plugins. What it says and in what order comes from plugins/plugin_gallery.
void App::SettingsPageBuilder::pluginGallery() {
    auto& view=app.pluginPage.gallery;
    const bool loading=view.fetch.loading();
    const auto notice=pluginGalleryNotice(view.list,loading);
    card();
    fetchProgress();
    // Both lines can be written again in place (showGalleryNotice). Without anything to say the list is asked
    // for again from the end of the page.
    if(!notice.title.empty()){
        std::vector<HWND> lines{label(notice.title,SettingsText::body,setting+galleryStatus)};
        if(!notice.next.empty())lines.push_back(label(notice.next,SettingsText::note,setting+galleryStatusHint));
        add(Kind::text,std::move(lines));
    }
    if(notice.folder)command(L"ログと設定の保存先",L"フォルダーを開く",29);
    const auto* published=view.list&&view.list->index?&*view.list->index:nullptr;
    if(!loading&&notice.reload)command(L"プラグインの一覧",L"再読み込み",galleryReload);
    if(view.list&&(view.list->unavailable||view.list->failure==RegistryFailure::notPrepared))
        command(L"パッケージから追加",L"導入済みを開く",galleryToInstalled);
    if(!published||published->plugins.empty())return;
    card();
    const auto field=filterEdit=edit(view.query,galleryQueryField);
    SendMessageW(field,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(app.uiText(L"名前、作者、タグの一部").c_str()));
    if(field)SetWindowSubclass(field,settingsCueSkin,0,reinterpret_cast<DWORD_PTR>(&app));
    nameControl(field,L"公開プラグインを検索");
    add(Kind::search,{field,action(L"検索",galleryQueryApply)});
    std::vector<HWND> pills{pill(L"すべて",galleryPill,view.category.empty())};
    for(const auto category:pluginStoreCategories())
        pills.push_back(pill(categoryLabel(category),galleryPill+static_cast<int>(pills.size()),category==view.category));
    add(Kind::pills,std::move(pills));
    auto shown=pluginGalleryPage(*published,view.query,view.category,view.page,
        app.installedPlugins(*shownPluginList()));
    for(auto& each:shown.rows)each=pluginStoreRow(std::move(each));
    view.page=shown.page;
    const auto tier=pluginGalleryTier();
    const bool free=!view.fetch.busy()&&!view.fetch.getting()&&app.pluginPage.packageChanging.empty(); // Nothing can be got while something is.
    bool newerApp=false; // One of the rows needs a newer Luardex.
    if(!shown.total){
        card();
        text(L"一致するプラグインはありません。",L"検索の語を短くするか、分類を変えてください。");
        command(L"検索と分類",L"条件を消す",galleryClear);
    }
    for(const auto& each:shown.rows)newerApp|=each.action==PluginGalleryAction::appUpdate;
    // The first page, when nothing narrows it, starts with one of them large. It is not listed again.
    const size_t large=!shown.page&&view.query.empty()&&view.category.empty()&&shown.rows.size()>1?
        pluginStoreFeatured(shown.rows):shown.rows.size();
    if(large<shown.rows.size())storeCard(shown.rows[large],true,tier,free);
    for(size_t at=0;at<shown.rows.size();++at)if(at!=large)storeCard(shown.rows[at],false,tier,free);
    if(shown.pages>1){
        card();
        value(L"ページ",std::to_wstring(shown.page+1)+L" / "+std::to_wstring(shown.pages));
        std::vector<HWND> turn;
        if(shown.page)turn.push_back(action(L"前のページ",galleryPrevious));
        if(shown.page+1<shown.pages)turn.push_back(action(L"次のページ",galleryNext));
        add(Kind::buttons,std::move(turn));
    }
    if(newerApp){
        card();
        command(L"本体の更新",L"確認する",galleryUpdates);
    }
    if(!loading&&!notice.reload){
        card();
        command(L"プラグインの一覧",L"再読み込み",galleryReload);
    }
    for(const auto& skipped:published->skipped)
        footnote(L"読めない項目を "+std::to_wstring(skipped.count)+L" 件除いています: "+skipped.reason);
    footnote(L"この一覧: "+pluginTrustTierLabel(tier)+L"\n"+(tier==PluginTrustTier::officialSigned?L"":
        L"一覧に署名はなく、作者と安全は確認していません。SHA-256 の有無は項目ごとに示します。\n")+
        L"一覧に載っていることは、安全の保証ではありません。取得しただけでは導入も有効化もしません。");
}
// "情報" is also the name of a page, for which English has another word.
std::wstring App::SettingsPageBuilder::categoryLabel(std::wstring_view category) const {
    return app.cfg.englishInterface&&category==L"information"?L"Information":pluginCategoryLabel(category);
}
// One of several choices, of which it takes a press to see each: read out as a radio button.
HWND App::SettingsPageBuilder::pill(std::wstring_view caption,int id,bool active) {
    const auto control=action(caption,id);
    SetPropW(control,settingPill,reinterpret_cast<HANDLE>(1));
    if(active)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
    return control;
}
// A plugin of the list. The large one lies on a surface in the colour of its category; what is told when it is
// open follows in a card below it.
void App::SettingsPageBuilder::storeCard(const PluginGalleryRow& each,bool large,PluginTrustTier tier,bool free) {
    auto& view=app.pluginPage.gallery;
    const auto& plugin=*each.plugin;
    const int number=static_cast<int>(view.rows.size());
    const bool open=view.detail==plugin.id;
    const auto shown=pluginStoreCard(each,tier,view.fetch.getting()&&view.fetching==plugin.id,free);
    card();
    // In the order in which they are read.
    std::vector<HWND> controls{label(plugin.name,SettingsText::title)};
    const auto tile=label(categoryLabel(plugin.category),SettingsText::tile);
    SetPropW(tile,settingTile,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(storeTileOf(plugin.category))+1));
    controls.push_back(tile);
    controls.push_back(label(shown.caption,SettingsText::note));
    controls.push_back(label(shown.badge,SettingsText::badge));
    controls.push_back(label(each.state.empty()?plugin.summary:plugin.summary+L"\n"+each.state));
    if(!shown.label.empty())controls.push_back(primaryButton(shown.label,galleryGet+number,shown.ready));
    controls.push_back(commandButton(open?L"閉じる":L"詳細",galleryOpen+number));
    add(large?Kind::hero:Kind::store,std::move(controls),!large);
    if(app.pluginPage.packageChanging==plugin.id)
        add(Kind::text,{label(app.packageNote(),SettingsText::note,setting+pluginChangingNote)});
    view.rows.push_back(plugin.id);
    if(!open)return;
    for(const auto& [name,what]:pluginStoreDetail(each,tier))text(name,what);
    const auto places=pluginPlaces((each.version?*each.version:plugin.versions.front()).contributes);
    if(!places.empty()){
        std::vector<HWND> marks{label(L"表示先")};
        for(const auto& place:places)marks.push_back(label(place,SettingsText::badge));
        add(Kind::pills,std::move(marks));
    }
    std::vector<HWND> links;
    if(!plugin.homepage.empty())links.push_back(action(L"ホームページを開く",galleryHomepage));
    if(!plugin.repository.empty())links.push_back(action(L"GitHub で見る",gallerySource));
    if(!links.empty())add(Kind::buttons,std::move(links));
}
// A repository that the user names. Nothing is asked of GitHub before a button is pressed.
void App::SettingsPageBuilder::pluginFromGitHub() {
    auto& view=app.pluginPage.gallery;
    const bool free=!view.fetch.busy()&&!view.fetch.getting()&&!view.checkWaiting;
    const auto tier=pluginTrustTierLabel(PluginTrustTier::githubDirect);
    card();
    text(L"GitHub のリポジトリ",L"公開リポジトリのリリースにある .luardex-plugin を、内容を確認してから導入します。");
    const auto field=filterEdit=edit(view.repository,githubField);
    SendMessageW(field,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"owner/repo か https://github.com/owner/repo"));
    if(field)SetWindowSubclass(field,settingsCueSkin,0,reinterpret_cast<DWORD_PTR>(&app));
    nameControl(field,app.uiText(L"GitHub のリポジトリ"));
    add(Kind::field,{field,primaryButton(L"リリースを確認",githubCheck,free)});
    text(tier,pluginDirectWarning);
    fetchProgress();
    if(view.checkWaiting)text(L"一覧の読み込みが終わると、リリースを確認します。");
    if(!view.release)return;
    card();
    const auto& found=*view.release;
    if(!found.release){
        text(L"リリースを確認できません",pluginDirectFailure(found.failure,found.error));
        return;
    }
    const auto& release=*found.release;
    text(release.title.empty()?release.name():release.title,pluginReleaseLine(release),0,0,SettingsText::title);
    std::vector<HWND> marks{label(tier,SettingsText::badge)};
    if(release.prerelease)marks.push_back(label(L"プレリリース",SettingsText::badge));
    add(Kind::pills,std::move(marks));
    text(L"リリースの説明",release.notes.empty()?std::wstring(L"なし"):release.notes);
    if(!found.error.empty())text(L"導入できるパッケージがありません",found.error);
    int number=0;
    for(const auto& asset:release.packages){
        const auto name=label(asset.name+L"\n"+pluginAssetLine(asset));
        add(Kind::named,{name,primaryButton(L"ダウンロードして確認",githubGet+number++,free)});
    }
    if(release.unusable&&!release.packages.empty())
        text(L"名前・大きさ・SHA-256 のファイルが正しくないパッケージを "+std::to_wstring(release.unusable)+L" 件除いています。",
            {},0,0,SettingsText::note);
    command(L"GitHub のリリースのページ",L"開く",githubReleasePage);
    footnote(L"ダウンロードしただけでは導入も有効化もしません。内容を確認する画面を表示します。");
}

// The page of the store: its two views in one track, and under it the one that is chosen.
void App::SettingsPageBuilder::store() {
    auto& view=app.pluginPage.gallery;
    view.rows.clear();
    const bool direct=app.storeTab==StoreTab::direct;
    segments(L"表示",{selected(L"ストア",pluginViewGallery,!direct),selected(L"GitHubから導入",pluginViewDirect,direct)});
    // Away from this thread. Nothing is asked for a repository before a button is pressed.
    if(const auto wanted=view.wanted();wanted!=PluginGalleryFetch::List::none)app.requestGalleryList(wanted);
    if(direct)pluginFromGitHub();
    else pluginGallery();
}

void App::SettingsPageBuilder::plugins() {
    group(L"プラグイン");
    if(app.galleryOffered()){
        command(L"プラグインストア",L"ストアを開く",openPluginStoreSetting);
        footnote(L"公開プラグインの検索や GitHub リポジトリからの導入は、専用のストアウィンドウで行えます。");
    }
    text(L"プラグインは、あなたの権限で動く別のプログラムです。信頼できるものだけを有効にしてください。",{},0,0,
        SettingsText::note);
    app.pluginPage.rows.clear();
    app.pluginPage.rowListed.clear();
    app.pluginPage.permissionRows.clear();
    app.pluginPage.widgetRows.clear();
    if(app.safe){
        text(L"セーフモードではプラグインを起動しません。");
        return;
    }
    const bool english=app.cfg.englishInterface;
    const auto most=std::to_wstring(pluginMaxStandby),atOnce=std::to_wstring(pluginMaxRunning);
    text(english?L"Up to "+most+L" plugins can be turned on. At most "+atOnce+
            L" run at once; the others wait without using the CPU until they are needed.":
        most+L" 個まで有効にできます。同時に動くのは "+atOnce+
            L" 個までで、残りは必要になるまで CPU を使わずに待機します。",{},0,0,SettingsText::note);
    // Away from this thread: the sizes and the kept list. Not wanted(), which is for what the store shows.
    if(!app.pluginPage.gallery.sized&&!app.pluginPage.gallery.fetch.busy())app.requestGalleryList(PluginGalleryFetch::List::disk);
    const auto* published=app.pluginPage.gallery.list&&app.pluginPage.gallery.list->index?&*app.pluginPage.gallery.list->index:nullptr;
    const auto publishedPlugin=[&](const std::wstring& id)->const RegistryPlugin* {
        if(published)for(const auto& plugin:published->plugins)if(plugin.id==id)return &plugin;
        return nullptr;
    };
    const bool free=!app.pluginPage.gallery.fetch.busy()&&!app.pluginPage.gallery.fetch.getting();
    // Kept while the page is made again (plugin_list_cache.h), and held here while the rows point into it.
    const auto read=shownPluginList();
    const auto& found=*read;
    const auto listed=app.installedPlugins(found);
    const auto running=app.plugins?app.plugins->status():std::vector<PluginStatus>{};
    const auto installed=[&](const std::wstring& id){
        return std::any_of(found.begin(),found.end(),
            [&](const PluginManifestResult& result){return result.manifest&&result.manifest->id==id;});
    };
    const auto matches=[&](const std::wstring& name,const std::wstring& id){
        return app.pluginPage.filter.empty()||matchesSearch(name,app.pluginPage.filter)||matchesSearch(id,app.pluginPage.filter);
    };
    if(!found.empty()||!app.pluginPage.filter.empty()){
        const auto field=filterEdit=
            edit(app.pluginPage.filterDraft.value_or(app.pluginPage.filter),pluginFilterField);
        SendMessageW(field,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(app.uiText(L"名前か ID の一部").c_str()));
        if(field)SetWindowSubclass(field,settingsCueSkin,0,reinterpret_cast<DWORD_PTR>(&app));
        nameControl(field,app.uiText(L"導入済みのプラグインを絞り込む"));
        add(Kind::search,{field,action(L"絞り込む",pluginFilterApply)});
    }
    // Each plugin has a card of its own, with everything that concerns it.
    const auto row=[&](const std::wstring& name,const std::wstring& id,const PluginManifest* manifest=nullptr){
        if(app.pluginPage.rows.size()>=static_cast<size_t>(pluginListLimit))return;
        const bool on=std::find(app.cfg.plugins.begin(),app.cfg.plugins.end(),id)!=app.cfg.plugins.end();
        const PluginStatus* status=nullptr;
        for(const auto& plugin:running)if(plugin.id==id)status=&plugin;
        const auto state=describePluginRow(on,manifest!=nullptr,
            manifest?pluginUnmetRequirement(*manifest):std::wstring{},status,
            std::any_of(app.cfg.pluginWidgets.begin(),app.cfg.pluginWidgets.end(),
                [&](const PluginWidgetPlacement& placed){return placed.plugin==id;}),english);
        card();
        const int number=static_cast<int>(app.pluginPage.rows.size());
        const int editId=pluginEdit+number;
        toggle(name.c_str(),pluginToggle+number,on,state.line+L"\n"+id,setting+pluginStateText+number);
        app.pluginPage.rows.push_back(id);
        app.pluginPage.rowListed.push_back(manifest!=nullptr);
        const auto* listedPlugin=manifest?publishedPlugin(id):nullptr;
        if(manifest){
            if(app.galleryAvailable())
                text(app.pluginSizeLine(id),{},setting+pluginSizeText+number,0,SettingsText::note);
            text((english?L"Information it receives: ":L"受け取る情報: ")+pluginPermissionSummary(manifest->permissions,
                pluginStoppedPermissions(app.cfg.pluginStops,id),english),{},0,0,SettingsText::note);
        }
        if(listedPlugin)if(const auto have=listed.find(id);have!=listed.end()){
            auto update=pluginStoreRow(pluginGalleryRow(*listedPlugin,&have->second));
            if(english)update.state=pluginUpdateEnglish(update,have->second);
            if(update.action==PluginGalleryAction::update&&free&&app.pluginPage.packageChanging!=id){
                text(update.state,{},0,0,SettingsText::note);
                const auto what=label(name); // Read out as "name, 更新".
                add(Kind::named,{what,commandButton(L"更新",pluginUpdate+number)});
            }else if(update.action==PluginGalleryAction::appUpdate||update.version)
                text(update.state,{},0,0,SettingsText::note);
        }
        // The row of the button that was pressed says what is going on: the page is long.
        if(app.pluginPage.gallery.fetching==id)fetchProgress();
        // Its files are being replaced or removed.
        if(app.pluginPage.packageChanging==id)text(app.packageNote(),{},setting+pluginChangingNote);
        // What runs, and the buttons for it, are of no use where there is nothing to start.
        if(on&&app.plugins&&!state.gone){
            std::wstring figures,failures;
            for(const auto& usage:app.plugins->usage())if(usage.id==id){
                figures=describePluginUsage(usage,english);
                // Counted since the app started, like the figures; nothing of it is saved.
                failures=describePluginFailures(usage.errors+usage.timeouts,usage.lastFailure,state.limited,english);
            }
            text(figures,{},setting+pluginUsageText+number,52,SettingsText::note);
            if(!failures.empty())text(failures,{},setting+pluginFailureText+number,0,SettingsText::note);
            if(state.stopped)command(L"対象のプラグイン",L"再起動",pluginRestart+number);
            else{
                const auto target=label(L"対象のプラグイン");
                add(Kind::named,{target,commandButton(L"停止",pluginStop+number),commandButton(L"再起動",pluginRestart+number)});
            }
            // Measured only while this page is shown; the timer ends both when it is not.
            app.plugins->setMonitoring(true);
            SetTimer(app.bar,pluginUsageTimer,1000,nullptr);
        }
        if(manifest&&manifest->settings){
            if(app.pluginPage.editId==id&&app.pluginPage.editWidget.empty())pluginSettings(*manifest);
            else command(name.c_str(),L"個別設定",editId);
        }
        if(manifest&&(!manifest->permissions.empty()||!manifest->preview.empty()||listedPlugin)){
            const bool open=app.pluginPage.detailId==id;
            const bool preview=!manifest->preview.empty(),asks=!manifest->permissions.empty();
            command(preview&&asks?L"受け取る情報と見本":preview?L"見本":asks?L"受け取る情報":L"公開の一覧の説明",
                open?L"閉じる":L"詳しく",pluginDetailOpen+number);
            if(open){
                if(listedPlugin){
                    // The list's words for this id, which need not be those of what is installed.
                    text(L"公開の一覧の説明",listedPlugin->description);
                    text(L"公開の一覧の作者",listedPlugin->author);
                    text(L"公開の一覧にある、同じ ID の項目の内容です。導入したものと同じとは限りません。",{},0,0,
                        SettingsText::note);
                }
                pluginDetail(id,*manifest);
            }
        }
        if(on&&manifest)for(const auto& widget:manifest->widgets)pluginWidget(id,widget);
        // One that is on has to be turned off first: its files are in use.
        if(!on&&manifest)command(L"導入したファイル",L"削除",pluginRemove+number);
    };
    for(const auto& result:found)
        if(result.manifest&&matches(result.manifest->name,result.manifest->id))
            row(result.manifest->name+L" "+result.manifest->version,result.manifest->id,&*result.manifest);
    // Turned on but no longer there: listed so that it can be turned off.
    for(const auto& id:app.cfg.plugins)if(!installed(id)&&matches(id,id))row(id,id);
    const bool none=app.pluginPage.rows.empty();
    if(!app.arrangingOff()){
        card();
        command(L"ウィジェットの位置と大きさ",L"配置を編集",pluginWidgetArrange);
    }
    if(std::any_of(found.begin(),found.end(),[](const PluginManifestResult& result){return !result.manifest;}))card();
    for(const auto& result:found)
        if(!result.manifest)text(result.folder.filename().wstring(),describePluginReason(result.error,english));
    // Not beside one that is turned on and gone: it is listed above.
    if(found.empty()&&app.cfg.plugins.empty()){
        card();
        text(L"まだありません。パッケージから追加するか、1 つのプラグインを 1 つのフォルダーにして置いてください。");
    }
    else if(none&&!app.pluginPage.filter.empty()){card();text(L"一致するプラグインはありません。");}
    if(app.galleryOffered()&&!found.empty()&&!published)
        footnote(L"公開の一覧の同じ ID に新しい版があると分かったときは、「更新」を表示します。");
    group(L"追加と削除");
    const auto note=label(app.packageNote(),SettingsText::body,setting+pluginAddNote);
    add(Kind::command,{note,commandButton(L"追加",pluginAdd)});
    footnote(L"削除と入れ替えは、そのプラグインを無効にしてから行います。");
    group(L"置き場所");
    command(L"プラグインのフォルダー",L"フォルダーを開く",pluginOpenFolder);
    command(L"一覧の更新",L"再読み込み",pluginReload);
    command(L"停止したプラグイン",L"再試行",pluginRetry);
}
} // namespace dx
