#include "app/tool/settings_page_builder.h"
#include "luardex_version.h"
// The rows that the pages of the settings are made of, and the pages themselves, without that of the plugins
// (settings_plugin_pages.cpp).

namespace dx {
namespace {
constexpr int weatherStatusId=15000,weatherObservationId=15001,weatherObservationLabelId=15002,weatherHintId=15003;
}

HWND App::SettingsPageBuilder::label(std::wstring_view text,SettingsText style,int id) {
    const auto value=app.uiText(text);
    const auto control=app.child(body,L"STATIC",value.c_str(),id,0,0,1,1,
        (style==SettingsText::value?SS_RIGHT:SS_LEFT)|SS_NOPREFIX);
    if(control){
        SetPropW(control,settingText,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(style)+1));
        SetWindowSubclass(control,settingLabelSkin,0,reinterpret_cast<DWORD_PTR>(&app));
    }
    return control;
}

HWND App::SettingsPageBuilder::action(std::wstring_view text,int id) {
    const auto value=app.uiText(text);
    return app.button(body,value.c_str(),setting+id,0,0,1);
}

// height: the least height in DIPs, 0 for the usual one.
void App::SettingsPageBuilder::add(Kind columns,std::vector<HWND> controls,bool grouped,int height) {
    rows.push_back({std::move(controls),height,columns,grouped});
}

void App::SettingsPageBuilder::group(const wchar_t* name) {
    add(Kind::title,{label(name,SettingsText::heading)},false);
}
// Ends the card, so that the next row of the same group starts its own.
void App::SettingsPageBuilder::card() {
    if(!rows.empty()&&rows.back().grouped)add(Kind::gap,{},false);
}
void App::SettingsPageBuilder::footnote(std::wstring_view value,int id) {
    add(Kind::footnote,{label(value,SettingsText::note,id)},false);
}
void App::SettingsPageBuilder::text(std::wstring_view value,std::wstring_view under,int id,int height,
    SettingsText style) {
    std::vector<HWND> controls{label(value,style,id)};
    if(!under.empty())controls.push_back(label(under,SettingsText::note));
    add(Kind::text,std::move(controls),true,height);
}
void App::SettingsPageBuilder::value(const wchar_t* name,std::wstring_view what,int id,int captionId) {
    const auto caption=label(name,SettingsText::body,captionId);
    add(Kind::value,{caption,label(what,SettingsText::value,id)});
}

HWND App::SettingsPageBuilder::commandButton(std::wstring_view caption,int id) {
    auto control=action(caption,id);
    SetPropW(control,L"DesktopExtension.SettingCommand",reinterpret_cast<HANDLE>(1));
    return control;
}
void App::SettingsPageBuilder::command(const wchar_t* name,const wchar_t* caption,int id) {
    const auto text=label(name);
    add(Kind::command,{text,commandButton(caption,id)});
}
HWND App::SettingsPageBuilder::primaryButton(std::wstring_view caption,int id,bool ready) {
    const auto control=commandButton(caption,id);
    SetPropW(control,settingPrimary,reinterpret_cast<HANDLE>(1));
    if(!ready)EnableWindow(control,FALSE);
    return control;
}

void App::SettingsPageBuilder::choice(const wchar_t* name,std::wstring_view caption,int id) {
    const auto text=label(name);
    auto control=action(caption,id);
    SetPropW(control,settingChoice,reinterpret_cast<HANDLE>(1));
    add(Kind::choice,{text,control});
}

void App::SettingsPageBuilder::toggle(const wchar_t* name,int id,bool active,std::wstring_view under,int underId) {
    const auto text=label(name);
    const auto caption=app.uiText(name)+app.uiText(active?L" オン":L" オフ");
    auto control=action(caption,id);
    SetPropW(control,L"DesktopExtension.SettingToggle",reinterpret_cast<HANDLE>(1));
    if(active)SetPropW(control,L"DesktopExtension.SettingOn",reinterpret_cast<HANDLE>(1));
    std::vector<HWND> controls{text,control};
    if(!under.empty())controls.push_back(label(under,SettingsText::note,underId));
    add(Kind::toggle,std::move(controls));
}

HWND App::SettingsPageBuilder::edit(const std::wstring& value,int id) {
    // The kept box stays as it is: only its place in the reading order is made again.
    if(kept&&GetDlgCtrlID(kept)==setting+id){
        SetWindowPos(kept,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        return kept;
    }
    return app.child(body,L"EDIT",value.c_str(),setting+id,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
}

void App::SettingsPageBuilder::segments(const wchar_t* name,std::initializer_list<HWND> controls) {
    const auto caption=label(name);
    std::vector<HWND> added{caption};
    const auto row=controls.size()?*controls.begin():nullptr;
    // The arguments are made before the name. It is read first all the same.
    if(row){
        const auto before=GetWindow(row,GW_HWNDPREV);
        SetWindowPos(caption,before?before:HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    int place=0;
    for(const auto control:controls){
        ++place;
        SetPropW(control,segmentRow,row);
        SetPropW(control,segmentPlace,reinterpret_cast<HANDLE>(static_cast<INT_PTR>((controls.size()<<8)|place)));
        if(GetPropW(control,L"DesktopExtension.SettingSelected"))
            SetPropW(row,segmentChosen,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(place)));
    }
    added.insert(added.end(),controls);
    add(Kind::segmented,std::move(added));
}

HWND App::SettingsPageBuilder::selected(const wchar_t* name,int id,bool active) {
    auto control=action(name,id);
    if(active)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
    return control;
}

void App::SettingsPageBuilder::sliderRow(const wchar_t* name,int id,int low,int high,int value,const wchar_t* unit) {
    const auto text=label(name);
    auto control=app.child(body,TRACKBAR_CLASSW,name,setting+id,0,0,1,1,WS_TABSTOP|TBS_NOTICKS);
    SetWindowSubclass(control,sliderSkin,0,reinterpret_cast<DWORD_PTR>(&app));
    nameControl(control,app.uiText(name));
    SendMessageW(control,TBM_SETRANGE,TRUE,MAKELPARAM(low,high));
    SendMessageW(control,TBM_SETPOS,TRUE,value);
    add(Kind::slider,{text,control,label(std::to_wstring(value)+unit,SettingsText::value,setting+id+10)});
}

void App::SettingsPageBuilder::launcherSettings() {
    // The rows that only the window uses are left out while the launcher covers the screen.
    const bool window=app.cfg.launcherStyle==launcher::styleWindow;
    group(L"表示");
    choice(L"表示形式",launcher::styleNames[app.cfg.launcherStyle],launcherStyleSetting);
    if(window){
        toggle(L"リスト表示",launcherListSetting,app.cfg.launcherList);
        choice(L"格子の間隔",launcher::densityNames[app.cfg.launcherDensity],launcherDensitySetting);
    }
    choice(L"開いたときの並び順",launcher::orderNames[app.cfg.launcherOrder],launcherOrderSetting);
    if(window)choice(L"表示位置",launcher::positionNames[app.cfg.launcherPosition],launcherPositionSetting);
    group(L"大きさ");
    sliderRow(L"アイコンサイズ",launcherIconSetting,28,54,app.cfg.launcherIcon,L" DIP");
    if(window){
        sliderRow(L"ウィンドウの幅",launcherWidthSetting,460,1300,app.cfg.launcherWidth,L" DIP");
        sliderRow(L"ウィンドウの高さ",launcherHeightSetting,365,900,app.cfg.launcherHeight,L" DIP");
    }else footnote(L"全画面では、ここで選んだ大きさの 1.8 倍でアイコンを並べます。");
    group(L"アプリ一覧の区分");
    toggle(L"お気に入り",launcherPinnedSetting,app.cfg.launcherPinned);
    if(window){
        toggle(L"よく使うアプリ",launcherFrequentSetting,app.cfg.launcherFrequent);
        toggle(L"最近使ったアプリ",launcherRecentSetting,app.cfg.launcherRecent);
    }
    toggle(L"すべてのアプリ",launcherAllSetting,app.cfg.launcherAll);
    if(!window)footnote(L"全画面では、お気に入りを先頭に、続けてすべてのアプリをページに並べます。");
    else if(app.cfg.launcherOrder)footnote(L"開いたときの並び順が「名前順」のときだけ、区分に分けて表示します。");
    group(L"動き");
    toggle(window?L"開閉アニメーション":L"開閉とページ送りのアニメーション",launcherMotionSetting,app.cfg.launcherMotion);
    if(window)toggle(L"滑らかなスクロール",launcherSmoothSetting,app.cfg.launcherSmooth);
    sliderRow(L"アニメーション速度",launcherSpeedSetting,60,160,app.cfg.launcherSpeed,L"%");
    group(L"お気に入り");
    command(L"保存したアプリ",L"一覧を開く",launcherFavoritesSetting);
    group(L"履歴");
    command(L"アプリを開いた記録",L"消去",launcherForgetSetting);
}

void App::SettingsPageBuilder::general() {
    if(app.firstRunSetup){
        group(L"Luardex へようこそ");
        command(L"初期設定が残っています",L"続ける",setupOpenSetting);
        footnote(L"トップバー、Dock、ランチャーはもう使えます。標準タスクバーは表示したままです。");
    }
    if(app.settingsSave.unread.newer){
        group(L"変更を保存していません");
        footnote(L"設定ファイルは新しい版の Luardex で作られています。この版では使わず、そのまま残しています。ここでの変更は、終了すると失われます。"
            L"新しい版に戻すと、元の設定を使えます。この版の設定に替えるには、下の「インポート」か「初期化する」を選びます。元のファイルは別の名前で残ります。");
    }
    group(L"言語");
    choice(L"画面の言語",app.cfg.englishInterface?L"English":L"日本語",languageChoiceSetting);
    group(L"起動");
    startup();
    if(!app.safe&&!app.firstRunSetup)command(L"初期設定",L"開く",setupOpenSetting);
    group(L"ランチャー");
    command(L"アプリ・ファイル・設定",L"アプリ検索",1);
    command(L"インストール済みアプリ",L"アプリ一覧",2);
    group(L"レイアウト");
    choice(L"基本のプロファイル",layoutNames[app.cfg.layoutMode],layoutFirstSetting);
    toggle(L"シーンを自動で切り替える",autoSceneSetting,app.cfg.autoScene,
        L"プレゼンテーション、前面のアプリ、電源に合わせます。オフのときは基本のプロファイルに固定します。");
    footnote(L"作業は Dock を自動で隠します。ゲームはバー、Dock、ウィジェットを隠し、動画と新着表示を止めます。"
        L"シンプルは時計と操作ボタンを表示します。Ctrl + Alt + Shift + L で設定を開けます。");
    footnote(L"プレゼンはウィジェットを隠し、動画と新着表示を止めます。省電力は動画を止め、プラグインのウィジェットの更新を減らします。");
    command(L"プロファイルを共有",L"書き出す",layoutExportSetting);
    command(L"共有されたプロファイル",L"読み込む",layoutImportSetting);
    ownScenes();
    group(L"アプリ別のレイアウト");
    footnote(L"前面のアプリに合わせて自動で切り替えます。例: game.exe。空欄のルールは使いません。");
    for(size_t i=0;i<app.cfg.layoutApps.size();++i){
        const auto id=layoutRuleFirst+static_cast<int>(i);
        const auto box=edit(app.cfg.layoutApps[i],id);
        if(box)SendMessageW(box,EM_SETLIMITTEXT,259,0);
        const auto name=app.uiText(layoutNames[i+1]);
        const auto caption=app.cfg.englishInterface?L"Set "+name:name+L"に登録";
        add(Kind::field,{box,action(caption,layoutRuleApply+static_cast<int>(i))});
    }
    group(L"設定ファイル");
    command(L"現在の設定を保存",L"エクスポート",3);
    command(L"保存済みの設定を読み込む",L"インポート",4);
    group(L"終了と初期化");
    command(L"Luardex",L"終了",30);
    command(L"機能と外観",L"初期化する",5);
}

void App::SettingsPageBuilder::appearance() {
    group(L"マテリアル");
    add(Kind::cards,{selected(L"ガラス",6,app.cfg.glass),selected(L"ソフト半透明",7,!app.cfg.glass)},false);
    group(L"テーマ");
    segments(L"カラーモード",{selected(L"ライト",8,!app.cfg.systemTheme&&app.cfg.light),
        selected(L"ダーク",9,!app.cfg.systemTheme&&!app.cfg.light),selected(L"システム",57,app.cfg.systemTheme)});
    choice(L"アクセント",accentChoices[app.cfg.tint],appearanceAccentChoice);
    toggle(L"壁紙からアクセントを取得",58,app.cfg.wallAccent);
    toggle(L"アルバムアートの色共鳴",ambientMediaSetting,app.cfg.ambientMedia,
        L"再生中は、アクセントをアルバムアートの色に合わせます。ハイコントラストでは使いません。");
    group(L"文字と大きさ");
    const std::wstring_view face=app.cfg.face.empty()?std::wstring_view(fontChoices.front()):app.cfg.face;
    choice(L"表示フォント",face,appearanceFontChoice);
    choice(L"インターフェイス倍率",std::to_wstring(app.cfg.uiScale)+L"%",appearanceScaleChoice);
    group(L"形状と素材");
    sliderRow(L"角丸",60,16,32,app.cfg.corner,L" DIP");
    sliderRow(L"モジュールの余白",61,6,16,app.cfg.spacing,L" DIP");
    sliderRow(L"素材の不透明度",62,75,100,app.cfg.surfaceOpacity,L"%");
    group(L"アニメーション");
    toggle(L"動きを抑制",10,app.cfg.reduceMotion);
    toggle(L"リモート接続でも動かす",remoteMotionSetting,app.cfg.remoteMotion,
        L"リモート デスクトップでは、Windows が動きを止めます。接続が遅いと、動きが途切れることがあります。");
    group(L"テーマパック");
    std::vector<HWND> pack{label(L"この外観をファイルで共有"),action(L"書き出し",themeExportSetting),
        action(L"読み込み",themeImportSetting)};
    // Only while there is something to take back, so the row says by itself whether a pack is in use.
    if(app.themeUndo)pack.push_back(action(L"元に戻す",themeUndoSetting));
    add(Kind::named,std::move(pack));
    footnote(L"色、フォント、形、トップバーの並びを .luardex-theme ファイルにします。壁紙、ピン留め、地域などの個人の設定は入りません。"
        L"読み込む前に、変更する内容を確認できます。");
    group(L"デスクを共有");
    std::vector<HWND> desk{label(L"外観とウィジェットの配置"),action(L"書き出し",deskExportSetting),action(L"読み込み",deskImportSetting)};
    if(app.deskUndo)desk.push_back(action(L"元に戻す",deskUndoSetting));
    add(Kind::named,std::move(desk));
    footnote(L"上の外観に、表示しているウィジェットの種類と場所を加えて .luardex-desk ファイルにします。メモの内容などのウィジェットの設定、"
        L"壁紙、ピン留めは入りません。読み込んでも、プラグインの導入や有効化はしません。");
}

void App::SettingsPageBuilder::bar() {
    group(L"ディスプレイ");
    const auto displays=app.shellDisplays();
    const auto chosen=std::find_if(displays.begin(),displays.end(),[&](const auto& item){return item.first==app.cfg.shellDisplay;});
    choice(L"トップバーと Dock の位置",chosen==displays.end()?L"メインに表示中":chosen->second,shellDisplaySetting);
    footnote(L"選んだディスプレイが外れている間はメインに表示し、つなぎ直すと元の位置に戻します。");
    toggle(L"ディスプレイ構成ごとに配置を戻す",autoTopologySetting,app.cfg.autoTopologyRestore,
        L"同じディスプレイをつなぐと、トップバー、Dock、ウィジェットを前の位置に戻します。アプリのウィンドウは動かしません。");
    group(L"表示する項目");
    toggle(L"Windows の追加時計を表示",63,app.cfg.showAdditionalClocks);
    toggle(L"常駐アプリを表示",64,app.cfg.showTrayApps);
    group(L"配置");
    toggle(L"画面上端の作業領域を確保",11,app.cfg.reserveTop);
    group(L"モジュール順");
    app.toolList=app.child(body,L"LISTBOX",L"モジュール順",setting+92,0,0,1,1,
        WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
    for(auto id:app.cfg.modules)SendMessageW(app.toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(modules[id-1]));
    app.themeSettingsList(app.toolList);
    add(Kind::single,{app.toolList},true,180); // layoutPaneRows() makes it as tall as the page has room for.
    add(Kind::buttons,{action(L"上へ",12),action(L"下へ",13),action(L"非表示",14),action(L"追加",15)});
}

void App::SettingsPageBuilder::dock() {
    group(L"表示");
    segments(L"表示方法",{selected(L"重なりで自動非表示",16,!app.cfg.dockAlways),selected(L"常時表示",17,app.cfg.dockAlways)});
    toggle(L"下端のバーを表示",dockIndicatorSetting,app.cfg.dockIndicator);
    footnote(L"アイコンの右クリックメニューからピン留めを変更できます。");
    group(L"作業領域");
    toggle(L"Dock の表示中は作業領域を確保",65,app.cfg.dockWorkArea);
    footnote(L"最大化したウィンドウが Dock を避けます。標準タスクバーを隠している間は「自動的に隠す」に切り替えて下端の余白をなくし、終了時に戻します。");
}

void App::SettingsPageBuilder::wallpaper() {
    group(L"壁紙ライブラリ");
    add(Kind::buttons,{action(L"壁紙を追加",18),action(L"動画を終了",19)});
    app.galleryGrid();
    if(app.galleryButtons.empty())text(L"壁紙を追加すると、ここにサムネイルが表示されます。",{},0,96,SettingsText::note);
    else add(Kind::gallery,app.galleryButtons);
    add(Kind::buttons,{action(L"前のページ",53),action(L"次のページ",54),action(L"お気に入り",55),action(L"適用",56)});
    group(L"動画再生");
    toggle(L"動画の省電力モード",20,app.cfg.saver);
    footnote(L"既定では通常作業中と最大化中も再生し、全画面ゲームで停止します。");
    group(L"全画面ゲーム");
    const auto stopping=label(L"全画面で停止する実行ファイル名");
    app.gameEdit=edit(app.cfg.game,94);
    add(Kind::stacked,{stopping,app.gameEdit});
    const auto keeping=label(L"全画面でも再生を続ける実行ファイル名");
    app.ruleEdit=edit(app.cfg.keepPlaying,95);
    add(Kind::stacked,{keeping,app.ruleEdit});
    command(L"ゲームの判定",L"ルールを保存",21);
}

void App::SettingsPageBuilder::widgets() {
    group(L"表示する情報");
    toggle(L"日付・時計",32,app.cfg.shows(BuiltInWidget::clock));
    toggle(L"天気",34,app.cfg.shows(BuiltInWidget::weather));
    toggle(L"システム情報",33,app.cfg.shows(BuiltInWidget::stats));
    toggle(L"メディア",35,app.cfg.shows(BuiltInWidget::media));
    footnote(L"それぞれ別のウィジェットです。同じ位置を選んだものは、上からこの順に並びます。");
    if(!app.arrangingOff()){
        card();
        command(L"画面上の位置",L"配置を編集",pluginWidgetArrange);
        footnote(L"ウィジェットを追加し、ドラッグや矢印キーで好きな場所に置きます。下の「位置」を選ぶと、四隅に戻ります。");
    }
    card();
    toggle(L"キーで手前に出す",widgetKeySetting,app.cfg.widgetKey,
        app.cfg.widgetKey&&!app.widgetUi.keyHeld&&!app.safe?L"ほかのアプリが Ctrl + Alt + W を使っているため、いまはキーで出せません。":
        L"Ctrl + Alt + W で、ほかのウィンドウの手前に出します。もう一度押すか Esc で戻ります。");
    if(app.cfg.widgets.size()>builtInWidgetCount)
        footnote(L"同じウィジェットを複数置いているときは、下の設定はそれぞれ最初の 1 つに使います。ほかは「配置を編集」で変えます。");
    widgetLook(L"日付・時計",0,app.cfg.widget(BuiltInWidget::clock));
    widgetLook(L"天気",1,app.cfg.widget(BuiltInWidget::weather));
    widgetLook(L"システム情報",2,app.cfg.widget(BuiltInWidget::stats));
    widgetLook(L"メディア",3,app.cfg.widget(BuiltInWidget::media));
    group(L"プラグインのウィジェット");
    const auto opacity=label(L"不透明度 "+std::to_wstring(app.cfg.widgetOpacity)+L"%");
    add(Kind::named,{opacity,action(L"下げる",40),action(L"上げる",41)});
}
void App::SettingsPageBuilder::widgetLook(const wchar_t* name,int widget,const WidgetPlacement& look) {
    const int first=widgetLookFirst+widget*widgetLookStride;
    const auto corner=[&](const wchar_t* text,int at){return selected(text,first+widgetLookCorner+at,look.automatic&&look.corner==at);};
    group(name);
    if(widget==static_cast<int>(BuiltInWidget::media)){
        const auto design=[&](const wchar_t* text,int at,bool on){return selected(text,at,on);};
        segments(L"デザイン",{design(L"カード",38,!look.mediaCover),design(L"カバー",39,look.mediaCover)});
    }
    const auto style=[&](const wchar_t* text,int at){return selected(text,first+widgetLookStyle+at,static_cast<int>(look.look())==at);};
    segments(L"スタイル",{style(L"ダーク",0),style(L"ライト",1),style(L"アクセント",2)});
    const auto size=[&](const wchar_t* text,int at){return selected(text,first+widgetLookSize+at,static_cast<int>(look.sized())==at);};
    segments(L"大きさ",{size(L"標準",0),size(L"小",1),size(L"中",2),size(L"大",3)});
    segments(L"位置",{corner(L"左下",0),corner(L"右下",1),corner(L"左上",2),corner(L"右上",3)});
    const auto opacity=label(L"不透明度 "+std::to_wstring(look.opacity)+L"%");
    add(Kind::named,{opacity,action(L"下げる",first+widgetLookFainter),action(L"上げる",first+widgetLookStronger)});
    if(widget==static_cast<int>(BuiltInWidget::media)){
        toggle(L"大サイズで左揃え",36,look.mediaLeftAlign);
        toggle(L"アルバム名を表示",37,look.mediaShowAlbum);
    }
}

void App::SettingsPageBuilder::media() {
    group(L"トップバーとウィジェット");
    toggle(L"メディア情報を表示",22,app.cfg.showMedia);
    toggle(L"ウィジェットに表示",35,app.cfg.shows(BuiltInWidget::media));
    footnote(L"Windows のシステムメディア制御に対応するアプリの再生情報を表示します。");
}

void App::SettingsPageBuilder::notifications() {
    group(L"通知センター");
    toggle(L"Windows の通知と連携",23,app.cfg.notificationAccess);
    toggle(L"トップバーに通知を表示",31,app.cfg.showNotifications);
    command(L"標準の通知・バナー",L"Windows 設定",24);
    group(L"新着表示");
    toggle(L"本文を隠す",noticeTextSetting,app.cfg.hideNoticeText);
    for(size_t i=0;i<app.cfg.quietNotices.size();++i)
        command(quietName(app.cfg.quietNotices[i]).c_str(),L"表示に戻す",quietNoticeFirst+static_cast<int>(i));
    footnote(L"通知センターでカードを右クリックすると、そのアプリの新着を表示しないようにできます。一覧と未読の数には残ります。"
        L"この欄の設定は Luardex の新着表示だけに効き、Windows のバナーは変わりません。");
    group(L"離席中のまとめ");
    toggle(L"戻ったときに表示",welcomeSetting,app.cfg.welcomeBack);
    footnote(L"1 分以上のロックを解除したときに、届いた通知の数と、終わった作業、返事を待つ作業を 1 枚で示します。通知の本文は出さず、内容は保存しません。");
    group(L"履歴");
    toggle(L"永続履歴を保存",46,app.cfg.persistNotices);
    footnote(L"保存した通知履歴は、この Windows ユーザーで復号できる形式で暗号化します。");
}

void App::SettingsPageBuilder::weather() {
    group(L"予報地点");
    app.cityEdit=edit(app.cfg.city,96);
    add(Kind::field,{app.cityEdit,action(L"保存して更新",42)});
    value(L"現在の天気",L"",weatherStatusId);
    value(L"観測時刻",L"",weatherObservationId,weatherObservationLabelId);
    footnote(L"",weatherHintId);
    group(L"表示と出典");
    toggle(L"トップバーに表示",43,app.cfg.weatherBar);
    toggle(L"ウィジェットに表示",34,app.cfg.shows(BuiltInWidget::weather));
    add(Kind::buttons,{action(L"Open-Meteo",44),action(L"データライセンス",45)});
}

void App::SettingsPageBuilder::monitor() {
    group(L"システム情報");
    toggle(L"CPU と RAM をトップバーに表示",25,app.cfg.showMetrics);
    footnote(L"CPU とメモリの使用率は Windows から取得します。");
}

void App::SettingsPageBuilder::shortcuts() {
    group(L"キーボード操作");
    value(L"アプリ検索",L"Ctrl + Alt + Space");
    text(L"アプリ一覧",L"矢印で移動、Enter で開く、Ctrl + F で検索、Esc で戻る・閉じる");
    if(app.cfg.widgetKey)value(L"ウィジェットを手前に出す",L"Ctrl + Alt + W");
    value(L"タスクバー復旧",L"Ctrl + Alt + Shift + F12");
    value(L"タスクバーを隠す",L"Ctrl + Alt + Shift + F11");
}

void App::SettingsPageBuilder::performance() {
    group(L"動画壁紙");
    toggle(L"動画の省電力モード",20,app.cfg.saver);
    footnote(L"停止中はフレーム転送を止めます。省電力モードでは最大化中も停止します。");
    group(L"プラグインのウィジェット");
    toggle(L"隠れたウィジェットは更新を止める",widgetPauseSetting,app.cfg.widgetPause);
    toggle(L"節約機能中は更新を減らす",widgetSaverSetting,app.cfg.widgetSaver);
    footnote(L"最大化か全画面のウィンドウに隠れている間は更新しません。透ける窓の後ろで止まってしまう場合はオフにします。"
        L"Windows のバッテリー節約機能や省エネ機能がオンの間は、描き直しを 5 秒に 1 回までにできます。操作した直後は待ちません。");
}

void App::SettingsPageBuilder::recovery() {
    group(L"標準タスクバー");
    const auto now=label(L"今すぐ切り替え");
    add(Kind::named,{now,action(L"一時表示",26),action(L"隠す",27)});
    toggle(L"起動時に標準タスクバーを隠す",28,app.cfg.hideTaskbar);
    app.restoreNote=app.trayRestore.status();
    if(app.restoreNote!=TaskbarRestore::Status::none){
        text(app.trayRestore.waitingForSpace?L"タスクバー表示済み。作業領域の復旧を確認できません。":
            L"タスクバーの表示を確認できません。",
            app.trayRestore.remaining?L"復旧を再試行しています。":L"「一時表示」で復旧を再試行してください。");
    }
    value(L"緊急復旧",L"Ctrl + Alt + Shift + F12");
    group(L"診断");
    command(L"ログと設定の保存先",L"フォルダーを開く",29);
}

void App::SettingsPageBuilder::debug() {
    group(L"確認用ウィンドウ");
    command(L"アニメーション確認",L"開く",debugAnimationSetting);
    command(L"UI コンポーネント",L"開く",debugComponentsSetting);
    command(L"プラグインの画面部品",L"開く",debugViewsSetting);
    command(L"見た目エディタ",L"開く",debugAppearanceSetting);
    footnote(L"設定とは別のウィンドウで開きます。");
    group(L"デバッグメニュー");
    command(L"トップバーのボタンとこのページ",L"非表示にする",debugHideSetting);
    footnote(L"開発プロファイルでだけ表示されます。設定ウィンドウでもう一度コナミコマンドを入力しても非表示に戻せます。");
}

void App::SettingsPageBuilder::about() {
    group(L"バージョン");
    value(L"Luardex",L"v" LUARDEX_VERSION_WIDE);
    value(L"対応する Windows",L"Windows 11 x64");
    updates();
}

// What LuardexUpdater last saw, and the commands that start it.
void App::SettingsPageBuilder::updates() {
    using update::State;
    const auto report=app.currentUpdateStatus();
    const bool installed=app.updatesInstalled(),running=app.updateUi.updater||updaterRunning();
    app.updateUi.pageState=report.state;
    app.updateUi.pageRunning=running;
    if(running&&!app.updateUi.updater&&!SetTimer(app.bar,updateTimer,300,nullptr))log(L"Updater progress unavailable");
    group(L"更新");
    if(!installed){
        command(L"配布ページ",L"開く",updatePageSetting);
        footnote(L"この版は自動で更新できません。インストーラーで入れた版で使えます。");
        return;
    }
    const auto preferences=update::loadPreferences(dataPath());
    value(L"最新の版",report.latest.empty()?std::wstring(L"未確認"):L"v"+report.latest);
    value(L"最終確認",checkedTime(report.checkedAt));
    text(app.updateProgressText(report),{},setting+updateProgressLabel,56,SettingsText::note);
    const auto installedVersion=update::parseVersion(LUARDEX_VERSION_WIDE);
    const auto latest=update::parseVersion(report.latest);
    const bool newer=installedVersion&&latest&&update::compareVersions(*latest,*installedVersion)>0;
    if(running){
        if(report.state==State::downloading||report.state==State::checking)
            command(L"実行中の処理",L"キャンセル",updateCancelSetting);
    }else{
        command(L"更新の確認",report.state==State::failed?L"再試行":L"確認する",updateCheckSetting);
        if(newer&&report.installable){
            if(report.state==State::ready)command(L"Luardex を終了して適用",L"適用する",updateApplySetting);
            else command(L"新しい版の取得",L"ダウンロード",updateDownloadSetting);
        }
    }
    command(L"配布ページ",L"開く",updatePageSetting);
    if(!report.notes.empty()){
        group(L"リリースノート");
        releaseNotes(report.notes);
    }
    group(L"更新の設定");
    choice(L"更新チャンネル",updateChannelName(static_cast<int>(preferences.channel)),updateChannelChoice);
    toggle(L"起動時に更新を確認",updateStartupSetting,preferences.checkAtStartup);
    toggle(L"見つけた版を自動でダウンロード",updateAutoSetting,preferences.autoDownload);
    toggle(L"新しい版を通知",updateNotifySetting,preferences.notify);
    // Going back is rare and undoes an update, so it comes last.
    const auto previous=running?std::wstring{}:app.installedPreviousVersion();
    if(!previous.empty()){
        group(L"以前の版");
        command((L"v"+previous+L" に戻す").c_str(),L"戻す",updateRollbackSetting);
    }
}

std::wstring App::SettingsPageBuilder::checkedTime(long long seconds) {
    if(seconds<=0)return L"未確認";
    const unsigned long long ticks=(static_cast<unsigned long long>(seconds)+11644473600ull)*10000000ull;
    const FILETIME time{static_cast<DWORD>(ticks),static_cast<DWORD>(ticks>>32)};
    SYSTEMTIME utc{},local{};
    if(!FileTimeToSystemTime(&time,&utc)||!SystemTimeToTzSpecificLocalTime(nullptr,&utc,&local))return L"不明";
    wchar_t text[40]{};
    swprintf_s(text,L"%04u/%02u/%02u %02u:%02u",local.wYear,local.wMonth,local.wDay,local.wHour,local.wMinute);
    return text;
}

// Plain text, the first few lines: the whole of it is on the release page.
void App::SettingsPageBuilder::releaseNotes(const std::wstring& notes) {
    std::wstring shown;
    int lines=0;
    size_t at=0;
    while(at<notes.size()&&lines<8){
        const auto end=notes.find(L'\n',at);
        auto line=notes.substr(at,end==std::wstring::npos?std::wstring::npos:end-at);
        at=end==std::wstring::npos?notes.size():end+1;
        // The marks of Markdown headings, lists and code say nothing here.
        line.erase(std::remove(line.begin(),line.end(),L'`'),line.end());
        while(!line.empty()&&(line.back()==L'\r'||line.back()==L' '))line.pop_back();
        while(!line.empty()&&(line.front()==L'#'||line.front()==L' '))line.erase(0,1);
        if(line.starts_with(L"- ")||line.starts_with(L"* "))line.replace(0,2,L"・");
        if(line.empty())continue;
        if(line.size()>90)line=line.substr(0,89)+L"…";
        if(!shown.empty())shown+=L'\n';
        shown+=line;
        lines+=line.size()>45?2:1;
    }
    if(at<notes.size())shown+=L"\n…";
    text(shown);
}

void App::updateWeatherSettings() {
    // Only replace the text controls. The city edit keeps its focus, caret and IME state.
    const bool unknown=weatherUi.forecast.current.empty()&&!weatherUi.forecast.busy&&weatherUi.forecast.notFound;
    const auto set=[&](int id,const std::wstring& text){
        const auto label=GetDlgItem(settingsBody.window,id);
        const auto shown=uiText(text);
        if(label&&windowText(label)!=shown){
            SetWindowTextW(label,shown.c_str());
            InvalidateRect(label,nullptr,FALSE);
        }
    };
    set(weatherStatusId,weatherUi.forecast.current.empty()?
        std::wstring(weatherUi.forecast.busy?L"取得中":unknown?L"見つかりません":L"未取得"):
        weatherUi.forecast.place+L"  "+weatherUi.forecast.current);
    set(weatherObservationLabelId,weatherUi.forecast.stale&&!weatherUi.forecast.updated.empty()?L"前回の取得":L"観測時刻");
    set(weatherObservationId,weatherUi.forecast.updated.empty()?L"—":weatherUi.forecast.updated);
    set(weatherHintId,unknown?weatherNotFoundHint(cfg.city):
        L"市区町村を入力すると、Open-Meteo で検索します。町は「横浜 青森県」のように都道府県を添えて選べます。");
    layoutSettings();
}
} // namespace dx
