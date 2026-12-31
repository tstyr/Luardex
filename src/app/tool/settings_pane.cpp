#include "app/app.h"
#include "app/redraw_hold.h"
#include "plugins/plugin_gallery_source.h"
#include "plugins/plugin_reason.h"
#include "plugins/plugin_state_text.h"
#include "app/tool/plugin_list_cache.h"
#include "app/tool/settings_choices.h"
#include "app/tool/settings_paint.h"
#include "luardex_version.h"

namespace dx {
namespace {
namespace frame=ui::settingsFrame;
constexpr int settingsScrollRail = 14;
constexpr int settingsFieldPadding = 10;
constexpr int settingsSearchPadding = 34;
constexpr wchar_t settingsSearchCue[] = L"設定を検索";
constexpr UINT_PTR choiceRevealTimer=1;
constexpr int choiceRevealMs=ui::segmentSlideMs;
constexpr int choiceRowHeight=30;
constexpr int choicePadding=5;
// The list of pages starts and ends this far inside the panel, clear of its corners.
constexpr int settingsNavInset=3;
// How a piece of text on a page is set: in a row, as an explanation, as the name of a group, or as
// what a name stands at. In the store also as the name of what can be got, as a mark, and as its tile.
enum class SettingsText {body,note,heading,value,title,badge,tile};
constexpr wchar_t settingText[] = L"DesktopExtension.SettingText";
constexpr wchar_t settingTile[] = L"DesktopExtension.SettingTile"; // On a tile: its place in storeTiles, from 1.
constexpr wchar_t settingPrimary[] = L"DesktopExtension.SettingPrimary"; // On a button: what the card is there for.
// The colour (of settingsTints) and the sign of each category, in the order of pluginStoreCategories().
struct StoreTile { int tint; Glyph sign; };
constexpr std::array<StoreTile,8> storeTiles{{{2,Glyph::list},{10,Glyph::monitor},{6,Glyph::music},{4,Glyph::search},
    {5,Glyph::info},{1,Glyph::settings},{15,Glyph::brightness},{11,Glyph::gamepad}}};
int storeTileOf(std::wstring_view category) {
    const auto known=pluginStoreCategories();
    const auto at=std::find(known.begin(),known.end(),category);
    return at==known.end()?0:static_cast<int>(at-known.begin());
}
// Text on a filled surface, whatever accent the user chose.
COLORREF inkOn(COLORREF face) {
    constexpr COLORREF white=RGB(255,255,255),black=RGB(0,0,0);
    return ui::contrast(white,face)>=4.5||ui::contrast(white,face)>=ui::contrast(black,face)?white:black;
}
constexpr int weatherStatusId=15000,weatherObservationId=15001,weatherObservationLabelId=15002,weatherHintId=15003;

bool isClass(HWND control,const wchar_t* name) {
    wchar_t cls[32]{};
    return GetClassNameW(control,cls,32)&&!lstrcmpiW(cls,name);
}
SettingsText textStyle(HWND control) {
    const auto stored=reinterpret_cast<INT_PTR>(GetPropW(control,settingText));
    return stored?static_cast<SettingsText>(stored-1):SettingsText::body;
}

LRESULT CALLBACK moduleOrderList(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND){eraseBelowRows(hwnd,reinterpret_cast<HDC>(w));return 1;}
    if(msg==WM_MOUSEWHEEL){
        // With every row in sight the wheel is for the page behind the list.
        RECT client{};GetClientRect(hwnd,&client);
        if(SendMessageW(hwnd,LB_GETCOUNT,0,0)*SendMessageW(hwnd,LB_GETITEMHEIGHT,0,0)<=client.bottom)
            return SendMessageW(GetParent(hwnd),msg,w,l);
        // Use one row per detent. Keep partial deltas without basing travel on input timing.
        const int delta=static_cast<int>(static_cast<INT_PTR>(context))+GET_WHEEL_DELTA_WPARAM(w);
        if(SetWindowSubclass(hwnd,moduleOrderList,key,static_cast<DWORD_PTR>(static_cast<INT_PTR>(delta%WHEEL_DELTA)))){
            const int steps=delta/WHEEL_DELTA;
            SCROLLINFO scroll{sizeof(scroll),SIF_RANGE|SIF_PAGE|SIF_POS};
            if(steps&&GetScrollInfo(hwnd,SB_VERT,&scroll)){
                const int last=std::max(scroll.nMin,scroll.nMax-std::max(0,static_cast<int>(scroll.nPage)-1));
                SendMessageW(hwnd,LB_SETTOPINDEX,std::clamp(scroll.nPos-steps,scroll.nMin,last),0);
            }
            return 0;
        }
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,moduleOrderList,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

static_assert(frame::fieldHeight==ui::controlHeight&&frame::navRow>=ui::hitTarget,
    "the settings window uses the shared sizes");
}

// The rows of a page, in the pane of the settings or in that of the store.
struct App::SettingsPageBuilder {
    App& app;
    SettingsPane& pane;
    std::vector<SettingsRow>& rows;
    HWND& filterEdit; // Where the box that searches or filters the plugins is kept.
    HWND kept{};      // The box of the store, when its page is made again around it.
    const HWND body=pane.window;
    using Kind=SettingsColumns;

    HWND label(std::wstring_view text,SettingsText style=SettingsText::body,int id=0) {
        const auto value=app.uiText(text);
        const auto control=app.child(body,L"STATIC",value.c_str(),id,0,0,1,1,
            (style==SettingsText::value?SS_RIGHT:SS_LEFT)|SS_NOPREFIX);
        if(control){
            SetPropW(control,settingText,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(style)+1));
            SetWindowSubclass(control,settingLabelSkin,0,reinterpret_cast<DWORD_PTR>(&app));
        }
        return control;
    }

    HWND action(std::wstring_view text,int id) {
        const auto value=app.uiText(text);
        return app.button(body,value.c_str(),setting+id,0,0,1);
    }

    // height: the least height in DIPs, 0 for the usual one.
    void add(Kind columns,std::vector<HWND> controls,bool grouped=true,int height=0) {
        rows.push_back({std::move(controls),height,columns,grouped});
    }

    void group(const wchar_t* name) {
        add(Kind::title,{label(name,SettingsText::heading)},false);
    }
    // Ends the card, so that the next row of the same group starts its own.
    void card() {
        if(!rows.empty()&&rows.back().grouped)add(Kind::gap,{},false);
    }
    void footnote(std::wstring_view value,int id=0) {
        add(Kind::footnote,{label(value,SettingsText::note,id)},false);
    }
    void text(std::wstring_view value,std::wstring_view under={},int id=0,int height=0,
        SettingsText style=SettingsText::body) {
        std::vector<HWND> controls{label(value,style,id)};
        if(!under.empty())controls.push_back(label(under,SettingsText::note));
        add(Kind::text,std::move(controls),true,height);
    }
    void value(const wchar_t* name,std::wstring_view what,int id=0,int captionId=0) {
        const auto caption=label(name,SettingsText::body,captionId);
        add(Kind::value,{caption,label(what,SettingsText::value,id)});
    }

    HWND commandButton(std::wstring_view caption,int id) {
        auto control=action(caption,id);
        SetPropW(control,L"DesktopExtension.SettingCommand",reinterpret_cast<HANDLE>(1));
        return control;
    }
    void command(const wchar_t* name,const wchar_t* caption,int id) {
        const auto text=label(name);
        add(Kind::command,{text,commandButton(caption,id)});
    }
    HWND primaryButton(std::wstring_view caption,int id,bool ready) {
        const auto control=commandButton(caption,id);
        SetPropW(control,settingPrimary,reinterpret_cast<HANDLE>(1));
        if(!ready)EnableWindow(control,FALSE);
        return control;
    }

    void choice(const wchar_t* name,std::wstring_view caption,int id) {
        const auto text=label(name);
        auto control=action(caption,id);
        SetPropW(control,settingChoice,reinterpret_cast<HANDLE>(1));
        add(Kind::choice,{text,control});
    }

    void toggle(const wchar_t* name,int id,bool active,std::wstring_view under={},int underId=0) {
        const auto text=label(name);
        const auto caption=app.uiText(name)+app.uiText(active?L" オン":L" オフ");
        auto control=action(caption,id);
        SetPropW(control,L"DesktopExtension.SettingToggle",reinterpret_cast<HANDLE>(1));
        if(active)SetPropW(control,L"DesktopExtension.SettingOn",reinterpret_cast<HANDLE>(1));
        std::vector<HWND> controls{text,control};
        if(!under.empty())controls.push_back(label(under,SettingsText::note,underId));
        add(Kind::toggle,std::move(controls));
    }

    HWND edit(const std::wstring& value,int id) {
        // The kept box stays as it is: only its place in the reading order is made again.
        if(kept&&GetDlgCtrlID(kept)==setting+id){
            SetWindowPos(kept,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            return kept;
        }
        return app.child(body,L"EDIT",value.c_str(),setting+id,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    }

    void segments(const wchar_t* name,std::initializer_list<HWND> controls) {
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

    HWND selected(const wchar_t* name,int id,bool active) {
        auto control=action(name,id);
        if(active)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        return control;
    }

    void sliderRow(const wchar_t* name,int id,int low,int high,int value,const wchar_t* unit) {
        const auto text=label(name);
        auto control=app.child(body,TRACKBAR_CLASSW,name,setting+id,0,0,1,1,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(control,sliderSkin,0,reinterpret_cast<DWORD_PTR>(&app));
        nameControl(control,name);
        SendMessageW(control,TBM_SETRANGE,TRUE,MAKELPARAM(low,high));
        SendMessageW(control,TBM_SETPOS,TRUE,value);
        add(Kind::slider,{text,control,label(std::to_wstring(value)+unit,SettingsText::value,setting+id+10)});
    }

    void launcherSettings() {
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

    void general() {
        if(app.firstRunSetup){
            group(L"Luardex へようこそ");
            footnote(L"トップバー、Dock、ランチャーを試せます。標準タスクバーは表示しています。"
                L"Ctrl + Alt + Shift + F12 で、隠した標準タスクバーをいつでも戻せます。");
            command(L"標準タスクバーを残して使う",L"はじめる",firstRunKeepTaskbarSetting);
            if(!app.noTaskbar)
                command(L"標準タスクバーを隠して使う",L"隠してはじめる",firstRunHideTaskbarSetting);
        }
        if(app.settingsSave.unread.newer){
            group(L"変更を保存していません");
            footnote(L"設定ファイルは新しい版の Luardex で作られています。この版では使わず、そのまま残しています。ここでの変更は、終了すると失われます。"
                L"新しい版に戻すと、元の設定を使えます。この版の設定に替えるには、下の「インポート」か「初期化する」を選びます。元のファイルは別の名前で残ります。");
        }
        group(L"言語");
        choice(L"画面の言語",app.cfg.englishInterface?L"English":L"日本語",languageChoiceSetting);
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

    void appearance() {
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
    }

    void bar() {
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

    void dock() {
        group(L"表示");
        segments(L"表示方法",{selected(L"重なりで自動非表示",16,!app.cfg.dockAlways),selected(L"常時表示",17,app.cfg.dockAlways)});
        toggle(L"下端のバーを表示",dockIndicatorSetting,app.cfg.dockIndicator);
        footnote(L"アイコンの右クリックメニューからピン留めを変更できます。");
        group(L"作業領域");
        toggle(L"Dock の表示中は作業領域を確保",65,app.cfg.dockWorkArea);
        footnote(L"最大化したウィンドウが Dock を避けます。標準タスクバーを隠している間は「自動的に隠す」に切り替えて下端の余白をなくし、終了時に戻します。");
    }

    void wallpaper() {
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

    void widgets() {
        group(L"表示する情報");
        toggle(L"日付・時計",32,app.cfg.shows(BuiltInWidget::clock));
        toggle(L"天気",34,app.cfg.shows(BuiltInWidget::weather));
        toggle(L"システム情報",33,app.cfg.shows(BuiltInWidget::stats));
        footnote(L"それぞれ別のウィジェットです。同じ位置を選んだものは、上からこの順に並びます。");
        if(!app.arrangingOff()){
            card();
            command(L"画面上の位置",L"配置を編集",pluginWidgetArrange);
            footnote(L"ウィジェットを追加し、ドラッグや矢印キーで好きな場所に置きます。下の「位置」を選ぶと、四隅に戻ります。");
        }
        if(app.cfg.widgets.size()>builtInWidgetCount)
            footnote(L"同じウィジェットを複数置いているときは、下の設定はそれぞれ最初の 1 つに使います。ほかは「配置を編集」で変えます。");
        widgetLook(L"日付・時計",0,app.cfg.widget(BuiltInWidget::clock));
        widgetLook(L"天気",1,app.cfg.widget(BuiltInWidget::weather));
        widgetLook(L"システム情報",2,app.cfg.widget(BuiltInWidget::stats));
        group(L"プラグインのウィジェット");
        const auto opacity=label(L"不透明度 "+std::to_wstring(app.cfg.widgetOpacity)+L"%");
        add(Kind::named,{opacity,action(L"下げる",40),action(L"上げる",41)});
    }
    void widgetLook(const wchar_t* name,int widget,const WidgetPlacement& look) {
        const int first=widgetLookFirst+widget*widgetLookStride;
        const auto corner=[&](const wchar_t* text,int at){return selected(text,first+widgetLookCorner+at,look.automatic&&look.corner==at);};
        group(name);
        const auto style=[&](const wchar_t* text,int at){return selected(text,first+widgetLookStyle+at,static_cast<int>(look.look())==at);};
        segments(L"スタイル",{style(L"ダーク",0),style(L"ライト",1),style(L"アクセント",2),style(L"透過",3)});
        const auto size=[&](const wchar_t* text,int at){return selected(text,first+widgetLookSize+at,static_cast<int>(look.sized())==at);};
        segments(L"大きさ",{size(L"標準",0),size(L"小",1),size(L"中",2),size(L"大",3)});
        segments(L"位置",{corner(L"左下",0),corner(L"右下",1),corner(L"左上",2),corner(L"右上",3)});
        const auto opacity=label(L"不透明度 "+std::to_wstring(look.opacity)+L"%");
        add(Kind::named,{opacity,action(L"下げる",first+widgetLookFainter),action(L"上げる",first+widgetLookStronger)});
    }

    void media() {
        group(L"トップバー");
        toggle(L"メディア情報を表示",22,app.cfg.showMedia);
        footnote(L"Windows のシステムメディア制御に対応するアプリの再生情報を表示します。");
    }

    void notifications() {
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
        group(L"履歴");
        toggle(L"永続履歴を保存",46,app.cfg.persistNotices);
        footnote(L"保存した通知履歴は、この Windows ユーザーで復号できる形式で暗号化します。");
    }

    void weather() {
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

    void monitor() {
        group(L"システム情報");
        toggle(L"CPU と RAM をトップバーに表示",25,app.cfg.showMetrics);
        footnote(L"CPU とメモリの使用率は Windows から取得します。");
    }

    void shortcuts() {
        group(L"キーボード操作");
        value(L"アプリ検索",L"Ctrl + Alt + Space");
        text(L"アプリ一覧",L"矢印で移動、Enter で開く、Ctrl + F で検索、Esc で戻る・閉じる");
        value(L"タスクバー復旧",L"Ctrl + Alt + Shift + F12");
        value(L"タスクバーを隠す",L"Ctrl + Alt + Shift + F11");
    }

    void performance() {
        group(L"動画壁紙");
        toggle(L"動画の省電力モード",20,app.cfg.saver);
        footnote(L"停止中はフレーム転送を止めます。省電力モードでは最大化中も停止します。");
        group(L"プラグインのウィジェット");
        toggle(L"隠れたウィジェットは更新を止める",widgetPauseSetting,app.cfg.widgetPause);
        toggle(L"節約機能中は更新を減らす",widgetSaverSetting,app.cfg.widgetSaver);
        footnote(L"最大化か全画面のウィンドウに隠れている間は更新しません。透ける窓の後ろで止まってしまう場合はオフにします。"
            L"Windows のバッテリー節約機能や省エネ機能がオンの間は、描き直しを 5 秒に 1 回までにできます。操作した直後は待ちません。");
    }

    void recovery() {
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

    void debug() {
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

    void about() {
        group(L"バージョン");
        value(L"Luardex",L"v" LUARDEX_VERSION_WIDE);
        value(L"対応する Windows",L"Windows 11 x64");
        updates();
    }

    // What LuardexUpdater last saw, and the commands that start it.
    void updates() {
        using update::State;
        const auto report=app.currentUpdateStatus();
        const bool installed=app.updatesInstalled(),running=app.updater||updaterRunning();
        app.updatePageState=report.state;
        app.updatePageRunning=running;
        if(running&&!app.updater&&!SetTimer(app.bar,updateTimer,300,nullptr))log(L"Updater progress unavailable");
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

    static std::wstring checkedTime(long long seconds) {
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
    void releaseNotes(const std::wstring& notes) {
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

    void pluginSettings(const PluginManifest& manifest) {
        const auto current=loadPluginValues(dataPath(),manifest);
        if(current.recovered)text(L"設定の一部を既定値またはバックアップから復旧しました。",{},0,0,SettingsText::note);
        settingsFields(*manifest.settings,current.values);
    }

    // The editor of a plugin's settings or of one placed widget's.
    void settingsFields(const PluginSettings& definition,const std::vector<PluginValue>& values) {
        app.pluginEditDefinition=definition;
        int fieldIndex=0;
        for(const auto& field:definition.fields){
            const auto& value=values[static_cast<size_t>(fieldIndex)];
            const int id=pluginValue+fieldIndex++;
            const std::wstring title=field.label+(field.type==PluginField::Type::integer?L"（整数）":
                field.type==PluginField::Type::number?L"（数値）":L"");
            const auto caption=label(title);
            HWND input{};
            const auto* on=std::get_if<bool>(&value);
            const bool listed=on||field.type==PluginField::Type::choice;
            if(listed){
                input=action(on?std::wstring_view(switchChoices[*on]):
                    std::wstring_view(pluginChoiceShown(field,std::get<std::wstring>(value))),id);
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

    void pluginWidget(const std::wstring& plugin,const PluginWidget& widget) {
        if(app.pluginWidgetRows.size()>=static_cast<size_t>(pluginWidgetRowLimit))return;
        const int row=static_cast<int>(app.pluginWidgetRows.size());
        app.pluginWidgetRows.emplace_back(plugin,widget.id);
        const auto placed=std::find_if(app.cfg.pluginWidgets.begin(),app.cfg.pluginWidgets.end(),
            [&](const PluginWidgetPlacement& each){return each.plugin==plugin&&each.widget==widget.id;});
        const bool on=placed!=app.cfg.pluginWidgets.end();
        toggle((widget.name+L"をデスクトップに置く").c_str(),pluginWidgetPlace+row,on);
        if(!on)return;
        toggle((widget.name+L"を表示").c_str(),pluginWidgetShow+row,placed->visible);
        if(!widget.settings)return;
        if(app.pluginEditId!=plugin||app.pluginEditWidget!=widget.id){
            command(widget.name.c_str(),L"ウィジェットの設定",pluginWidgetEdit+row);
            return;
        }
        winrt::Windows::Data::Json::JsonObject stored;
        if(!winrt::Windows::Data::Json::JsonObject::TryParse(placed->settings,stored))stored={};
        settingsFields(*widget.settings,pluginValuesFrom(*widget.settings,stored));
    }

    // What a plugin is given, with a switch for each, and the picture it brings of itself.
    void pluginDetail(const std::wstring& id,const PluginManifest& manifest) {
        const auto stopped=pluginStoppedPermissions(app.cfg.pluginStops,id);
        for(const auto& permission:manifest.permissions){
            const auto told=describePluginPermission(permission);
            const bool given=std::find(stopped.begin(),stopped.end(),permission)==stopped.end();
            toggle(told.name.c_str(),pluginPermission+static_cast<int>(app.pluginPermissionRows.size()),given,told.detail);
            app.pluginPermissionRows.push_back(permission);
        }
        if(!manifest.permissions.empty())
            text(L"オフにすると、本体はその情報を渡しません。プログラムの動作は制限せず、ファイルの読み書きや通信はできます。",
                {},0,0,SettingsText::note);
        if(manifest.preview.empty())return;
        std::wstring problem; // LuardexPluginTool tells it to the author.
        app.pluginSample=parsePluginPreview(manifest.preview,problem);
        if(!app.pluginSample){
            text(L"見本を表示できません",L"プラグインが用意した見本に誤りがあります。動作には関係しません。");
            return;
        }
        text(L"見本",L"プラグインが用意した例です。実際の値ではなく、押しても何も起きません。");
        app.pluginSampleWindow=app.child(body,L"STATIC",L"見本",setting+pluginSampleView,0,0,1,1,0);
        if(app.pluginSampleWindow)SetWindowSubclass(app.pluginSampleWindow,App::pluginSampleSkin,0,
            reinterpret_cast<DWORD_PTR>(&app));
        add(Kind::text,{app.pluginSampleWindow});
    }

    // While a listed plugin is fetched; nothing otherwise. Its own ids: what notePackageWork says later is not
    // written here.
    void fetchProgress() {
        const auto [doing,hint]=pluginGalleryProgress(app.gallery.fetch,app.packageNote(),app.fetchFromStore);
        if(doing.empty())return;
        const auto first=label(doing,SettingsText::body,setting+galleryProgress);
        add(Kind::text,{first,label(hint,SettingsText::note,setting+galleryProgressHint)});
    }

    // The list of published plugins. What it says and in what order comes from plugins/plugin_gallery.
    void pluginGallery() {
        auto& view=app.gallery;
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
        const bool free=!view.fetch.busy()&&!view.fetch.getting()&&app.packageChanging.empty(); // Nothing can be got while something is.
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
    std::wstring categoryLabel(std::wstring_view category) const {
        return app.cfg.englishInterface&&category==L"information"?L"Information":pluginCategoryLabel(category);
    }
    // One of several choices, of which it takes a press to see each: read out as a radio button.
    HWND pill(std::wstring_view caption,int id,bool active) {
        const auto control=action(caption,id);
        SetPropW(control,settingPill,reinterpret_cast<HANDLE>(1));
        if(active)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        return control;
    }
    // A plugin of the list. The large one lies on a surface in the colour of its category; what is told when it is
    // open follows in a card below it.
    void storeCard(const PluginGalleryRow& each,bool large,PluginTrustTier tier,bool free) {
        auto& view=app.gallery;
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
        if(app.packageChanging==plugin.id)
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
    void pluginFromGitHub() {
        auto& view=app.gallery;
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
    void store() {
        auto& view=app.gallery;
        view.rows.clear();
        const bool direct=app.storeTab==StoreTab::direct;
        segments(L"表示",{selected(L"ストア",pluginViewGallery,!direct),selected(L"GitHubから導入",pluginViewDirect,direct)});
        // Away from this thread. Nothing is asked for a repository before a button is pressed.
        if(const auto wanted=view.wanted();wanted!=PluginGalleryFetch::List::none)app.requestGalleryList(wanted);
        if(direct)pluginFromGitHub();
        else pluginGallery();
    }

    void plugins() {
        group(L"プラグイン");
        if(app.galleryOffered()){
            command(L"プラグインストア",L"ストアを開く",openPluginStoreSetting);
            footnote(L"公開プラグインの検索や GitHub リポジトリからの導入は、専用のストアウィンドウで行えます。");
        }
        text(L"プラグインは、あなたの権限で動く別のプログラムです。信頼できるものだけを有効にしてください。",{},0,0,
            SettingsText::note);
        app.pluginRows.clear();
        app.pluginRowListed.clear();
        app.pluginPermissionRows.clear();
        app.pluginWidgetRows.clear();
        if(app.safe){
            text(L"セーフモードではプラグインを起動しません。");
            return;
        }
        text(std::to_wstring(pluginMaxStandby)+L" 個まで有効にできます。同時に動くのは "+std::to_wstring(pluginMaxRunning)+
            L" 個までで、残りは必要になるまで CPU を使わずに待機します。",{},0,0,SettingsText::note);
        // Away from this thread: the sizes and the kept list. Not wanted(), which is for what the store shows.
        if(!app.gallery.sized&&!app.gallery.fetch.busy())app.requestGalleryList(PluginGalleryFetch::List::disk);
        const auto* published=app.gallery.list&&app.gallery.list->index?&*app.gallery.list->index:nullptr;
        const auto publishedPlugin=[&](const std::wstring& id)->const RegistryPlugin* {
            if(published)for(const auto& plugin:published->plugins)if(plugin.id==id)return &plugin;
            return nullptr;
        };
        const bool free=!app.gallery.fetch.busy()&&!app.gallery.fetch.getting();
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
            return app.pluginFilter.empty()||matchesSearch(name,app.pluginFilter)||matchesSearch(id,app.pluginFilter);
        };
        if(!found.empty()||!app.pluginFilter.empty()){
            const auto field=filterEdit=
                edit(app.pluginFilterDraft.value_or(app.pluginFilter),pluginFilterField);
            SendMessageW(field,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"名前か ID の一部"));
            if(field)SetWindowSubclass(field,settingsCueSkin,0,reinterpret_cast<DWORD_PTR>(&app));
            nameControl(field,L"導入済みのプラグインを絞り込む");
            add(Kind::search,{field,action(L"絞り込む",pluginFilterApply)});
        }
        // Each plugin has a card of its own, with everything that concerns it.
        const auto row=[&](const std::wstring& name,const std::wstring& id,const PluginManifest* manifest=nullptr){
            if(app.pluginRows.size()>=static_cast<size_t>(pluginListLimit))return;
            const bool on=std::find(app.cfg.plugins.begin(),app.cfg.plugins.end(),id)!=app.cfg.plugins.end();
            const PluginStatus* status=nullptr;
            for(const auto& plugin:running)if(plugin.id==id)status=&plugin;
            const auto state=describePluginRow(on,manifest!=nullptr,
                manifest?pluginUnmetRequirement(*manifest):std::wstring{},status,
                std::any_of(app.cfg.pluginWidgets.begin(),app.cfg.pluginWidgets.end(),
                    [&](const PluginWidgetPlacement& placed){return placed.plugin==id;}));
            card();
            const int number=static_cast<int>(app.pluginRows.size());
            const int editId=pluginEdit+number;
            toggle(name.c_str(),pluginToggle+number,on,state.line+L"\n"+id,setting+pluginStateText+number);
            app.pluginRows.push_back(id);
            app.pluginRowListed.push_back(manifest!=nullptr);
            const auto* listedPlugin=manifest?publishedPlugin(id):nullptr;
            if(manifest){
                if(app.galleryAvailable())
                    text(app.pluginSizeLine(id),{},setting+pluginSizeText+number,0,SettingsText::note);
                text(L"受け取る情報: "+pluginPermissionSummary(manifest->permissions,
                    pluginStoppedPermissions(app.cfg.pluginStops,id)),{},0,0,SettingsText::note);
            }
            if(listedPlugin)if(const auto have=listed.find(id);have!=listed.end()){
                const auto update=pluginStoreRow(pluginGalleryRow(*listedPlugin,&have->second));
                if(update.action==PluginGalleryAction::update&&free&&app.packageChanging!=id){
                    text(update.state,{},0,0,SettingsText::note);
                    const auto what=label(name); // Read out as "name, 更新".
                    add(Kind::named,{what,commandButton(L"更新",pluginUpdate+number)});
                }else if(update.action==PluginGalleryAction::appUpdate||update.version)
                    text(update.state,{},0,0,SettingsText::note);
            }
            // The row of the button that was pressed says what is going on: the page is long.
            if(app.gallery.fetching==id)fetchProgress();
            // Its files are being replaced or removed.
            if(app.packageChanging==id)text(app.packageNote(),{},setting+pluginChangingNote);
            // What runs, and the buttons for it, are of no use where there is nothing to start.
            if(on&&app.plugins&&!state.gone){
                std::wstring figures,failures;
                for(const auto& usage:app.plugins->usage())if(usage.id==id){
                    figures=describePluginUsage(usage);
                    // Counted since the app started, like the figures; nothing of it is saved.
                    failures=describePluginFailures(usage.errors+usage.timeouts,usage.lastFailure,state.limited);
                }
                text(figures,{},setting+pluginUsageText+number,52,SettingsText::note);
                if(!failures.empty())text(failures,{},setting+pluginFailureText+number,0,SettingsText::note);
                if(state.stopped)command(L"対象のプラグイン",L"再起動",pluginRestart+number);
                else{
                    const auto target=label(L"対象のプラグイン");
                    add(Kind::named,{target,action(L"停止",pluginStop+number),action(L"再起動",pluginRestart+number)});
                }
                // Measured only while this page is shown; the timer ends both when it is not.
                app.plugins->setMonitoring(true);
                SetTimer(app.bar,pluginUsageTimer,1000,nullptr);
            }
            if(manifest&&manifest->settings){
                if(app.pluginEditId==id&&app.pluginEditWidget.empty())pluginSettings(*manifest);
                else command(name.c_str(),L"個別設定",editId);
            }
            if(manifest&&(!manifest->permissions.empty()||!manifest->preview.empty()||listedPlugin)){
                const bool open=app.pluginDetailId==id;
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
        const bool none=app.pluginRows.empty();
        if(!app.arrangingOff()){
            card();
            command(L"ウィジェットの位置と大きさ",L"配置を編集",pluginWidgetArrange);
        }
        if(std::any_of(found.begin(),found.end(),[](const PluginManifestResult& result){return !result.manifest;}))card();
        for(const auto& result:found)
            if(!result.manifest)text(result.folder.filename().wstring(),describePluginReason(result.error));
        // Not beside one that is turned on and gone: it is listed above.
        if(found.empty()&&app.cfg.plugins.empty()){
            card();
            text(L"まだありません。パッケージから追加するか、1 つのプラグインを 1 つのフォルダーにして置いてください。");
        }
        else if(none&&!app.pluginFilter.empty()){card();text(L"一致するプラグインはありません。");}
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
};

// The search box, the list of pages and the page. Both panes are shown once everything in them has its place: until
// then a control would draw itself in the corner where it is made.
void App::buildSettings() {
    const auto makePane=[&](const wchar_t* title) {
        return CreateWindowExW(WS_EX_CONTROLPARENT,settingsPaneClass,title,
            WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
    };
    // The search field is above the list of pages, so it also comes first for the keyboard.
    find=child(tool,L"EDIT",L"",setting+90,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    toolChildren.push_back(find);
    const auto cue=uiText(settingsSearchCue);
    SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(cue.c_str())); // Also with the focus, like the launcher.
    // Zero margins keep typed text aligned with the custom-drawn cue.
    SendMessageW(find,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(0,0));
    if(find)SetWindowSubclass(find,settingsCueSkin,0,reinterpret_cast<DWORD_PTR>(this));
    nameControl(find,cue);
    settingsNav.window=makePane(uiText(L"カテゴリー").c_str());
    settingsBody.window=makePane(uiText(L"設定ページ").c_str());
    if(!settingsBody.window||!settingsNav.window)return;
    settingsLinks.clear();
    for(const auto& place:ui::settingsNavPlaces(settingsPageCount(),0,1,0))
        settingsLinks.push_back(button(settingsNav.window,uiText(pages[static_cast<size_t>(place.page)]).c_str(),nav+place.page,0,0,1));
    fillSettingsPage();
    for(const auto pane:{settingsNav.window,settingsBody.window})
        SetWindowPos(pane,nullptr,0,0,0,0,
            SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
}

// Makes the controls of the page, in place of those that are there. Nothing may be drawn meanwhile: the caller hides
// or holds the pane and paints it afterwards. kept: the search box of the plugin page, which stays as it is.
void App::fillSettingsPage(HWND kept) {
    if(page!=settingsBuiltPage)settingsBody.scroll=0;
    // Leaving the page drops an open plugin editor: the page is not refreshed while one is open.
    if(page!=pluginsPage){
        pluginEditId.clear();
        pluginDetailId.clear();
        pluginFilter.clear();
        pluginFilterDraft.reset();
        leavePluginSettings();
    }
    if(pluginEditId.empty())pluginEditWidget.clear();
    // The plugins folder is read again when the page is opened or its files may have changed; what was read is
    // dropped when another page is shown.
    if(page!=pluginsPage||page!=settingsBuiltPage||pluginPageStale)forgetPluginList();
    pluginPageStale=false;
    settingsBuiltPage=page;
    // Nothing may point to the controls once they go.
    settingsRows.clear();galleryButtons.clear();
    toolList=gameEdit=ruleEdit=cityEdit=pluginFilterEdit=nullptr;
    pluginSampleWindow=nullptr;pluginSample.reset();
    settingsBody.motion={};
    for(HWND child=GetWindow(settingsBody.window,GW_CHILD);child;){
        const HWND next=GetWindow(child,GW_HWNDNEXT);
        if(child!=kept)DestroyWindow(child);
        child=next;
    }

    SettingsPageBuilder builder{*this,settingsBody,settingsRows,pluginFilterEdit,kept};
    switch(page){
    case 0:builder.general();break;
    case 1:builder.appearance();break;
    case 2:builder.bar();break;
    case 3:builder.dock();break;
    case 4:builder.wallpaper();break;
    case 5:builder.widgets();break;
    case 6:builder.media();break;
    case 7:builder.notifications();break;
    case 8:builder.weather();break;
    case 9:builder.monitor();break;
    case 10:builder.shortcuts();break;
    case 11:builder.performance();break;
    case 12:builder.recovery();break;
    case 13:builder.about();break;
    case pluginsPage:builder.plugins();break;
    case launcherPage:builder.launcherSettings();break;
    case debugPage:builder.debug();break;
    }
    if(kept&&pluginFilterEdit!=kept)DestroyWindow(kept); // The list is gone, and its box with it.
    if(toolList&&!SetWindowSubclass(toolList,moduleOrderList,0,0))log(L"Could not set the module list handler");
    if(page==8)updateWeatherSettings();
    else layoutSettings();
}

void App::updateWeatherSettings() {
    // Only replace the text controls. The city edit keeps its focus, caret and IME state.
    const bool unknown=forecast.current.empty()&&!forecast.busy&&forecast.notFound;
    const auto set=[&](int id,const std::wstring& text){
        const auto label=GetDlgItem(settingsBody.window,id);
        const auto shown=uiText(text);
        if(label&&windowText(label)!=shown){
            SetWindowTextW(label,shown.c_str());
            InvalidateRect(label,nullptr,FALSE);
        }
    };
    set(weatherStatusId,forecast.current.empty()?
        std::wstring(forecast.busy?L"取得中":unknown?L"見つかりません":L"未取得"):
        forecast.place+L"  "+forecast.current);
    set(weatherObservationLabelId,forecast.stale&&!forecast.updated.empty()?L"前回の取得":L"観測時刻");
    set(weatherObservationId,forecast.updated.empty()?L"—":forecast.updated);
    set(weatherHintId,unknown?weatherNotFoundHint(cfg.city):
        L"市区町村を入力すると、Open-Meteo で検索します。町は「横浜 青森県」のように都道府県を添えて選べます。");
    layoutSettings();
}

// The page made again, or another one in its place. Its pane, the search box and the list of pages stay on screen, with
// what is typed, the focus and how far the list is scrolled.
void App::replaceSettingsPage(HWND kept) {
    closeSettingChoices(true);
    const HWND focused=GetFocus();
    const int focusId=IsChild(settingsBody.window,focused)?GetDlgCtrlID(focused):0;
    const bool turned=page!=settingsBuiltPage;
    settingsBuilding=IsWindowVisible(tool)!=FALSE;
    if(turned){
        KillTimer(bar,searchTimer); // The words in the search box asked for another page than this.
        if(GetCapture()==settingsBody.window)ReleaseCapture(); // The scroll bar of the page that goes.
        if(settingsMotion())beginToolFade(ui::motion::change,settingsPageArea());
    }
    RedrawHold hold(settingsBody.window); // The pane stays on screen, unlike in buildSettings(), where it is new.
    fillSettingsPage(kept);
    settingsBuilding=false;
    hold.release();
    if(turned){
        auto header=settingsPageArea();
        header.bottom=p(frame::header);
        RedrawWindow(tool,&header,nullptr,RDW_INVALIDATE|RDW_NOERASE);
        if(const auto link=GetDlgItem(settingsNav.window,nav+page))
            NotifyWinEvent(EVENT_OBJECT_SELECTION,link,OBJID_CLIENT,CHILDID_SELF); // It was not made again.
    }
    paintSettings(settingsBody.window,false);
    RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    startSettingsPlate();
    if(!focusId||(focused==kept&&pluginFilterEdit==kept))return;
    if(const auto control=GetDlgItem(settingsBody.window,focusId);control&&IsWindowEnabled(control)){
        SetFocus(control);
        ensureSettingVisible(control);
    }else SetFocus(tool); // The caller may choose a neighbour.
}

RECT App::settingsPageArea() const {
    RECT area{};
    GetClientRect(tool,&area);
    area.left=p(frame::sidebar)+1;
    return area;
}

// The store has a pane and a box of its own; the rows are the same.
void App::buildStorePage() {
    storeShownPlugins=cfg.plugins;
    const HWND box=std::exchange(storeSearchEdit,nullptr);
    SettingsPageBuilder builder{*this,storeBody,storeRows,storeSearchEdit,box};
    builder.store();
    if(box&&storeSearchEdit!=box)DestroyWindow(box); // The list or the view is gone, and its box with it.
}

namespace {
void clampSettingsScroll(int& scroll,ui::SettingsScrollMotion& motion,int extent,int viewport) {
    const int limit=std::max(0,extent-viewport);
    scroll=std::clamp(scroll,0,limit);
    if(motion.target>limit)motion={};
}
}

// The native EDIT stays one line tall; its padded frame is drawn in the parent.
void App::placeSettingsEdit(ControlMoves& moves,HWND control,const RECT& face,int leftPadding) const {
    if(!control)return;
    int lineHeight=p(20);
    if(const auto dc=GetDC(control)){
        const auto previous=SelectObject(dc,editFont);
        TEXTMETRICW text{};
        if(GetTextMetricsW(dc,&text)&&text.tmHeight)lineHeight=text.tmHeight;
        SelectObject(dc,previous);
        ReleaseDC(control,dc);
    }
    moves.add(control,face.left+leftPadding,face.top+(height(face)-lineHeight)/2,
        width(face)-leftPadding-p(settingsFieldPadding),lineHeight);
}

const SettingsPane* App::pagePane(HWND window) const {
    if(!window)return nullptr;
    return window==settingsBody.window?&settingsBody:window==storeBody.window?&storeBody:nullptr;
}

// Paints the window or one of its panes with everything in it. Each control covers its own area, so nothing is erased
// first, which could be seen. Only a list leaves what lies below its rows to WM_ERASEBKGND.
// RDW_FRAME: the controls were moved without redrawing, the scroll bar of a list included.
void App::paintSettings(HWND window,bool now) {
    if(!window)return;
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_NOERASE|RDW_ALLCHILDREN);
    for(const auto rows:{toolList,settingsChoicePopup.list})
        if(rows&&IsChild(window,rows))InvalidateRect(rows,nullptr,TRUE);
    // Now: queued mouse input would otherwise delay WM_PAINT, as while the thumb is dragged.
    if(now)RedrawWindow(window,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
}

// resized: the window has a new size, so all of it is painted.
void App::layoutSettings(bool resized) {
    if(!tool||!settingsBody.window||!settingsNav.window||settingsLayout)return;
    settingsLayout=true;
    RECT toolArea{};GetClientRect(tool,&toolArea);
    // Leave the window's native resize grips outside both clipped viewports.
    const int sidebar=p(frame::sidebar), header=p(frame::header), grip=p(7), foot=p(10);
    const int navLeft=p(frame::panelInset+settingsNavInset), navRight=p(frame::panelInset+frame::panelWidth-settingsNavInset);
    // Nothing is drawn until everything has its place.
    ControlMoves frameMoves(tool),navMoves(settingsNav.window);
    frameMoves.add(GetDlgItem(tool,setting+98),toolArea.right-p(40),p(12),p(frame::close),p(frame::close));
    placeSettingsEdit(frameMoves,find,{p(frame::navEdge),p(frame::searchTop),p(frame::navEdge)+settingsNavWidth(),
        p(frame::searchTop+frame::searchHeight)},p(settingsSearchPadding));
    frameMoves.add(settingsNav.window,navLeft,p(frame::navTop),navRight-navLeft,toolArea.bottom-p(frame::navTop)-p(frame::panelInset)-foot);
    frameMoves.add(settingsBody.window,sidebar+1,header,toolArea.right-sidebar-grip-1,toolArea.bottom-header-foot);
    const bool frameMoved=frameMoves.apply(); // First: the rest is measured in the panes.
    RECT navArea{},mainArea{};
    GetClientRect(settingsNav.window,&navArea);GetClientRect(settingsBody.window,&mainArea);
    auto& navigation=settingsNav;
    const auto places=ui::settingsNavPlaces(settingsPageCount(),p(2),p(frame::navRow),p(frame::navGroupGap));
    navigation.extent=places.empty()?0:places.back().top+p(frame::navRow)+p(4);
    int selectedTop=-1;
    for(const auto& place:places)if(place.page==page)selectedTop=place.top;
    // A page that is newly chosen, as by a command or a search, is brought into view. Later the list stays
    // where the user has scrolled it.
    if(selectedTop>=0&&settingsPlate.page!=page){
        navigation.scroll=std::min(navigation.scroll,selectedTop-p(2));
        navigation.scroll=std::max(navigation.scroll,selectedTop+p(frame::navRow)+p(4)-height(navArea));
    }
    clampSettingsScroll(navigation.scroll,navigation.motion,navigation.extent,height(navArea));
    // The rows give the scroll bar its room only when there is one.
    const int navWidth=settingsNavWidth()-(navigation.extent>height(navArea)?p(6):0);
    for(size_t i=0;i<places.size()&&i<settingsLinks.size();++i)
        navMoves.add(settingsLinks[i],p(frame::navEdge)-navLeft,places[i].top-navigation.scroll,navWidth,p(frame::navRow));
    const bool navMoved=navMoves.apply();
    moveSettingsPlate(selectedTop);

    const auto column=ui::settingsColumn(sidebar,toolArea.right,p(frame::margin),p(frame::contentWidest));
    layoutPaneRows(settingsBody,settingsRows,column.left-sidebar-1,column.width,mainArea);
    settingsLayout=false;
    layoutSettingChoices();
    updateSettingsHeaderRule();
    if(settingsBuilding){
        // The page is painted once it is complete. The list of pages can be on screen already.
        if(navMoved)paintSettings(settingsNav.window,false);
        return;
    }
    if(resized||frameMoved){paintSettings(tool);return;}
    if(navMoved)paintSettings(settingsNav.window);
    paintSettings(settingsBody.window);
    paintSettings(settingsChoicePopup.window); // A sibling of the page, over its rows.
}

// The rows of a page, measured, put one under another and placed in their pane.
void App::layoutPaneRows(SettingsPane& pane,std::vector<SettingsRow>& rows,int left,int content,const RECT& mainArea) {
    const auto grid=ui::settingsGrid([this](int value){return p(value);});
    const auto fontOf=[this](HWND control) {
        switch(textStyle(control)){
        case SettingsText::note:
        case SettingsText::badge:return smallFont;
        case SettingsText::heading:return headline;
        case SettingsText::title:return bold;
        default:return font;
        }
    };
    const auto wantsOf=[&](const SettingsRow& row) {
        std::vector<int> wants;
        wants.reserve(row.controls.size());
        for(const auto control:row.controls){
            if(isClass(control,L"STATIC"))wants.push_back(static_cast<int>(ui::textSize(windowText(control),fontOf(control),0).cx)+
                p(textStyle(control)==SettingsText::badge?16:2));
            else if(isClass(control,L"BUTTON")){
                wants.push_back(GetPropW(control,settingChoice)?p(settingFieldWidth):
                    std::max(p(GetPropW(control,settingPill)?44:64),static_cast<int>(ui::textSize(windowText(control),font,0).cx)+p(24)));
            }else wants.push_back(p(settingFieldWidth)); // A box of a plugin's own settings.
        }
        return wants;
    };
    std::vector<ui::SettingsRowPlan> plans;
    std::vector<ui::SettingsStackRow> stacked;
    plans.reserve(rows.size());stacked.reserve(rows.size());
    for(const auto& row:rows){
        int tall=p(row.height);
        // The module list shows every module where the page has the room, also one that is added back without
        // rebuilding, so that it needs no scroll bar. On a low screen it shows fewer whole rows, to stay in sight
        // together with its buttons.
        if(toolList&&!row.controls.empty()&&row.controls.front()==toolList){
            const int item=p(listItemHeight(setting+92));
            const int lines=std::clamp((height(mainArea)-2*grid.padY-p(64))/item,4,static_cast<int>(modules.size())-1);
            tall=lines*item+2*grid.padY;
        }
        plans.push_back(ui::planSettingsRow({row.columns,tall,wantsOf(row)},content,grid,
            [&](size_t at,int room) {
                const auto control=row.controls[at];
                if(control&&control==pluginSampleWindow)return pluginSampleHeight(room);
                if(!isClass(control,L"STATIC"))return grid.control;
                const auto text=windowText(control);
                // An empty text still takes its line, so that what arrives later has a place.
                return static_cast<int>(ui::textSize(text.empty()?L" ":text,fontOf(control),std::max(1,room)).cy);
            }));
        stacked.push_back({row.columns,row.grouped,plans.back().height});
    }
    const auto stack=ui::stackSettingsRows(stacked,grid);
    pane.extent=stack.extent;
    clampSettingsScroll(pane.scroll,pane.motion,pane.extent,height(mainArea));
    pane.sections.clear();pane.rules.clear();pane.hero={};
    for(const auto& span:stack.cards)
        pane.sections.push_back({left,span.from-pane.scroll,left+content,span.to-pane.scroll});
    for(const int rule:stack.rules)
        pane.rules.push_back({left+grid.padX,rule-pane.scroll,left+content-grid.padX,rule-pane.scroll+1});
    ControlMoves pageMoves(pane.window);
    for(size_t r=0;r<rows.size();++r){
        const auto& row=rows[r];
        const int y=stack.tops[r]-pane.scroll;
        if(row.columns==SettingsColumns::hero){
            pane.hero={left,y,left+content,y+plans[r].height};
            pane.heroTile=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(row.controls[1],settingTile)))-1;
        }
        for(size_t i=0;i<row.controls.size();++i){
            const auto control=row.controls[i];
            const auto& cell=plans[r].cells[i];
            const RECT box{left+cell.x,y+cell.y,left+cell.x+cell.width,y+cell.y+cell.height};
            if(isClass(control,L"EDIT"))placeSettingsEdit(pageMoves,control,box,
                p(settingsSearchBox(control)?settingsSearchPadding:settingsFieldPadding));
            else pageMoves.add(control,box.left,box.top,width(box),height(box));
        }
    }
    pageMoves.apply();
}

// The width of a row of the sidebar, which has the same room on both sides within its panel.
int App::settingsNavWidth() const { return p(frame::panelWidth)-2*p(frame::navEdge-frame::panelInset); }

COLORREF App::settingsGround() const { return highContrast()?palette().base:palette().sidebar; }
COLORREF App::settingsPanel() const {
    const auto c=palette();
    return highContrast()?c.sidebar:ui::mix(c.base,c.card,.35);
}
COLORREF App::settingsInset(COLORREF under,double strength) const {
    const auto c=palette();
    return highContrast()?c.base:ui::mix(under,c.text,(lightTheme()?.055:.08)*strength);
}

// The line under the header is there only while something of the page is above it.
void App::updateSettingsHeaderRule() {
    const bool wanted=settingsBody.scroll>0;
    if(wanted==settingsHeaderRule)return;
    settingsHeaderRule=wanted;
    const RECT line{p(frame::sidebar)+1,p(frame::header)-1,32767,p(frame::header)};
    InvalidateRect(tool,&line,FALSE);
}

// Where the plate behind the selected page is now, from the top of the list.
double App::settingsPlateTop() const {
    if(settingsPlate.waiting)return settingsPlate.from;
    if(!settingsPlate.start)return settingsPlate.to;
    const double progress=std::min(1.0,motionSince(settingsPlate.start)/static_cast<double>(ui::motion::change));
    return settingsPlate.from+(settingsPlate.to-settingsPlate.from)*ui::ease(progress);
}

void App::moveSettingsPlate(int top) {
    auto& plate=settingsPlate;
    if(plate.page==page&&plate.to==top)return;
    const bool turned=plate.page>=0&&plate.page!=page,slides=turned&&animationsEnabled();
    // A slide under way turns from where it is; a new size of the list moves the plate at once.
    const auto before=plate;
    plate={page,turned?before.drawn:top,top,0};
    plate.drawn=slides?plate.from:top;
    // The row that was chosen loses its colours, also where the plate has not reached it.
    redrawSettingsPlate(std::min<double>({static_cast<double>(before.to),before.drawn,plate.from,static_cast<double>(top)}),
        std::max<double>({static_cast<double>(before.to),before.drawn,plate.from,static_cast<double>(top)}));
    if(!slides)return;
    // Building the page takes much of the time of the slide, so the way begins when the page can be seen.
    plate.waiting=true;
    if(!settingsBuilding)startSettingsPlate();
}

void App::startSettingsPlate() {
    auto& plate=settingsPlate;
    if(!plate.waiting)return;
    plate.waiting=false;
    if(SetTimer(bar,settingsPlateTimer,std::max(8u,1000u/std::max(60u,displayHz)),nullptr))
        plate.start=ticks();
    else redrawSettingsPlate(std::exchange(plate.drawn,plate.to),plate.to);
}

void App::redrawSettingsPlate(double from,double to) {
    if(!settingsNav.window)return;
    RECT client{};
    GetClientRect(settingsNav.window,&client);
    const auto strip=plateStrip(from,to,p(frame::navRow),settingsNav.scroll,p(2),client);
    if(!IsRectEmpty(&strip))
        RedrawWindow(settingsNav.window,&strip,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
}

void App::animateSettingsPlate() {
    if(!settingsPlate.start||!settingsNav.window){KillTimer(bar,settingsPlateTimer);settingsPlate.start=0;return;}
    if(motionSince(settingsPlate.start)>=ui::motion::change){KillTimer(bar,settingsPlateTimer);settingsPlate.start=0;}
    // The rows and the pane draw it where it is now, however late each of them is painted.
    const double from=std::exchange(settingsPlate.drawn,settingsPlateTop());
    redrawSettingsPlate(from,settingsPlate.drawn);
}

// The part of the plate in a row of the list, or between two rows. row is in the coordinates of dc.
void App::drawSettingsPlate(HDC dc,RECT row) const {
    if(settingsPlate.page<0||settingsPlate.to<0)return;
    const auto c=palette();
    ui::card(dc,row,p(ui::rowRadius),highContrast()?GetSysColor(COLOR_HIGHLIGHT):ui::mix(settingsPanel(),c.accent,lightTheme()?.14:.2));
}

bool App::settingsSearchBox(HWND edit) const {
    if(edit==find)return true;
    const int id=GetDlgCtrlID(edit)-setting;
    return (page==pluginsPage&&edit==pluginFilterEdit&&id==pluginFilterField)||
        (edit==storeSearchEdit&&id==galleryQueryField);
}

RECT App::settingsEditFrame(HWND edit) const {
    RECT frame{};
    GetWindowRect(edit,&frame);
    MapWindowPoints(HWND_DESKTOP,GetParent(edit),reinterpret_cast<POINT*>(&frame),2);
    const bool search=settingsSearchBox(edit);
    const int high=p(search?frame::searchHeight:frame::fieldHeight);
    frame.left-=p(search?settingsSearchPadding:settingsFieldPadding);
    frame.right+=p(settingsFieldPadding);
    frame.top-=(high-height(frame))/2;
    frame.bottom=frame.top+high;
    return frame;
}

void App::drawSettingsEdit(HDC dc,HWND edit,const ui::Theme& c) const {
    if(!edit)return;
    const auto frame=settingsEditFrame(edit);
    const bool sidebar=edit==find,search=settingsSearchBox(edit),focused=GetFocus()==edit;
    const auto face=settingsInset(sidebar?settingsPanel():c.card);
    // A field is set into its surface and has no frame. The search has the focus whenever the window opens, so
    // that its edge says so quietly; a field of a page shows the colour of the focus.
    const auto edge=highContrast()?focused?c.focus:c.line:!focused?CLR_INVALID:sidebar?ui::mix(face,c.text,.13):c.focus;
    ui::card(dc,frame,search?height(frame)/2:p(ui::controlRadius),face,edge);
    if(search)ui::icon(dc,Glyph::search,symbolAt(frame.left+p(12),frame.top+(height(frame)-p(15))/2,p(15)),
        ui::readable(c.quiet,c.text,face));
}

bool App::focusSettingsEditAt(HWND parent,POINT point) const {
    const auto hit=[&](HWND edit) {
        const auto frame=settingsEditFrame(edit);
        if(!PtInRect(&frame,point))return false;
        SetFocus(edit);
        return true;
    };
    if(find&&GetParent(find)==parent)return hit(find);
    for(auto child=GetWindow(parent,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
        if(isClass(child,L"EDIT")&&hit(child))return true;
    return false;
}

RECT App::settingsScrollTrack(const SettingsPane& pane) const {
    RECT area{};GetClientRect(pane.window,&area);
    if(pane.extent<=height(area)||height(area)<p(55))return {};
    return {area.right-p(settingsScrollRail),p(7),area.right,area.bottom-p(7)};
}

RECT App::settingsThumb(const SettingsPane& pane,RECT track) const {
    const int viewport=height(track)+2*p(7);
    const int h=std::max(p(24),MulDiv(height(track),viewport,pane.extent));
    const int y=track.top+MulDiv(pane.scroll,height(track)-h,pane.extent-viewport);
    return {track.left,y,track.right,y+h};
}

void App::scrollSettings(SettingsPane& pane,int scroll) {
    if(settingsLayout||!pane.window)return;
    RECT area{};GetClientRect(pane.window,&area);
    scroll=std::clamp(scroll,0,std::max(0,pane.extent-height(area)));
    if(scroll==pane.scroll)return;
    const int dy=pane.scroll-scroll;
    pane.scroll=scroll;

    // Scrolling moves existing rows. Batch the child positions and repaint only this viewport.
    settingsLayout=true;
    auto batch=BeginDeferWindowPos(16);
    bool complete=true;
    for(auto control=GetWindow(pane.window,GW_CHILD);batch&&control;control=GetWindow(control,GW_HWNDNEXT)){
        RECT bounds{};
        if(!GetWindowRect(control,&bounds)){complete=false;break;}
        MapWindowPoints(HWND_DESKTOP,pane.window,reinterpret_cast<POINT*>(&bounds),2);
        batch=DeferWindowPos(batch,control,nullptr,bounds.left,bounds.top+dy,0,0,
            SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
    }
    const bool moved=batch&&EndDeferWindowPos(batch)&&complete;
    settingsLayout=false;
    if(!moved){
        if(pane.window==storeBody.window)layoutStoreWindow();
        else layoutSettings();
        return;
    }

    for(auto& section:pane.sections)OffsetRect(&section,0,dy);
    for(auto& rule:pane.rules)OffsetRect(&rule,0,dy);
    OffsetRect(&pane.hero,0,dy);
    if(pane.window==settingsBody.window)updateSettingsHeaderRule();
    if(pane.window==storeBody.window)updateStoreHeaderRule();
    if(pane.window==settingsBody.window)layoutSettingChoices();
    paintSettings(pane.window);
    if(pane.window==settingsBody.window)paintSettings(settingsChoicePopup.window);
}

// The scroll bar of a list is that of Windows, which is white unless it is asked to be dark.
void App::themeSettingsList(HWND list) const {
    if(list&&!lightTheme()&&!highContrast())SetWindowTheme(list,L"DarkMode_Explorer",nullptr);
}

void App::openSettingChoices(int id,std::vector<SettingOption> options,int selected) {
    if(toolType!=Tool::settings||!settingsBody.window||options.empty())return;
    const auto anchor=GetDlgItem(settingsBody.window,setting+id);
    if(!anchor||!GetPropW(anchor,settingChoice))return;
    if(anchor==settingsChoicePopup.anchor){closeSettingChoices(true);return;}
    closeSettingChoices();

    auto& popup=settingsChoicePopup;
    // A sibling of the viewport keeps its rows from painting over the open list.
    popup.window=child(tool,L"STATIC",L"",0,0,0,1,1,WS_CLIPCHILDREN|WS_CLIPSIBLINGS,false);
    const auto context=reinterpret_cast<DWORD_PTR>(this);
    if(!popup.window||!SetWindowSubclass(popup.window,settingsChoiceFrame,0,context)){
        log(L"Could not create settings choice frame");
        closeSettingChoices();
        return;
    }
    popup.anchor=anchor;
    popup.options=std::move(options);
    popup.selected=selected;
    popup.list=child(popup.window,L"LISTBOX",L"選択肢",0,0,0,1,1,
        LBS_HASSTRINGS|LBS_OWNERDRAWFIXED|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_TABSTOP);
    if(!popup.list||!SetWindowSubclass(popup.list,settingsChoiceList,0,context)){
        log(L"Could not create settings choice list");
        closeSettingChoices();
        return;
    }
    themeSettingsList(popup.list);
    SendMessageW(popup.list,LB_SETITEMHEIGHT,0,p(choiceRowHeight));
    for(const auto& option:popup.options){
        if(SendMessageW(popup.list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(option.label.c_str()))<0){
            log(L"Could not add a settings choice");
            closeSettingChoices();
            return;
        }
    }
    if(animationsEnabled()&&SetTimer(popup.window,choiceRevealTimer,std::max(8u,1000u/std::max(60u,displayHz)),nullptr))
        popup.started=ticks();
    layoutSettingChoices();
    if(!popup.list)return;
    // Selected once the list has its size, so that a long list scrolls the row into view.
    SendMessageW(popup.list,LB_SETCURSEL,selected,0);
    SetFocus(popup.list);
    InvalidateRect(anchor,nullptr,FALSE);
}

void App::closeSettingChoices(bool restoreFocus) {
    auto& popup=settingsChoicePopup;
    if(!popup.window)return;
    const auto anchor=popup.anchor,window=popup.window;
    popup={};
    DestroyWindow(window);
    if(!anchor||!IsWindow(anchor))return;
    InvalidateRect(anchor,nullptr,FALSE);
    if(restoreFocus){
        RECT bounds{},viewport{};
        GetWindowRect(anchor,&bounds);GetClientRect(settingsBody.window,&viewport);
        MapWindowPoints(HWND_DESKTOP,settingsBody.window,reinterpret_cast<POINT*>(&bounds),2);
        if(bounds.top>=p(3)&&bounds.bottom<=viewport.bottom-p(3))SetFocus(anchor);
        else SetFocus(settingsBody.window);
    }
}

void App::layoutSettingChoices() {
    auto& popup=settingsChoicePopup;
    if(!popup.window||!popup.list)return;
    RECT pane{},bounds{};
    GetClientRect(settingsBody.window,&pane);
    GetWindowRect(popup.anchor,&bounds);
    MapWindowPoints(HWND_DESKTOP,settingsBody.window,reinterpret_cast<POINT*>(&bounds),2);
    const int margin=p(3),padding=p(choicePadding);
    const ui::SettingsCell viewport{margin,margin,width(pane)-p(settingsScrollRail)-2*margin,height(pane)-2*margin};
    const ui::SettingsCell anchor{bounds.left,bounds.top,width(bounds),height(bounds)};
    const bool opening=popup.placement.offset.height==0;
    if(opening){
        popup.placement=ui::placeSettingChoices(viewport,anchor,static_cast<int>(popup.options.size()),
            p(choiceRowHeight),padding,p(4));
        if(!popup.placement.offset.height||popup.placement.offset.width<=2*padding){closeSettingChoices();return;}
    }
    const auto box=popup.placement.boundsAt(anchor);
    RECT clip{viewport.x-box.x,viewport.y-box.y,
        viewport.x+viewport.width-box.x,viewport.y+viewport.height-box.y};
    const RECT contents{0,0,box.width,box.height};
    IntersectRect(&clip,&clip,&contents);
    POINT origin{box.x,box.y};
    MapWindowPoints(settingsBody.window,tool,&origin,1);
    RECT previous{};
    GetWindowRect(popup.window,&previous);
    MapWindowPoints(HWND_DESKTOP,tool,reinterpret_cast<POINT*>(&previous),2);
    const RECT next{origin.x,origin.y,origin.x+box.width,origin.y+box.height};
    if(!EqualRect(&previous,&next))
        SetWindowPos(popup.window,HWND_TOP,origin.x,origin.y,box.width,box.height,SWP_NOACTIVATE|SWP_NOCOPYBITS);
    if(opening)SetWindowPos(popup.list,nullptr,padding,padding,box.width-2*padding,box.height-2*padding,
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);
    if(opening||!EqualRect(&clip,&popup.viewportClip)){
        popup.viewportClip=clip;
        revealSettingChoices();
    }
    if(!IsWindowVisible(popup.window))ShowWindow(popup.window,SW_SHOWNOACTIVATE);
}

void App::revealSettingChoices() {
    auto& popup=settingsChoicePopup;
    RECT client{};
    GetClientRect(popup.window,&client);
    const int w=width(client),h=height(client);
    const auto elapsed=popup.started?motionSince(popup.started):choiceRevealMs;
    if(elapsed>=choiceRevealMs&&popup.started){
        KillTimer(popup.window,choiceRevealTimer);
        popup.started=0;
    }
    if(const auto outline=ui::SurfaceShape{w,h,p(ui::groupRadius)}.region()){
        auto clip=popup.viewportClip;
        if(popup.started){
            const auto visible=std::max(1,static_cast<int>(std::lround(h*ui::segmentPosition(0,1,elapsed))));
            const bool above=popup.placement.above;
            const RECT band{0,above?h-visible:0,w,above?h:visible};
            IntersectRect(&clip,&clip,&band);
        }
        // Keep the list open and focused even while it is outside the viewport.
        if(const auto visible=CreateRectRgnIndirect(&clip)){
            CombineRgn(outline,outline,visible,RGN_AND);
            DeleteObject(visible);
        }
        if(!SetWindowRgn(popup.window,outline,TRUE))DeleteObject(outline);
    }
}

bool App::handleSettingsInput(const MSG& msg) {
    if(!tool||toolType!=Tool::settings)return false;
    auto& popup=settingsChoicePopup;
    if(msg.message==WM_MOUSEWHEEL&&(msg.hwnd==tool||IsChild(tool,msg.hwnd))){
        // Native wheel messages can target the focused child in a different viewport.
        const auto under=WindowFromPoint({GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)});
        if(!under)return false;
        HWND target=under;
        if(under==popup.window||under==popup.list){
            RECT listArea{};
            GetClientRect(popup.list,&listArea);
            if(under!=popup.list||height(listArea)>=static_cast<int>(popup.options.size())*p(choiceRowHeight))
                target=settingsBody.window;
        }else if(under!=settingsBody.window&&!IsChild(settingsBody.window,under)&&
                 under!=settingsNav.window&&!IsChild(settingsNav.window,under)){
            return false;
        }
        SendMessageW(target,msg.message,msg.wParam,msg.lParam);
        return true;
    }
    if(!popup.window)return false;
    if(msg.message==WM_KEYDOWN&&msg.hwnd==popup.list){
        if(msg.wParam==VK_ESCAPE){closeSettingChoices(true);return true;}
        if(msg.wParam==VK_RETURN||msg.wParam==VK_SPACE){
            if(!(msg.lParam&(1LL<<30)))selectSettingChoice(static_cast<int>(SendMessageW(popup.list,LB_GETCURSEL,0,0)));
            return true;
        }
        if(msg.wParam==VK_TAB){
            const auto next=GetNextDlgTabItem(tool,popup.anchor,(GetKeyState(VK_SHIFT)&0x8000)!=0);
            closeSettingChoices();
            if(next){SetFocus(next);ensureSettingVisible(next);}
            return true;
        }
    }
    if(msg.message==WM_LBUTTONDOWN||msg.message==WM_RBUTTONDOWN){
        if(msg.hwnd!=popup.anchor&&msg.hwnd!=popup.window&&!IsChild(popup.window,msg.hwnd)){
            if(msg.hwnd==settingsBody.window||msg.hwnd==settingsNav.window){
                const auto& pane=msg.hwnd==settingsBody.window?settingsBody:settingsNav;
                const auto rail=settingsScrollTrack(pane);
                if(PtInRect(&rail,{GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)}))return false;
            }
            closeSettingChoices();
        }
    }
    return false;
}

LRESULT CALLBACK App::settingsChoiceFrame(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& popup=app.settingsChoicePopup;
    const auto c=app.palette();
    // It lies on a card, from which it has to stand out.
    const auto face=app.highContrast()||app.lightTheme()?c.card:ui::mix(c.card,c.text,.05);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(hwnd,&ps);
        RECT rect{};GetClientRect(hwnd,&rect);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            ui::fill(out,rect,face);
            ui::card(out,rect,app.p(ui::groupRadius),face,app.highContrast()?c.line:ui::mix(face,c.text,.12));
        });
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_TIMER:
        if(w==choiceRevealTimer&&popup.window==hwnd){app.revealSettingChoices();return 0;}
        break;
    case WM_CTLCOLORLISTBOX:
        SetBkColor(reinterpret_cast<HDC>(w),face);SetDCBrushColor(reinterpret_cast<HDC>(w),face);
        SetTextColor(reinterpret_cast<HDC>(w),c.text);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    case WM_DRAWITEM:{
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if(item.hwndItem!=popup.list||item.itemID>=popup.options.size())break;
        bufferedPaint(item.hDC,item.rcItem,[&](HDC out){
            const int index=static_cast<int>(item.itemID);
            const bool checked=index==popup.selected;
            const bool active=(item.itemState&ODS_SELECTED)!=0;
            auto row=item.rcItem;
            ui::fill(out,row,face);
            InflateRect(&row,0,-app.p(1));
            if(checked||active||index==popup.hovered){
                const auto fill=checked?ui::mix(c.hover,c.accent,.14):c.hover;
                ui::card(out,row,app.p(ui::innerRadius(ui::groupRadius,choicePadding)),fill,active&&(item.itemState&ODS_FOCUS)?c.focus:CLR_INVALID);
            }
            const int size=app.p(13);
            // The load row is an action, so it reads like one instead of like a face.
            const bool action=popup.options[index].value==loadFontsOption&&
                GetDlgCtrlID(popup.anchor)-setting==appearanceFontChoice;
            if(checked||action)ui::icon(out,action?Glyph::chevron:Glyph::check,
                symbolAt(row.right-app.p(20),row.top+(height(row)-size)/2,size),action?c.quiet:c.accent);
            surfaceText(out,popup.options[index].label,
                {row.left+app.p(7),row.top,row.right-app.p(23),row.bottom},app.smallFont,action?c.accent:c.text);
        });
        return TRUE;
    }
    case WM_NCDESTROY:
        if(popup.window==hwnd)popup={};
        RemoveWindowSubclass(hwnd,settingsChoiceFrame,key);
        break;
    }
    return DefSubclassProc(hwnd,msg,w,l);
}

LRESULT CALLBACK App::settingsChoiceList(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& popup=app.settingsChoicePopup;
    if(msg==WM_ERASEBKGND){eraseBelowRows(hwnd,reinterpret_cast<HDC>(w));return 1;}
    if(msg==WM_MOUSEMOVE||msg==WM_MOUSELEAVE){
        const auto item=msg==WM_MOUSEMOVE?SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l):MAKELRESULT(0,1);
        const int hovered=HIWORD(item)?-1:LOWORD(item);
        if(popup.hovered!=hovered){
            if(popup.hovered<0&&hovered>=0){
                TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
                TrackMouseEvent(&track);
            }
            popup.hovered=hovered;
            InvalidateRect(hwnd,nullptr,FALSE);
        }
    }
    if(msg==WM_LBUTTONUP&&GetCapture()==hwnd){
        const auto item=SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l);
        const auto result=DefSubclassProc(hwnd,msg,w,l);
        if(!HIWORD(item)&&popup.list==hwnd)app.selectSettingChoice(LOWORD(item));
        return result;
    }
    if(msg==WM_KILLFOCUS&&popup.list==hwnd&&reinterpret_cast<HWND>(w)!=popup.anchor){
        const auto result=DefSubclassProc(hwnd,msg,w,l);
        app.closeSettingChoices();
        return result;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,settingsChoiceList,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

void App::ensureSettingVisible(HWND control) {
    if(settingsLayout||!control)return;
    const auto parent=GetParent(control);
    auto* pane=!parent?nullptr:parent==settingsNav.window?&settingsNav:parent==settingsBody.window?&settingsBody:
        parent==storeBody.window?&storeBody:nullptr;
    if(!pane)return;
    pane->motion={};
    RECT bounds{}, client{};
    GetWindowRect(control,&bounds);GetClientRect(parent,&client);
    MapWindowPoints(HWND_DESKTOP,parent,reinterpret_cast<POINT*>(&bounds),2);
    if(bounds.top<p(3))scrollSettings(*pane,pane->scroll+bounds.top-p(3));
    else if(bounds.bottom>client.bottom-p(3))scrollSettings(*pane,pane->scroll+bounds.bottom-client.bottom+p(3));
}

LRESULT App::settingsPaneMessage(SettingsPane& pane,UINT message,WPARAM w,LPARAM l) {
    const auto window=pane.window;
    if(message==WM_MOUSEWHEEL) {
        const int movement=-MulDiv(GET_WHEEL_DELTA_WPARAM(w),p(78),WHEEL_DELTA);
        if(pane.dragOffset>=0||!movement)return 0;
        RECT area{};GetClientRect(window,&area);
        pane.motion.push(pane.scroll,movement,std::max(0,pane.extent-height(area)),ui::SettingsScrollMotion::Clock::now());
        if(pane.motion.active()){
            const bool animate=animationsEnabled();
            if(animate)scheduleFrame();
            if(!animate||!frameArmed){
                const int target=pane.motion.target;
                pane.motion={};
                scrollSettings(pane,target);
            }
        }
        return 0;
    }
    const auto c=palette();
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT) {
        PAINTSTRUCT ps{};auto dc=BeginPaint(window,&ps);
        RECT client{};GetClientRect(window,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            const auto background=window==settingsNav.window?settingsPanel():settingsGround();
            const auto navTrack=settingsScrollTrack(pane);
            ui::fill(output,client,background);
            if(window==settingsNav.window&&settingsPlate.page>=0){
                const int top=static_cast<int>(std::lround(settingsPlate.drawn))-pane.scroll;
                const int left=p(frame::navEdge)-p(frame::panelInset+settingsNavInset);
                const int wide=settingsNavWidth()-(IsRectEmpty(&navTrack)?0:p(6));
                drawSettingsPlate(output,{left,top,left+wide,top+p(frame::navRow)});
            }
            for(const auto& section:pane.sections)if(RectVisible(output,&section))
                ui::card(output,section,p(frame::cardRadius),c.card,highContrast()?c.line:CLR_INVALID);
            if(RectVisible(output,&pane.hero))drawSettingsHero(output,pane.hero,pane.heroTile);
            const auto rule=highContrast()?c.line:ui::mix(c.card,c.line,.75);
            for(const auto& line:pane.rules)if(RectVisible(output,&line))ui::fill(output,line,rule);
            if(window!=settingsNav.window)
                for(auto edit=GetWindow(window,GW_CHILD);edit;edit=GetWindow(edit,GW_HWNDNEXT))
                    if(isClass(edit,L"EDIT"))drawSettingsEdit(output,edit,c);
            auto track=settingsScrollTrack(pane);
            if(!IsRectEmpty(&track)){
                // Only the thumb shows. It gets wider, on its track, for the hand that comes to take it.
                const bool dragging=pane.dragOffset>=0,taken=pane.scrollHover||dragging;
                InflateRect(&track,-p(taken?3:4),0);
                const auto thumb=settingsThumb(pane,track);
                if(taken)ui::card(output,track,width(track)/2,settingsInset(background));
                ui::card(output,thumb,width(thumb)/2,highContrast()?c.text:ui::mix(background,c.quiet,dragging?1:taken?.82:.5));
            }
        });
        EndPaint(window,&ps);
        return 0;
    }
    if(message==WM_COMMAND||message==WM_NOTIFY||message==WM_HSCROLL||message==WM_DRAWITEM||message==WM_MEASUREITEM) {
        if(message==WM_COMMAND&&(HIWORD(w)==BN_SETFOCUS||HIWORD(w)==EN_SETFOCUS)&&!storeBuilding)
            ensureSettingVisible(reinterpret_cast<HWND>(l));
        return SendMessageW(GetParent(window),message,w,l); // The settings or the store.
    }
    if(message==WM_CTLCOLOREDIT)return SendMessageW(GetParent(window),message,w,l);
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLORLISTBOX||
        message==WM_CTLCOLORBTN) {
        SetTextColor(reinterpret_cast<HDC>(w),c.text);SetBkColor(reinterpret_cast<HDC>(w),c.card);
        return reinterpret_cast<LRESULT>(cardBrush);
    }
    const POINT cursor{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    if(message==WM_LBUTTONDOWN){
        const auto track=settingsScrollTrack(pane);
        if(PtInRect(&track,cursor)){
            pane.motion={};
            const auto thumb=settingsThumb(pane,track);
            pane.dragOffset=PtInRect(&thumb,cursor)?cursor.y-thumb.top:height(thumb)/2;
            SetCapture(window);
            InvalidateRect(window,&track,FALSE);
            return settingsPaneMessage(pane,WM_MOUSEMOVE,MK_LBUTTON,l);
        }
        if(focusSettingsEditAt(window,cursor))return 0;
    }
    if(message==WM_MOUSEMOVE||message==WM_MOUSELEAVE||message==WM_CAPTURECHANGED){
        const auto track=settingsScrollTrack(pane);
        const bool hover=message==WM_MOUSEMOVE&&PtInRect(&track,cursor);
        if(hover!=pane.scrollHover||message==WM_CAPTURECHANGED){
            pane.scrollHover=hover;
            InvalidateRect(window,&track,FALSE);
            if(hover){
                TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,window,0};
                TrackMouseEvent(&tracking);
            }
        }
        if(message==WM_CAPTURECHANGED)pane.dragOffset=-1;
        if(message==WM_MOUSEMOVE&&pane.dragOffset>=0&&!IsRectEmpty(&track)){
            const auto thumb=settingsThumb(pane,track);
            const int travel=height(track)-height(thumb);
            const int range=pane.extent-height(track)-2*p(7);
            scrollSettings(pane,MulDiv(cursor.y-pane.dragOffset-track.top,range,std::max(1,travel)));
            return 0;
        }
    }
    if(message==WM_LBUTTONUP&&GetCapture()==window){ReleaseCapture();return 0;}
    return DefWindowProcW(window,message,w,l);
}

namespace {
// The surface of the large card, from its top to its bottom: the card in the colour of the category.
std::pair<COLORREF,COLORREF> heroSurface(const ui::Theme& c,int tile,bool light) {
    const auto tint=ui::settingsTints[static_cast<size_t>(storeTiles[static_cast<size_t>(std::clamp(tile,0,
        static_cast<int>(storeTiles.size())-1))].tint)];
    const auto colour=RGB(tint.red,tint.green,tint.blue);
    return {ui::mix(c.card,colour,light?.20:.46),ui::mix(c.card,colour,light?.08:.22)};
}
}
void App::drawSettingsHero(HDC dc,RECT area,int tile) const {
    const auto c=palette();
    const int radius=p(frame::cardRadius);
    if(highContrast()){ui::card(dc,area,radius,c.card,c.line);return;}
    const auto [top,bottom]=heroSurface(c,tile,lightTheme());
    ui::shadedCard(dc,area,radius,top,bottom);
}
COLORREF App::settingsUnder(HWND control) const {
    const auto c=palette();
    const auto* pane=pagePane(GetParent(control));
    if(!pane)return c.card;
    POINT origin{};MapWindowPoints(control,pane->window,&origin,1);
    // The top of the surface is the end that is nearer to the text in both themes.
    if(PtInRect(&pane->hero,origin))
        return highContrast()?c.card:heroSurface(c,pane->heroTile,lightTheme()).first;
    const auto& groups=pane->sections;
    return std::any_of(groups.begin(),groups.end(),[&](const RECT& group){return PtInRect(&group,origin)!=FALSE;})?
        c.card:settingsGround();
}
void App::paintSettingsUnder(HDC dc,HWND control,const RECT& client) const {
    ui::fill(dc,client,settingsUnder(control));
    const auto* pane=pagePane(GetParent(control));
    if(highContrast()||!pane)return;
    POINT origin{};MapWindowPoints(control,pane->window,&origin,1);
    if(!PtInRect(&pane->hero,origin))return;
    auto area=pane->hero;
    OffsetRect(&area,-origin.x,-origin.y);
    drawSettingsHero(dc,area,pane->heroTile);
}

LRESULT CALLBACK App::settingLabelSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_GETOBJECT)
        if(const auto answer=reinterpret_cast<App*>(context)->answerAutomation(hwnd,w,l))return *answer;
    if(msg==WM_PAINT){
        auto& app=*reinterpret_cast<App*>(context);
        const auto& c=app.palette();
        PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            app.paintSettingsUnder(output,hwnd,client);
            const auto style=textStyle(hwnd);
            const auto text=windowText(hwnd);
            const auto under=app.settingsUnder(hwnd);
            if(style==SettingsText::tile){
                const auto at=static_cast<size_t>(std::clamp(static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(hwnd,settingTile)))-1,
                    0,static_cast<int>(storeTiles.size())-1));
                const int size=width(client);
                app.drawSettingsTile(output,client,storeTiles[at].tint,size*2/9,size*9/16,storeTiles[at].sign);
                return;
            }
            if(style==SettingsText::badge){
                const int high=app.p(20);
                RECT mark=client;
                mark.top+=std::max(0,(height(mark)-high)/2);mark.bottom=std::min(client.bottom,mark.top+high);
                const auto face=app.highContrast()?c.base:app.settingsInset(under,1.25);
                ui::card(output,mark,height(mark)/2,face,app.highContrast()?c.line:CLR_INVALID);
                ui::label(output,text,{mark.left+app.p(8),mark.top,mark.right-app.p(6),mark.bottom},app.smallFont,
                    ui::readable(c.quiet,c.text,face),DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
                return;
            }
            const HFONT font=style==SettingsText::note?app.smallFont:style==SettingsText::heading?app.headline:
                style==SettingsText::title?app.bold:app.font;
            const auto color=style==SettingsText::note||style==SettingsText::value?
                under==c.card?c.quiet:ui::readable(c.quiet,c.text,under):c.text;
            const UINT align=(GetWindowLongPtrW(hwnd,GWL_STYLE)&SS_TYPEMASK)==SS_RIGHT?DT_RIGHT:DT_LEFT;
            auto area=client;
            area.top+=std::max(0,(height(area)-static_cast<int>(ui::textSize(text,font,std::max(1,width(area))).cy))/2);
            ui::label(output,text,area,font,color,align|DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX);
        });
        EndPaint(hwnd,&ps);
        return 0;
    }
    if(msg==WM_SETTEXT)return storeControlText(hwnd,reinterpret_cast<const wchar_t*>(l));
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,settingLabelSkin,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

// The preview stands as a widget would on the desktop, no wider than this and as tall as its parts. Unlike a widget
// it says how many rows of a list it leaves out.
namespace {
ViewMetrics sampleMetrics(ViewMetrics sizes) {
    sizes.listMore=sizes.caption;
    return sizes;
}
}
int App::pluginSampleHeight(int width) {
    if(!pluginSample)return 0;
    const int pad=p(widgetPadding),wide=std::min(width,p(ui::settingsFrame::sampleWidest));
    return ui::settingsSampleHeight(layoutPluginView(*pluginSample,std::max(0,wide-2*pad),
        sampleMetrics(viewMetrics())).height,pad,p(ui::settingsFrame::sampleTallest));
}
void App::paintPluginSample(HDC dc,const RECT& client) {
    const auto c=palette();
    ui::fill(dc,client,c.card);
    if(!pluginSample)return;
    const int pad=p(widgetPadding);
    RECT face=client;
    face.right=std::min<LONG>(client.right,client.left+p(ui::settingsFrame::sampleWidest));
    ui::widgetSurface(dc,face,p(ui::widgetRadius),c.base,ui::widgetShade(c.base,lightTheme()),c.line,RGB(255,255,255),highContrast());
    const auto layout=layoutPluginView(*pluginSample,std::max(0,static_cast<int>(width(face))-2*pad),
        sampleMetrics(viewMetrics()));
    RECT inner={face.left+pad,face.top+pad,face.right-pad,face.bottom-pad},note=inner;
    const bool cut=ui::settingsSampleCut(layout.height,pad,p(ui::settingsFrame::sampleTallest));
    if(cut){
        note.top=inner.bottom-static_cast<LONG>(ui::textSize(L"あ",smallFont).cy);
        inner.bottom=note.top-p(8);
    }
    const int saved=SaveDC(dc);
    IntersectClipRect(dc,inner.left,inner.top,inner.right,inner.bottom);
    drawViewLayout(dc,layout,{inner.left,inner.top});
    RestoreDC(dc,saved);
    // What is left out is said, as the picture is looked at before the plugin is allowed. Drawn after the parts, so
    // that it is read after them too.
    if(cut)ui::label(dc,L"続きは表示していません",note,smallFont,c.quiet,DT_SINGLELINE|DT_CENTER|DT_NOPREFIX);
}
// A STATIC without SS_NOTIFY, so that the pointer goes through it: nothing in the picture can be pressed.
LRESULT CALLBACK App::pluginSampleSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_GETOBJECT)
        if(const auto answer=app.answerAutomation(hwnd,w,l))return *answer;
    if(msg==WM_PAINT){
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){app.paintPluginSample(output,client);});
        EndPaint(hwnd,&ps);
        return 0;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,pluginSampleSkin,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

// The native cue of an empty field is too faint on a dark one.
LRESULT CALLBACK App::settingsCueSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND&&GetWindowTextLengthW(hwnd)==0)return 1; // The cue covers the whole field.
    if((msg==WM_PAINT||msg==WM_PRINTCLIENT)&&GetWindowTextLengthW(hwnd)==0){
        const auto& app=*reinterpret_cast<App*>(context);
        const auto c=app.palette();
        std::array<wchar_t,64> cue{};
        SendMessageW(hwnd,EM_GETCUEBANNER,reinterpret_cast<WPARAM>(cue.data()),static_cast<LPARAM>(cue.size()));
        PAINTSTRUCT ps{};
        const auto dc=msg==WM_PAINT?BeginPaint(hwnd,&ps):reinterpret_cast<HDC>(w);
        RECT area{};
        GetClientRect(hwnd,&area);
        const auto paint=[&](HDC output){
            const auto face=app.settingsInset(hwnd==app.find?app.settingsPanel():c.card);
            ui::fill(output,area,face);
            // Only its own composition. The boxes share one input context, so a box without the keyboard would
            // take what is composed in another for its own, and be left without its cue.
            if((GetPropW(hwnd,launcherImeActive)||GetFocus()==hwnd)&&composingLauncherText(hwnd))return;
            area.left+=LOWORD(SendMessageW(hwnd,EM_GETMARGINS,0,0))+app.p(2); // The caret stands before it.
            surfaceText(output,cue.data(),area,app.font,ui::readable(c.quiet,c.text,face));
        };
        // WM_PRINTCLIENT has no paint rectangle, so it draws straight into the given DC.
        if(msg==WM_PAINT){bufferedPaint(dc,ps.rcPaint,paint);EndPaint(hwnd,&ps);}
        else paint(dc);
        return 0;
    }
    if(msg==WM_IME_STARTCOMPOSITION||msg==WM_IME_ENDCOMPOSITION)return composeOverCue(hwnd,msg,w,l);
    if(msg==WM_NCDESTROY){RemovePropW(hwnd,launcherImeActive);nameControl(hwnd,{});RemoveWindowSubclass(hwnd,settingsCueSkin,key);}
    return DefSubclassProc(hwnd,msg,w,l);
}

void App::drawMaterialChoice(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const bool chosen=GetPropW(paint.window,L"DesktopExtension.SettingSelected")!=nullptr;
    const bool frost=id==setting+7;
    const int inset=p(8),outerRadius=p(cardCorner());
    ui::card(dc,r,outerRadius,pressed?c.raised:isHover?c.hover:c.card,focused?c.focus:chosen?c.accent:c.line);
    const int top=r.top+inset,bottom=r.bottom-inset-p(22),middle=(r.left+r.right)/2;
    ui::card(dc,{r.left+inset,top,r.right-inset,bottom},outerRadius-inset,
        frost?c.raised:ui::mix(c.raised,c.accent,.18));
    const auto chipColor=frost?ui::mix(c.base,c.raised,.48):ui::mix(c.base,c.card,.48);
    ui::card(dc,{middle-p(31),top+p(6),middle+p(31),top+p(17)},p(6),chipColor,ui::mix(c.line,c.text,frost?.11:.32));
    ui::icon(dc,Glyph::search,symbolAt(middle-p(24),top+p(8),p(7)),c.quiet);
    ui::fill(dc,{middle-p(11),top+p(10),middle+p(19),top+p(10)+1},c.quiet);
    ui::card(dc,{middle-p(31),bottom-p(17),middle+p(31),bottom-p(4)},p(5),chipColor);
    for(int i=0;i<4;++i){
        const int x=middle+p(-23+13*i),y=bottom-p(14);
        ui::card(dc,symbolAt(x,y,p(7)),p(2),i==1?c.accent:ui::mix(c.raised,c.text,.30));
    }
    const RECT label{r.left+inset,bottom+p(4),r.right-inset,r.bottom-inset};
    const int check=p(13);
    if(chosen)ui::icon(dc,Glyph::check,
        symbolAt(label.right-check,label.top+(height(label)-check)/2,check),c.accent);
    surfaceText(dc,caption,{label.left,label.top,label.right-check-p(4),label.bottom},font,tint);
}

void App::drawSettingToggle(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const bool enabled=GetPropW(paint.window,L"DesktopExtension.SettingOn")!=nullptr;
    // The window is larger than the switch: the ring of the focus stands around it.
    const int wide=p(42),tall=p(24),y=(height(r)-tall)/2,x=r.right-p(4)-wide;
    if(focused)ui::card(dc,{x-p(2),y-p(2),x+wide+p(2),y+tall+p(2)},tall/2+p(2),CLR_INVALID,c.focus);
    // 0 is off and 1 is on; it is in between while the knob slides.
    const double at=toggleSlide.start&&paint.id==setting+toggleSlide.id?
        ui::segmentPosition(toggleSlide.from,toggleSlide.to,motionSince(toggleSlide.start)):enabled?1.0:0.0;
    const RECT track{x,y,x+wide,y+tall};
    // A press makes the knob wider, towards the side it will move to.
    const int round=tall-2*p(2),reach=pressed?p(4):0;
    const int knobOff=x+p(2),knobOn=x+wide-p(2)-round-reach;
    const int left=knobOff+static_cast<int>(std::lround(at*(knobOn-knobOff)));
    const RECT knob{left,y+p(2),left+round+reach,y+p(2)+round};
    if(highContrast()){
        ui::card(dc,track,tall/2,at>.5?c.accent:c.base,c.text);
        ui::card(dc,knob,round/2,at>.5?c.base:c.text);
        return;
    }
    const auto face=ui::mix(settingsInset(c.card,lightTheme()?2.6:2.4),lightTheme()?c.accent:ui::strong(c.accent,c.card),at);
    ui::card(dc,track,tall/2,face);
    ui::knob(dc,knob,face);
}

void App::drawSettingsSlider(HDC dc,const RECT& area,RECT track,double share,bool enabled) const {
    const auto c=palette();
    share=std::clamp(share,0.,1.);
    const int middle=(track.top+track.bottom)/2,line=p(5);
    track.top=middle-line/2;track.bottom=track.top+line;
    const int x=track.left+static_cast<int>(std::lround(width(track)*share));
    const auto rest=highContrast()?c.track:settingsInset(c.card,2),filled=highContrast()||lightTheme()?c.accent:ui::strong(c.accent,c.card);
    // It starts and ends with the way of the knob, and is as round there.
    ui::card(dc,track,line/2,rest);
    if(x>track.left)ui::card(dc,{track.left,track.top,x+1,track.bottom},line/2,enabled?filled:ui::mix(rest,filled,.4));
    if(!enabled)return;
    const int size=std::min(p(18),static_cast<int>(height(area)));
    const RECT knob{x-size/2,middle-size/2,x-size/2+size,middle-size/2+size};
    if(highContrast())ui::card(dc,knob,size/2,c.text);
    else{
        ui::knob(dc,knob,c.card);
        if(lightTheme())ui::card(dc,knob,size/2,CLR_INVALID,ui::mix(c.card,c.text,.16));
    }
}

// The sign of a page: white on a tile in the colour of the page, a little lighter where the light falls.
void App::drawSettingsTile(HDC dc,RECT area,int at,int radius,int glyph,std::optional<Glyph> other) const {
    const auto c=palette();
    const auto place=static_cast<size_t>(std::clamp(at,0,static_cast<int>(ui::settingsTints.size())-1));
    const auto tint=ui::settingsTints[place];
    const COLORREF face=RGB(tint.red,tint.green,tint.blue);
    const auto sign=symbolAt(area.left+(width(area)-glyph)/2,area.top+(height(area)-glyph)/2,glyph);
    if(highContrast())ui::card(dc,area,radius,c.text);
    else ui::shadedCard(dc,area,radius,ui::mix(face,RGB(255,255,255),ui::settingsTileTop),face);
    ui::icon(dc,other.value_or(pageGlyphs[place]),sign,highContrast()?c.base:RGB(255,255,255));
}

// The sign of the page beside its title: in the colour of the text, on a plain badge.
void App::drawSettingsHeaderIcon(HDC dc,RECT area,Glyph glyph) const {
    const auto c=palette();
    const auto ground=settingsGround();
    ui::card(dc,area,p(12),highContrast()?c.base:settingsInset(ground,1.0),
        highContrast()?c.line:ui::mix(ground,c.text,.08));
    const int size=std::max(1,MulDiv(width(area),frame::titleGlyph,frame::titleTile));
    ui::icon(dc,glyph,symbolAt(area.left+(width(area)-size)/2,area.top+(height(area)-size)/2,size),c.text);
}

void App::drawSettingsNavButton(const ButtonPaint& paint, bool selected) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const int at=paint.id-nav;
    const bool system=highContrast();
    const int radius=p(ui::rowRadius);
    // Where this row is in the list, to draw its part of the plate, also while the plate is on its way.
    int plate=height(r);
    for(const auto& place:ui::settingsNavPlaces(settingsPageCount(),p(2),p(frame::navRow),p(frame::navGroupGap)))
        if(place.page==at&&GetParent(paint.window)==settingsNav.window)
            plate=static_cast<int>(std::lround(settingsPlate.drawn))-place.top;
    if(GetParent(paint.window)!=settingsNav.window&&selected)plate=0; // The sample of the components window.
    if(!selected&&(paint.hover||paint.pressed))
        ui::card(dc,r,radius,system?c.hover:settingsInset(settingsPanel(),paint.pressed?1.3:.8));
    if(std::abs(plate)<height(r)){
        const RECT shown{r.left,plate,r.right,plate+height(r)};
        if(GetParent(paint.window)==settingsNav.window)drawSettingsPlate(dc,shown);
        else ui::card(dc,shown,radius,ui::mix(settingsPanel(),c.accent,lightTheme()?.14:.2));
    }
    const bool inverted=system&&std::abs(plate)<height(r)/2;
    if(paint.focused){
        // On the highlight of the system the ring has the colour of its text, inside the plate.
        RECT ring=r;
        if(inverted)InflateRect(&ring,-p(2),-p(2));
        ui::card(dc,ring,inverted?ui::innerRadius(radius,p(2)):radius,CLR_INVALID,inverted?GetSysColor(COLOR_HIGHLIGHTTEXT):c.focus);
    }
    // A bare sign in one colour, in the middle of its place before the name. It is quieter on a row at rest.
    const int slot=p(frame::navTile),glyph=p(frame::navGlyph),x=p(7),y=(height(r)-glyph)/2;
    const COLORREF ink=system?inverted?GetSysColor(COLOR_HIGHLIGHTTEXT):c.text:
        paint.disabled?c.quiet:selected||paint.hover||paint.pressed?c.text:
        ui::readable(c.quiet,c.text,settingsPanel(),3.0);
    ui::icon(dc,pageGlyphs[static_cast<size_t>(at)],symbolAt(x+(slot-glyph)/2,y,glyph),ink);
    surfaceText(dc,paint.caption,{x+slot+p(10),0,r.right-p(6),r.bottom},font,
        inverted?GetSysColor(COLOR_HIGHLIGHTTEXT):paint.tint);
}

void App::drawSettingsBodyButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    auto r=paint.rect;
    auto dc=paint.dc;
    const auto& caption=paint.caption;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const bool chosen=GetPropW(paint.window,L"DesktopExtension.SettingSelected")!=nullptr;
    const bool choice=GetPropW(paint.window,settingChoice)!=nullptr;
    if(const auto row=static_cast<HWND>(GetPropW(paint.window,segmentRow))){drawSettingSegment(paint,row);return;}
    const bool open=choice&&paint.window==settingsChoicePopup.anchor,system=highContrast();
    if(choice){
        // The value stands at the end of the row, as plain text does, with the sign for a list beside it. Only
        // the pointer, the focus and the open list show how far the field goes.
        const bool plate=isHover||pressed||open;
        if(plate||focused||system)ui::card(dc,r,p(ui::controlRadius),plate?system?c.hover:settingsInset(c.card,pressed?1.5:1):CLR_INVALID,
            focused?c.focus:system?c.line:CLR_INVALID);
        const int sign=p(18),mark=p(9);
        const RECT box=symbolAt(r.right-p(4)-sign,r.top+(height(r)-sign)/2,sign);
        const auto ground=system?c.base:settingsInset(c.card,plate?2.4:1.4);
        ui::card(dc,box,p(5),ground);
        const int middle=(box.top+box.bottom)/2,at=box.left+(sign-mark)/2;
        const auto ink=ui::readable(c.quiet,c.text,ground);
        ui::icon(dc,Glyph::chevronUp,symbolAt(at,middle-mark+p(1),mark),ink);
        ui::icon(dc,Glyph::chevronDown,symbolAt(at,middle-p(1),mark),ink);
        ui::label(dc,caption,{r.left+p(8),r.top,box.left-p(8),r.bottom},font,tint,
            DT_SINGLELINE|DT_VCENTER|DT_RIGHT|DT_END_ELLIPSIS|DT_NOPREFIX);
        return;
    }
    const auto under=settingsUnder(paint.window);
    if(under!=c.card)paintSettingsUnder(dc,paint.window,r); // On the large card of the store.
    const bool pill=GetPropW(paint.window,settingPill)!=nullptr;
    if(GetPropW(paint.window,settingPrimary)||(pill&&chosen)){
        const auto quiet=system?c.base:settingsInset(under,1.25);
        auto fill=system?GetSysColor(COLOR_HIGHLIGHT):lightTheme()?c.accent:ui::strong(c.accent,under);
        if(!system&&(isHover||pressed))fill=ui::mix(fill,c.text,pressed?.18:.09);
        if(paint.disabled)fill=quiet;
        const auto ink=paint.disabled?system?GetSysColor(COLOR_GRAYTEXT):ui::readable(c.quiet,c.text,quiet):
            system?GetSysColor(COLOR_HIGHLIGHTTEXT):inkOn(fill);
        ui::card(dc,r,height(r)/2,fill,system&&(paint.disabled||!focused)?c.line:CLR_INVALID);
        if(focused){
            // A ring in the colour of the text, inside: the button fills its window.
            RECT ring=r;InflateRect(&ring,-p(2),-p(2));
            ui::card(dc,ring,height(ring)/2,CLR_INVALID,ink);
        }
        ui::label(dc,caption,{r.left+p(8),r.top,r.right-p(8),r.bottom},font,ink,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        return;
    }
    const auto rest=system?c.card:settingsInset(under,1.25);
    const auto face=chosen?ui::mix(rest,c.accent,.16):isHover||pressed?system?c.hover:settingsInset(under,pressed?2.4:1.9):rest;
    ui::card(dc,r,height(r)/2,face,focused?c.focus:system?c.line:CLR_INVALID);
    r.left+=p(8);r.right-=p(8);
    ui::label(dc,caption,r,font,chosen?c.accent:tint,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}
// Each segment draws its part of one track, and the part of the selection that is over it.
void App::drawSettingSegment(const ButtonPaint& paint,HWND row) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const int packed=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(paint.window,segmentPlace)));
    const int index=(packed&0xff)-1,count=packed>>8,w=width(r);
    const int chosen=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(row,segmentChosen)))-1;
    const double at=segmentSlide.start&&segmentSlide.row==row?
        ui::segmentPosition(segmentSlide.from,segmentSlide.to,motionSince(segmentSlide.start)):chosen;
    const int edge=std::max(0,(height(r)-p(ui::controlHeight))/2);
    const RECT track{-index*w,edge,(count-index)*w,r.bottom-edge};
    const int outer=height(track)/2,ring=p(2),round=ui::innerRadius(outer,ring);
    const bool system=highContrast();
    const auto ground=system?c.base:settingsInset(c.card,1.1);
    ui::card(dc,track,outer,ground,system?c.line:CLR_INVALID);
    const RECT inner{ring,track.top+ring,w-ring,track.bottom-ring};
    if(index!=chosen&&(paint.hover||paint.pressed))
        ui::card(dc,inner,round,system?c.hover:settingsInset(ground,paint.pressed?1.4:.8));
    auto ink=index==chosen?c.accent:paint.tint;
    if(chosen>=0){
        // The chosen one lies on the track as a card of its own.
        const int left=static_cast<int>(std::lround((at-index)*w));
        const RECT plate{left+inner.left,inner.top,left+inner.right,inner.bottom};
        const auto face=system||lightTheme()?c.card:ui::mix(ground,c.text,.16);
        if(index==chosen&&!system)ink=ui::readable(c.accent,c.text,face);
        if(!system){
            RECT shade=plate;OffsetRect(&shade,0,1);
            ui::card(dc,shade,round,ui::mix(ground,RGB(0,0,0),lightTheme()?.14:.3));
        }
        ui::card(dc,plate,round,face,system?c.accent:CLR_INVALID);
    }
    if(paint.focused)ui::card(dc,inner,round,CLR_INVALID,c.focus);
    ui::label(dc,paint.caption,inner,font,ink,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}
} // namespace dx
