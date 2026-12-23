#include "app/app.h"
#include "app/tool/settings_choices.h"
#include "luardex_version.h"

namespace dx {
namespace {
constexpr int settingsHeader = 97;
constexpr int settingsScrollRail = 14;
constexpr int settingsFieldHeight = 35;
constexpr int settingsFieldPadding = 10;
constexpr int settingsSearchPadding = 28;
constexpr wchar_t settingsSearchCue[] = L"設定を検索";
constexpr UINT_PTR choiceRevealTimer=1;
constexpr int choiceRevealMs=ui::segmentSlideMs;
constexpr int choiceRowHeight=30;
constexpr int choicePadding=5;
}

struct App::SettingsPageBuilder {
    App& app;
    const HWND body=app.settingsBody.window;

    HWND label(std::wstring_view text,bool muted=false,int id=0) {
        const std::wstring value(text);
        const auto control=app.child(body,L"STATIC",value.c_str(),id,0,0,1,1,SS_LEFT|SS_NOPREFIX);
        if(control)SetWindowSubclass(control,settingLabelSkin,muted?1:0,reinterpret_cast<DWORD_PTR>(&app));
        return control;
    }

    HWND action(std::wstring_view text,int id) {
        const std::wstring value(text);
        return app.button(body,value.c_str(),setting+id,0,0,1);
    }

    void add(int height,SettingsColumns columns,bool grouped,std::initializer_list<HWND> controls) {
        app.settingsRows.push_back({controls,height,columns,grouped});
    }

    void group(const wchar_t* name) {
        add(35,SettingsColumns::single,false,{label(name,true)});
    }

    void note(std::wstring_view value,int height=43) {
        add(height,SettingsColumns::single,true,{label(value,true)});
    }

    void change(const wchar_t* name,const wchar_t* caption,int id) {
        auto control=action(caption,id);
        SetPropW(control,L"DesktopExtension.SettingCommand",reinterpret_cast<HANDLE>(1));
        add(49,SettingsColumns::action,true,{label(name),control});
    }

    void choice(const wchar_t* name,std::wstring_view caption,int id) {
        auto control=action(caption,id);
        SetPropW(control,settingChoice,reinterpret_cast<HANDLE>(1));
        add(49,id==appearanceFontChoice?SettingsColumns::wideAction:SettingsColumns::action,true,{label(name),control});
    }

    void toggle(const wchar_t* name,int id,bool active) {
        const auto caption=std::wstring(name)+(active?L" オン":L" オフ");
        auto control=action(caption,id);
        SetPropW(control,L"DesktopExtension.SettingToggle",reinterpret_cast<HANDLE>(1));
        if(active)SetPropW(control,L"DesktopExtension.SettingOn",reinterpret_cast<HANDLE>(1));
        add(49,SettingsColumns::action,true,{label(name),control});
    }

    HWND edit(const std::wstring& value,int id) {
        return app.child(body,L"EDIT",value.c_str(),setting+id,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    }

    void segments(std::initializer_list<HWND> controls) {
        const auto row=controls.size()?*controls.begin():nullptr;
        int place=0;
        for(const auto control:controls){
            ++place;
            SetPropW(control,segmentRow,row);
            SetPropW(control,segmentPlace,reinterpret_cast<HANDLE>(static_cast<INT_PTR>((controls.size()<<8)|place)));
            if(GetPropW(control,L"DesktopExtension.SettingSelected"))
                SetPropW(row,segmentChosen,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(place)));
        }
        add(48,SettingsColumns::segmented,true,controls);
    }

    HWND selected(const wchar_t* name,int id,bool active) {
        auto control=action(name,id);
        if(active)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        return control;
    }

    void sliderRow(const wchar_t* name,int id,int low,int high,int value,const wchar_t* unit) {
        auto control=app.child(body,TRACKBAR_CLASSW,name,setting+id,0,0,1,1,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(control,sliderSkin,0,reinterpret_cast<DWORD_PTR>(&app));
        nameControl(control,name);
        SendMessageW(control,TBM_SETRANGE,TRUE,MAKELPARAM(low,high));
        SendMessageW(control,TBM_SETPOS,TRUE,value);
        add(48,SettingsColumns::slider,true,{label(name),control,label(std::to_wstring(value)+unit,true,setting+id+10)});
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
        sliderRow(L"アイコンサイズ",launcherIconSetting,28,54,app.cfg.launcherIcon,L" DIP");
        if(window){
            sliderRow(L"ウィンドウの幅",launcherWidthSetting,460,1300,app.cfg.launcherWidth,L" DIP");
            sliderRow(L"ウィンドウの高さ",launcherHeightSetting,365,900,app.cfg.launcherHeight,L" DIP");
        }else note(L"全画面では、ここで選んだ大きさの 1.8 倍でアイコンを並べます。");
        group(L"アプリ一覧の区分");
        if(!window)note(L"全画面では、お気に入りを先頭に、続けてすべてのアプリをページに並べます。");
        else if(app.cfg.launcherOrder)note(L"開いたときの並び順が「名前順」のときだけ、区分に分けて表示します。");
        toggle(L"お気に入り",launcherPinnedSetting,app.cfg.launcherPinned);
        if(window){
            toggle(L"よく使うアプリ",launcherFrequentSetting,app.cfg.launcherFrequent);
            toggle(L"最近使ったアプリ",launcherRecentSetting,app.cfg.launcherRecent);
        }
        toggle(L"すべてのアプリ",launcherAllSetting,app.cfg.launcherAll);
        change(L"アプリを開いた記録",L"消去",launcherForgetSetting);
        group(L"動き");
        toggle(window?L"開閉アニメーション":L"開閉とページ送りのアニメーション",launcherMotionSetting,app.cfg.launcherMotion);
        if(window)toggle(L"滑らかなスクロール",launcherSmoothSetting,app.cfg.launcherSmooth);
        sliderRow(L"アニメーション速度",launcherSpeedSetting,60,160,app.cfg.launcherSpeed,L"%");
        group(L"お気に入り");
        change(L"保存したアプリ",L"一覧を開く",launcherFavoritesSetting);
    }

    void general() {
        group(L"ランチャー");
        change(L"アプリ・ファイル・設定",L"アプリ検索",1);
        change(L"インストール済みアプリ",L"アプリ一覧",2);
        group(L"設定ファイル");
        change(L"現在の設定を保存",L"エクスポート",3);
        change(L"保存済みの設定を読み込む",L"インポート",4);
        change(L"機能と外観",L"初期化する",5);
        group(L"アプリの終了");
        change(L"Luardex",L"終了",30);
    }

    void appearance() {
        group(L"マテリアル");
        add(102,SettingsColumns::equal,false,{selected(L"ガラス",6,app.cfg.glass),selected(L"ソフト半透明",7,!app.cfg.glass)});
        group(L"カラーモード");
        segments({selected(L"ライト",8,!app.cfg.systemTheme&&app.cfg.light),
            selected(L"ダーク",9,!app.cfg.systemTheme&&!app.cfg.light),selected(L"システム",57,app.cfg.systemTheme)});
        group(L"アクセントカラー");
        choice(L"アクセント",accentChoices[app.cfg.tint],appearanceAccentChoice);
        group(L"壁紙連動");
        toggle(L"壁紙からアクセントを取得",58,app.cfg.wallAccent);
        group(L"サイズと形状");
        choice(L"インターフェイス倍率",std::to_wstring(app.cfg.uiScale)+L"%",appearanceScaleChoice);
        sliderRow(L"角丸",60,16,32,app.cfg.corner,L" DIP");
        sliderRow(L"モジュールの余白",61,6,16,app.cfg.spacing,L" DIP");
        sliderRow(L"素材の不透明度",62,75,100,app.cfg.surfaceOpacity,L"%");
        group(L"アニメーション");
        toggle(L"動きを抑制",10,app.cfg.reduceMotion);
        group(L"フォント");
        const std::wstring_view face=app.cfg.face.empty()?std::wstring_view(fontChoices.front()):app.cfg.face;
        choice(L"表示フォント",face,appearanceFontChoice);
    }

    void bar() {
        group(L"配置");
        toggle(L"画面上端の作業領域を確保",11,app.cfg.reserveTop);
        group(L"時計");
        toggle(L"Windows の追加時計を表示",63,app.cfg.showAdditionalClocks);
        group(L"通知領域");
        toggle(L"常駐アプリを表示",64,app.cfg.showTrayApps);
        group(L"モジュール順");
        app.toolList=app.child(body,L"LISTBOX",L"モジュール順",setting+92,0,0,1,1,
            WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
        for(auto id:app.cfg.modules)SendMessageW(app.toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(modules[id-1]));
        add(168,SettingsColumns::single,true,{app.toolList});
        add(48,SettingsColumns::equal,true,{action(L"上へ",12),action(L"下へ",13),action(L"非表示",14),action(L"追加",15)});
    }

    void dock() {
        group(L"表示方法");
        segments({selected(L"重なりで自動非表示",16,!app.cfg.dockAlways),selected(L"常時表示",17,app.cfg.dockAlways)});
        toggle(L"下端のバーを表示",dockIndicatorSetting,app.cfg.dockIndicator);
        note(L"アイコンの右クリックメニューからピン留めを変更できます。");
        group(L"作業領域");
        toggle(L"Dock の表示中は作業領域を確保",65,app.cfg.dockWorkArea);
        note(L"最大化したウィンドウが Dock を避けます。標準タスクバーを隠している間は「自動的に隠す」に切り替えて下端の余白をなくし、終了時に戻します。",50);
    }

    void wallpaper() {
        group(L"壁紙ライブラリ");
        add(48,SettingsColumns::equal,true,{action(L"壁紙を追加",18),action(L"動画を終了",19)});
        app.galleryGrid();
        if(app.galleryButtons.empty())note(L"壁紙を追加すると、ここにサムネイルが表示されます。",68);
        else app.settingsRows.push_back({app.galleryButtons,112,SettingsColumns::gallery,true});
        add(49,SettingsColumns::equal,true,{action(L"前のページ",53),action(L"次のページ",54),action(L"お気に入り",55),action(L"適用",56)});
        group(L"動画再生");
        toggle(L"動画の省電力モード",20,app.cfg.saver);
        note(L"既定では通常作業中と最大化中も再生し、全画面ゲームで停止します。",50);
        change(L"ゲームの判定",L"ルールを保存",21);
        note(L"全画面で停止する実行ファイル名",32);
        app.gameEdit=edit(app.cfg.game,94);
        add(43,SettingsColumns::single,true,{app.gameEdit});
        note(L"全画面でも再生を続ける実行ファイル名",32);
        app.ruleEdit=edit(app.cfg.keepPlaying,95);
        add(43,SettingsColumns::single,true,{app.ruleEdit});
    }

    void widgets() {
        group(L"表示する情報");
        toggle(L"日付・時計",32,app.cfg.clockWidget);
        toggle(L"システム情報",33,app.cfg.statsWidget);
        toggle(L"天気",34,app.cfg.weatherWidget);
        group(L"マテリアルと位置");
        toggle(L"背景透過型",35,app.cfg.widgetTransparent);
        segments({selected(L"左下",36,app.cfg.widgetCorner==0),selected(L"右下",37,app.cfg.widgetCorner==1),
            selected(L"左上",38,app.cfg.widgetCorner==2),selected(L"右上",39,app.cfg.widgetCorner==3)});
        add(48,SettingsColumns::equal,true,{label(L"不透明度 "+std::to_wstring(app.cfg.widgetOpacity)+L"%"),action(L"下げる",40),action(L"上げる",41)});
    }

    void media() {
        group(L"トップバー");
        toggle(L"メディア情報を表示",22,app.cfg.showMedia);
        note(L"Windows のシステムメディア制御に対応するアプリの再生情報を表示します。",52);
    }

    void notifications() {
        group(L"通知センター");
        toggle(L"Windows の通知と連携",23,app.cfg.notificationAccess);
        toggle(L"トップバーに通知を表示",31,app.cfg.showNotifications);
        change(L"標準の通知・バナー",L"Windows 設定",24);
        group(L"履歴");
        toggle(L"永続履歴を保存",46,app.cfg.persistNotices);
        note(L"保存した通知履歴は、この Windows ユーザーで復号できる形式で暗号化します。",52);
    }

    void weather() {
        group(L"予報地点");
        note(L"市区町村を入力すると、Open-Meteo で検索します。",41);
        app.cityEdit=edit(app.cfg.city,96);
        add(49,SettingsColumns::action,true,{app.cityEdit,action(L"保存して更新",42)});
        note(app.forecast.current.empty()?(app.forecast.busy?L"取得中":L"現在の天気は未取得"):app.forecast.place+L"  "+app.forecast.current);
        if(!app.forecast.updated.empty())note((app.forecast.stale?L"前回の取得  ":L"観測時刻  ")+app.forecast.updated);
        group(L"表示と出典");
        toggle(L"トップバーに表示",43,app.cfg.weatherBar);
        toggle(L"ウィジェットに表示",34,app.cfg.weatherWidget);
        add(48,SettingsColumns::equal,true,{action(L"Open-Meteo",44),action(L"データライセンス",45)});
    }

    void monitor() {
        group(L"システム情報");
        toggle(L"CPU と RAM をトップバーに表示",25,app.cfg.showMetrics);
        note(L"CPU とメモリの使用率は Windows から取得します。");
    }

    void shortcuts() {
        group(L"キーボード操作");
        note(L"アプリ検索　　Ctrl + Alt + Space");
        note(L"アプリ一覧　　矢印で移動、Enter で開く、Ctrl + F で検索、Esc で戻る・閉じる");
        note(L"タスクバー復旧　　Ctrl + Alt + Shift + F12");
        note(L"タスクバーを隠す　　Ctrl + Alt + Shift + F11");
    }

    void performance() {
        group(L"動画壁紙");
        toggle(L"動画の省電力モード",20,app.cfg.saver);
        note(L"停止中はフレーム転送を止めます。省電力モードでは最大化中も停止します。",56);
    }

    void recovery() {
        group(L"標準タスクバー");
        add(49,SettingsColumns::equal,true,{action(L"一時表示",26),action(L"隠す",27)});
        toggle(L"起動時に標準タスクバーを隠す",28,app.cfg.hideTaskbar);
        app.restoreNote=app.trayRestore.status();
        if(app.restoreNote!=TaskbarRestore::Status::none){
            note(app.trayRestore.waitingForSpace?L"タスクバー表示済み。作業領域の復旧を確認できません。":
                L"タスクバーの表示を確認できません。",50);
            note(app.trayRestore.remaining?L"復旧を再試行しています。":L"「一時表示」で復旧を再試行してください。");
        }
        note(L"緊急復旧　　Ctrl + Alt + Shift + F12");
        group(L"診断");
        change(L"ログと設定の保存先",L"フォルダーを開く",29);
    }

    void debug() {
        group(L"確認用ウィンドウ");
        note(L"設定とは別のウィンドウで開きます。",32);
        change(L"アニメーション確認",L"開く",debugAnimationSetting);
        change(L"UI コンポーネント",L"開く",debugComponentsSetting);
        change(L"プラグインの画面部品",L"開く",debugViewsSetting);
        change(L"見た目エディタ",L"開く",debugAppearanceSetting);
        group(L"デバッグメニュー");
        note(L"開発プロファイルでだけ表示されます。設定ウィンドウでもう一度コナミコマンドを入力しても非表示に戻せます。",50);
        change(L"トップバーのボタンとこのページ",L"非表示にする",debugHideSetting);
    }

    void about() {
        group(L"バージョン");
        note(L"Luardex v" LUARDEX_VERSION_WIDE);
        note(L"Windows 11 x64");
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
            note(L"この版は自動で更新できません。インストーラーで入れた版で使えます。");
            change(L"配布ページ",L"開く",updatePageSetting);
            return;
        }
        const auto preferences=update::loadPreferences(dataPath());
        note(L"最新の版 "+(report.latest.empty()?std::wstring(L"未確認"):L"v"+report.latest)+
            L"\n最終確認 "+checkedTime(report.checkedAt));
        add(56,SettingsColumns::single,true,{label(app.updateProgressText(report),true,setting+updateProgressLabel)});
        const auto installedVersion=update::parseVersion(LUARDEX_VERSION_WIDE);
        const auto latest=update::parseVersion(report.latest);
        const bool newer=installedVersion&&latest&&update::compareVersions(*latest,*installedVersion)>0;
        if(running){
            if(report.state==State::downloading||report.state==State::checking)
                change(L"実行中の処理",L"キャンセル",updateCancelSetting);
        }else{
            change(L"更新の確認",report.state==State::failed?L"再試行":L"確認する",updateCheckSetting);
            if(newer&&report.installable){
                if(report.state==State::ready)change(L"Luardex を終了して適用",L"適用する",updateApplySetting);
                else change(L"新しい版の取得",L"ダウンロード",updateDownloadSetting);
            }
            const auto previous=app.installedPreviousVersion();
            if(!previous.empty())change((L"v"+previous+L" に戻す").c_str(),L"戻す",updateRollbackSetting);
        }
        change(L"配布ページ",L"開く",updatePageSetting);
        if(!report.notes.empty()){
            group(L"リリースノート");
            releaseNotes(report.notes);
        }
        group(L"更新の設定");
        choice(L"更新チャンネル",updateChannelName(static_cast<int>(preferences.channel)),updateChannelChoice);
        toggle(L"起動時に更新を確認",updateStartupSetting,preferences.checkAtStartup);
        toggle(L"見つけた版を自動でダウンロード",updateAutoSetting,preferences.autoDownload);
        toggle(L"新しい版を通知",updateNotifySetting,preferences.notify);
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
        if(at<notes.size()){shown+=L"\n…";++lines;}
        note(shown,18+17*lines);
    }

    void pluginSettings(const PluginManifest& manifest) {
        const auto current=loadPluginValues(dataPath(),manifest);
        if(current.recovered)note(L"設定の一部を既定値またはバックアップから復旧しました。",44);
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
            if(std::holds_alternative<bool>(value)||field.type==PluginField::Type::choice){
                const bool boolean=std::holds_alternative<bool>(value);
                const auto options=boolean?std::vector<std::wstring>{L"false",L"true"}:field.choices;
                const auto selected=boolean?(std::get<bool>(value)?L"true":L"false"):std::get<std::wstring>(value);
                input=app.child(body,L"COMBOBOX",L"",setting+id,0,0,1,1,WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWNLIST);
                for(const auto& option:options){
                    const auto index=SendMessageW(input,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(option.c_str()));
                    if(index>=0&&option==selected)SendMessageW(input,CB_SETCURSEL,index,0);
                }
            }else if(const auto valueText=std::get_if<std::wstring>(&value)){
                input=edit(*valueText,id);
                SendMessageW(input,EM_SETLIMITTEXT,field.maxLength,0);
            }else{
                wchar_t numberText[64]{};
                swprintf_s(numberText,L"%.17g",std::get<double>(value));
                input=edit(numberText,id);
                SendMessageW(input,EM_SETLIMITTEXT,48,0);
            }
            add(49,SettingsColumns::action,true,{caption,input});
        }
        add(49,SettingsColumns::equal,true,{action(L"保存",pluginSave),action(L"戻る",pluginCloseEditor)});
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
            change(widget.name.c_str(),L"ウィジェットの設定",pluginWidgetEdit+row);
            return;
        }
        winrt::Windows::Data::Json::JsonObject stored;
        if(!winrt::Windows::Data::Json::JsonObject::TryParse(placed->settings,stored))stored={};
        settingsFields(*widget.settings,pluginValuesFrom(*widget.settings,stored));
    }

    void plugins() {
        group(L"プラグイン");
        note(L"プラグインは、あなたの権限で動く別のプログラムです。信頼できるものだけを有効にしてください。",50);
        app.pluginRows.clear();
        app.pluginWidgetRows.clear();
        if(app.safe){
            note(L"セーフモードではプラグインを起動しません。",32);
            return;
        }
        const auto folder=pluginFolder();
        const auto found=folder.empty()?std::vector<PluginManifestResult>{}:discoverPlugins(folder);
        const auto running=app.plugins?app.plugins->status():std::vector<PluginStatus>{};
        const auto installed=[&](const std::wstring& id){
            return std::any_of(found.begin(),found.end(),
                [&](const PluginManifestResult& result){return result.manifest&&result.manifest->id==id;});
        };
        const auto matches=[&](const std::wstring& name,const std::wstring& id){
            return app.pluginFilter.empty()||matchesSearch(name,app.pluginFilter)||matchesSearch(id,app.pluginFilter);
        };
        if(!found.empty()||!app.pluginFilter.empty()){
            const auto field=app.pluginFilterEdit=edit(app.pluginFilter,pluginFilterField);
            SendMessageW(field,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"名前か ID の一部"));
            add(49,SettingsColumns::action,true,{field,action(L"絞り込む",pluginFilterApply)});
        }
        const auto row=[&](const std::wstring& name,const std::wstring& id,const PluginManifest* manifest=nullptr){
            if(app.pluginRows.size()>=static_cast<size_t>(pluginListLimit))return;
            const bool on=std::find(app.cfg.plugins.begin(),app.cfg.plugins.end(),id)!=app.cfg.plugins.end();
            std::wstring state=L"無効";
            bool stopped=false; // By the user, with the button below.
            if(const auto unmet=manifest?pluginUnmetRequirement(*manifest):std::wstring{};!unmet.empty())state+=L": "+unmet;
            if(on){
                state=L"起動中";
                for(const auto& plugin:running){
                    if(plugin.id!=id)continue;
                    if(plugin.state==PluginState::running)state=L"実行中";
                    if(plugin.state==PluginState::idle)state=L"待機中（操作すると起動します）";
                    stopped=plugin.state==PluginState::failed&&plugin.phase==pluginStoppedPhase;
                    if(plugin.state==PluginState::failed)
                        state=stopped?L"停止中（再起動で再開します）":L"停止しました: "+plugin.error;
                }
            }
            toggle(name.c_str(),pluginToggle+static_cast<int>(app.pluginRows.size()),on);
            const int number=static_cast<int>(app.pluginRows.size());
            const int editId=pluginEdit+number;
            app.pluginRows.push_back(id);
            note(state+L"\n"+id,52);
            if(on&&app.plugins){
                std::wstring figures;
                for(const auto& usage:app.plugins->usage())if(usage.id==id)figures=describePluginUsage(usage);
                add(52,SettingsColumns::single,true,{label(figures,true,setting+pluginUsageText+number)});
                if(stopped)change(L"対象のプラグイン",L"再起動",pluginRestart+number);
                else add(49,SettingsColumns::equal,true,{action(L"停止",pluginStop+number),action(L"再起動",pluginRestart+number)});
                // Measured only while this page is shown; the timer ends both when it is not.
                app.plugins->setMonitoring(true);
                SetTimer(app.bar,pluginUsageTimer,1000,nullptr);
            }
            if(manifest&&manifest->settings){
                if(app.pluginEditId==id&&app.pluginEditWidget.empty())pluginSettings(*manifest);
                else change(name.c_str(),L"個別設定",editId);
            }
            if(on&&manifest)for(const auto& widget:manifest->widgets)pluginWidget(id,widget);
            // One that is on has to be turned off first: its files are in use.
            if(!on&&manifest)change(L"導入したファイル",L"削除",pluginRemove+number);
        };
        for(const auto& result:found)
            if(result.manifest&&matches(result.manifest->name,result.manifest->id))
                row(result.manifest->name+L" "+result.manifest->version,result.manifest->id,&*result.manifest);
        // Turned on but no longer there: listed so that it can be turned off.
        for(const auto& id:app.cfg.plugins)if(!installed(id)&&matches(id,id))row(id,id);
        const bool none=app.pluginRows.empty();
        if(!app.deskWidgets.empty())change(L"ウィジェットの位置と大きさ",L"配置を編集",pluginWidgetArrange);
        for(const auto& result:found)
            if(!result.manifest)note(result.folder.filename().wstring()+L"\n"+result.error,52);
        if(found.empty())note(L"まだありません。パッケージから追加するか、1 つのプラグインを 1 つのフォルダーにして置いてください。",50);
        else if(none&&!app.pluginFilter.empty())note(L"一致するプラグインはありません。",32);
        group(L"追加と削除");
        change(L"パッケージ（.luardex-plugin）",L"追加",pluginAdd);
        note(L"削除と入れ替えは、そのプラグインを無効にしてから行います。",32);
        group(L"置き場所");
        change(L"プラグインのフォルダー",L"フォルダーを開く",pluginOpenFolder);
        change(L"一覧の更新",L"再読み込み",pluginReload);
        change(L"停止したプラグイン",L"再試行",pluginRetry);
    }
};

void App::buildSettings() {
    const auto makePane=[&](const wchar_t* title) {
        return CreateWindowExW(WS_EX_CONTROLPARENT,settingsPaneClass,title,
            WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
    };
    settingsNav.window=makePane(L"カテゴリー");
    settingsBody.window=makePane(L"設定ページ");
    if(!settingsBody.window||!settingsNav.window)return;
    if(page!=settingsBuiltPage)settingsBody.scroll=0;
    // Leaving the page drops an open plugin editor: the page is not refreshed while one is open.
    if(page!=pluginsPage){
        pluginEditId.clear();
        pluginFilter.clear();
    }
    if(pluginEditId.empty())pluginEditWidget.clear();
    settingsBuiltPage=page;
    settingsRows.clear();settingsLinks.clear();pluginFilterEdit=nullptr;
    find=child(tool,L"EDIT",L"",setting+90,40,55,145,30,WS_TABSTOP|ES_AUTOHSCROLL);
    toolChildren.push_back(find);
    SendMessageW(find,EM_SETCUEBANNER,FALSE,reinterpret_cast<LPARAM>(settingsSearchCue));
    // Zero margins keep typed text aligned with the custom-drawn cue.
    SendMessageW(find,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(0,0));
    if(find)SetWindowSubclass(find,settingsSearchSkin,0,reinterpret_cast<DWORD_PTR>(this));
    nameControl(find,settingsSearchCue);
    // A page left when the debug menu was hidden in another way falls back to the first.
    if(page>=settingsPageCount())page=0;
    for(int i=0;i<settingsPageCount();++i)
        settingsLinks.push_back(button(settingsNav.window,pages[static_cast<size_t>(i)],nav+i,0,0,1));

    SettingsPageBuilder builder{*this};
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
    layoutSettings();
}

void App::layoutSettings() {
    if(!tool||!settingsBody.window||!settingsNav.window||settingsLayout)return;
    settingsLayout=true;
    RECT toolArea{};GetClientRect(tool,&toolArea);
    const int sidebar=p(settingsSidebar), header=p(settingsHeader);
    // While buildTool() replaces the page nothing may paint early: a list would draw its frame at once.
    const UINT redraw=settingsBuilding?SWP_NOREDRAW:0;
    auto move=[redraw](HWND control,int x,int y,int w,int h) {
        if(!control)return;
        const RECT next{x,y,x+std::max(1,w),y+std::max(1,h)};
        RECT previous{};GetWindowRect(control,&previous);
        MapWindowPoints(HWND_DESKTOP,GetParent(control),reinterpret_cast<POINT*>(&previous),2);
        // Copying old pixels while siblings move one by one picks up another control's image.
        if(!EqualRect(&previous,&next))SetWindowPos(control,nullptr,x,y,width(next),height(next),
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|redraw);
    };
    move(GetDlgItem(tool,setting+98),toolArea.right-p(45),p(11),p(32),p(32));
    // Keep the native EDIT one line tall and draw its padded frame in the parent.
    int lineHeight=p(20);
    if(const auto dc=GetDC(tool)){
        const auto previous=SelectObject(dc,font);
        TEXTMETRICW text{};
        if(GetTextMetricsW(dc,&text)&&text.tmHeight)lineHeight=text.tmHeight;
        SelectObject(dc,previous);
        ReleaseDC(tool,dc);
    }
    const auto moveEdit=[&](HWND control,int x,int top,int w,int leftPadding) {
        move(control,x+leftPadding,top+(p(settingsFieldHeight)-lineHeight)/2,
            w-leftPadding-p(settingsFieldPadding),lineHeight);
    };
    moveEdit(find,p(12),p(50),sidebar-p(11)-p(12),p(settingsSearchPadding));
    // Leave the window's native resize grips outside both clipped viewports.
    const int grip=p(7);
    move(settingsNav.window,grip,header,sidebar-grip,toolArea.bottom-header-p(15));
    move(settingsBody.window,sidebar+1,header,toolArea.right-sidebar-grip-1,toolArea.bottom-header-p(13));
    RECT navArea{},mainArea{};
    GetClientRect(settingsNav.window,&navArea);GetClientRect(settingsBody.window,&mainArea);
    auto& navigation=settingsNav;
    auto& main=settingsBody;
    const auto clampScroll=[](SettingsPane& pane,int viewport) {
        const int limit=std::max(0,pane.extent-viewport);
        pane.scroll=std::clamp(pane.scroll,0,limit);
        if(pane.motion.target>limit)pane.motion={};
    };
    navigation.extent=p(12)+static_cast<int>(settingsLinks.size())*p(35);
    clampScroll(navigation,height(navArea));
    for(size_t i=0;i<settingsLinks.size();++i)
        move(settingsLinks[i],p(9)-grip,p(4)+static_cast<int>(i)*p(35)-navigation.scroll,sidebar-p(23),p(33));

    const int left=p(22), content=std::max(p(200),width(mainArea)-left*2-p(settingsScrollRail));
    const ui::SettingsRowMetrics rowMetrics{p(102),p(150),p(420),p(8),p(5),p(9),p(4),p(8),p(102),p(210),p(57),
        p(settingsFieldHeight)};
    const auto layoutRow=[&](const SettingsRow& row) {
        return ui::measureSettingsRow(row.columns,static_cast<int>(row.controls.size()),
            row.grouped,content,p(row.height),rowMetrics);
    };
    main.extent=p(26);
    for(const auto& row:settingsRows)main.extent+=layoutRow(row).height();
    clampScroll(main,height(mainArea));
    main.sections.clear();main.rules.clear();
    int y=p(4)-main.scroll;
    bool inSection=false;
    for(const auto& row:settingsRows) {
        const auto layout=layoutRow(row);
        const int totalHeight=layout.height();
        if(row.grouped) {
            if(!inSection)main.sections.push_back({left,y,left+content,y+totalHeight});
            else{
                main.sections.back().bottom=y+totalHeight;
                main.rules.push_back({left+p(13),y,left+content-p(13),y+1});
            }
        }
        inSection=row.grouped;
        for(size_t i=0;i<row.controls.size();++i) {
            const auto control=row.controls[i];
            const bool framed=control==gameEdit||control==ruleEdit||control==cityEdit||control==pluginFilterEdit;
            const auto cell=ui::settingsCell(layout,static_cast<int>(i),framed,rowMetrics);
            if(framed)moveEdit(control,left+cell.x,y+cell.y,cell.width,p(settingsFieldPadding));
            else move(control,left+cell.x,y+cell.y,cell.width,cell.height);
        }
        y+=totalHeight;
    }
    settingsLayout=false;
    layoutSettingChoices();
    // Invalidating only a WS_CLIPCHILDREN pane would leave its controls unpainted.
    // Paint now: queued mouse input would otherwise delay WM_PAINT while the thumb is dragged.
    // While buildTool() replaces the page, it paints the whole window afterwards instead.
    for(const auto pane:{settingsBody.window,settingsNav.window})
        RedrawWindow(pane,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|(settingsBuilding?0:RDW_UPDATENOW));
    // The list is a sibling of the viewport. Repaint its frame and list after the rows move.
    if(settingsChoicePopup.window)
        RedrawWindow(settingsChoicePopup.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

RECT App::settingsEditFrame(HWND edit) const {
    RECT frame{};
    GetWindowRect(edit,&frame);
    MapWindowPoints(HWND_DESKTOP,GetParent(edit),reinterpret_cast<POINT*>(&frame),2);
    frame.left-=p(edit==find?settingsSearchPadding:settingsFieldPadding);
    frame.right+=p(settingsFieldPadding);
    frame.top-=(p(settingsFieldHeight)-height(frame))/2;
    frame.bottom=frame.top+p(settingsFieldHeight);
    return frame;
}

void App::drawSettingsEdit(HDC dc,HWND edit,const ui::Theme& c) const {
    if(!edit)return;
    const auto frame=settingsEditFrame(edit);
    ui::card(dc,frame,p(8),c.base,GetFocus()==edit?c.focus:c.line);
    if(edit==find)
        ui::icon(dc,Glyph::search,symbolAt(frame.left+p(8),frame.top+(height(frame)-p(15))/2,p(15)),c.quiet);
}

bool App::focusSettingsEditAt(HWND parent,POINT point) const {
    for(auto edit:{find,gameEdit,ruleEdit,cityEdit,pluginFilterEdit}){
        if(!edit||GetParent(edit)!=parent)continue;
        const auto frame=settingsEditFrame(edit);
        if(PtInRect(&frame,point)){SetFocus(edit);return true;}
    }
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
    if(!moved){layoutSettings();return;}

    for(auto& section:pane.sections)OffsetRect(&section,0,dy);
    for(auto& rule:pane.rules)OffsetRect(&rule,0,dy);
    if(pane.window==settingsBody.window)layoutSettingChoices();
    RedrawWindow(pane.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|RDW_UPDATENOW);
    if(pane.window==settingsBody.window&&settingsChoicePopup.window)
        RedrawWindow(settingsChoicePopup.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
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
    const auto face=settingFieldFace(bounds,p(settingFieldWidth(GetDlgCtrlID(popup.anchor)-setting)),p(5));
    const int margin=p(3),padding=p(choicePadding);
    const ui::SettingsCell viewport{margin,margin,width(pane)-p(settingsScrollRail)-2*margin,height(pane)-2*margin};
    const ui::SettingsCell anchor{face.left,face.top,width(face),height(face)};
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
    if(const auto outline=ui::SurfaceShape{w,h,p(9)}.region()){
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
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(hwnd,&ps);
        RECT rect{};GetClientRect(hwnd,&rect);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            ui::fill(out,rect,c.card);
            ui::card(out,rect,app.p(9),c.card,c.line);
        });
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_TIMER:
        if(w==choiceRevealTimer&&popup.window==hwnd){app.revealSettingChoices();return 0;}
        break;
    case WM_CTLCOLORLISTBOX:
        SetBkColor(reinterpret_cast<HDC>(w),c.card);
        SetTextColor(reinterpret_cast<HDC>(w),c.text);
        return reinterpret_cast<LRESULT>(app.cardBrush);
    case WM_DRAWITEM:{
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if(item.hwndItem!=popup.list||item.itemID>=popup.options.size())break;
        const int index=static_cast<int>(item.itemID);
        const bool checked=index==popup.selected;
        const bool active=(item.itemState&ODS_SELECTED)!=0;
        auto row=item.rcItem;
        ui::fill(item.hDC,row,c.card);
        InflateRect(&row,0,-app.p(1));
        if(checked||active||index==popup.hovered){
            const auto fill=checked?ui::mix(c.hover,c.accent,.14):c.hover;
            ui::card(item.hDC,row,app.p(6),fill,active&&(item.itemState&ODS_FOCUS)?c.focus:CLR_INVALID);
        }
        const int size=app.p(13);
        // The load row is an action, so it reads like one instead of like a face.
        const bool action=popup.options[index].value==loadFontsOption&&
            GetDlgCtrlID(popup.anchor)-setting==appearanceFontChoice;
        if(checked||action)ui::icon(item.hDC,action?Glyph::chevron:Glyph::check,
            symbolAt(row.right-app.p(20),row.top+(height(row)-size)/2,size),action?c.quiet:c.accent);
        surfaceText(item.hDC,popup.options[index].label,
            {row.left+app.p(7),row.top,row.right-app.p(23),row.bottom},app.smallFont,action?c.accent:c.text);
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
    auto* pane=parent==settingsNav.window?&settingsNav:parent==settingsBody.window?&settingsBody:nullptr;
    if(!pane||!pane->window)return;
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
            const auto background=window==settingsNav.window?c.sidebar:c.base;
            ui::fill(output,client,background);
            for(const auto& section:pane.sections)if(RectVisible(output,&section))ui::card(output,section,p(11),c.card);
            for(const auto& line:pane.rules)if(RectVisible(output,&line))ui::fill(output,line,c.line);
            if(window==settingsBody.window)
                for(auto edit:{gameEdit,ruleEdit,cityEdit,pluginFilterEdit})drawSettingsEdit(output,edit,c);
            auto track=settingsScrollTrack(pane);
            if(!IsRectEmpty(&track)){
                InflateRect(&track,-p(4),0);
                const auto thumb=settingsThumb(pane,track);
                const bool dragging=pane.dragOffset>=0;
                ui::card(output,track,width(track)/2,ui::mix(background,c.line,.75));
                ui::card(output,thumb,width(thumb)/2,dragging?c.accent:
                    ui::mix(background,c.quiet,pane.scrollHover?.82:.62));
            }
        });
        EndPaint(window,&ps);
        return 0;
    }
    if(message==WM_COMMAND||message==WM_NOTIFY||message==WM_HSCROLL||message==WM_DRAWITEM||message==WM_MEASUREITEM) {
        if(message==WM_COMMAND&&(HIWORD(w)==BN_SETFOCUS||HIWORD(w)==EN_SETFOCUS))
            ensureSettingVisible(reinterpret_cast<HWND>(l));
        return SendMessageW(tool,message,w,l);
    }
    if(message==WM_CTLCOLOREDIT)return SendMessageW(tool,message,w,l);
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

LRESULT CALLBACK App::settingLabelSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_GETOBJECT)
        if(const auto answer=reinterpret_cast<App*>(context)->answerAutomation(hwnd,w,l))return *answer;
    if(msg==WM_PAINT){
        auto& app=*reinterpret_cast<App*>(context);
        auto& pane=app.settingsBody;
        const auto& c=app.palette();
        PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        POINT origin{};MapWindowPoints(hwnd,pane.window,&origin,1);
        const bool grouped=std::any_of(pane.sections.begin(),pane.sections.end(),[&](const RECT& group){return PtInRect(&group,origin)!=FALSE;});
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            ui::fill(output,client,grouped?c.card:c.base);
            auto area=client;
            area.left+=app.p(5);area.right-=app.p(3);
            const auto text=windowText(hwnd);
            const HFONT font=key?app.smallFont:app.font;
            const int measured=ui::textSize(text,font,std::max(1,width(area))).cy;
            if(measured<=app.p(25))surfaceText(output,text,area,font,key?c.quiet:c.text);
            else{
                area.top+=std::max(0,(height(area)-measured)/2);
                ui::label(output,text,area,font,key?c.quiet:c.text,DT_WORDBREAK|DT_END_ELLIPSIS);
            }
        });
        EndPaint(hwnd,&ps);
        return 0;
    }
    if(msg==WM_SETTEXT&&IsWindowVisible(hwnd)){
        // The native STATIC normally repaints outside WM_PAINT after setting text.
        SendMessageW(hwnd,WM_SETREDRAW,FALSE,0);
        const auto result=DefSubclassProc(hwnd,msg,w,l);
        SendMessageW(hwnd,WM_SETREDRAW,TRUE,0);
        InvalidateRect(hwnd,nullptr,FALSE);
        return result;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,settingLabelSkin,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

LRESULT CALLBACK App::settingsSearchSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if((msg==WM_PAINT||msg==WM_PRINTCLIENT)&&GetFocus()!=hwnd&&GetWindowTextLengthW(hwnd)==0){
        const auto& app=*reinterpret_cast<App*>(context);
        const auto c=app.palette();
        PAINTSTRUCT ps{};
        const auto dc=msg==WM_PAINT?BeginPaint(hwnd,&ps):reinterpret_cast<HDC>(w);
        RECT area{};
        GetClientRect(hwnd,&area);
        const auto paint=[&](HDC output){
            ui::fill(output,area,c.base);
            surfaceText(output,settingsSearchCue,area,app.font,c.quiet);
        };
        // WM_PRINTCLIENT has no paint rectangle, so it draws straight into the given DC.
        if(msg==WM_PAINT){bufferedPaint(dc,ps.rcPaint,paint);EndPaint(hwnd,&ps);}
        else paint(dc);
        return 0;
    }
    if(msg==WM_NCDESTROY){nameControl(hwnd,{});RemoveWindowSubclass(hwnd,settingsSearchSkin,key);}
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
    const int y=(height(r)-p(21))/2,x=r.right-p(51);
    RECT toggleSpace{x-p(7),y-p(6),r.right-p(4),y+p(27)};
    if(pressed||focused)ui::card(dc,toggleSpace,p(8),pressed?c.raised:CLR_INVALID,focused?c.focus:CLR_INVALID);
    // 0 is off and 1 is on; it is in between while the knob slides.
    const double at=toggleSlide.start&&paint.id==setting+toggleSlide.id?
        ui::segmentPosition(toggleSlide.from,toggleSlide.to,motionSince(toggleSlide.start)):enabled?1.0:0.0;
    const auto onKnob=lightTheme()?c.card:c.base;
    ui::card(dc,{x,y,x+p(38),y+p(21)},p(11),ui::mix(c.track,c.accent,at));
    // Each end is rounded on its own, as it was before the slide, so a still toggle is unchanged at any scale.
    const int knobOff=x+p(3),knobOn=x+p(19);
    const int knob=knobOff+static_cast<int>(std::lround(at*(knobOn-knobOff)));
    ui::card(dc,symbolAt(knob,y+p(3),p(15)),p(8),ui::mix(c.card,onKnob,at));
}

void App::drawSettingsNavButton(const ButtonPaint& paint, bool selected) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    const auto& cardBox=paint.cardBox;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    if(selected||isHover||pressed||focused)
        ui::card(dc,cardBox,p(7),selected?ui::mix(c.hover,c.accent,.10):pressed?c.raised:CLR_INVALID,focused?c.focus:CLR_INVALID);
    ui::icon(dc,pageGlyphs[id-nav],symbolAt(p(12),(height(r)-p(17))/2,p(17)),selected?c.accent:c.quiet);
    surfaceText(dc,caption,{p(40),0,r.right-p(7),r.bottom},font,tint);
}

void App::drawSettingsBodyButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    auto r=paint.rect;
    auto dc=paint.dc;
    const auto& caption=paint.caption;
    const auto& cardBox=paint.cardBox;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const bool chosen=GetPropW(paint.window,L"DesktopExtension.SettingSelected")!=nullptr;
    const bool command=GetPropW(paint.window,L"DesktopExtension.SettingCommand")!=nullptr;
    const bool choice=GetPropW(paint.window,settingChoice)!=nullptr;
    if(const auto row=static_cast<HWND>(GetPropW(paint.window,segmentRow))){drawSettingSegment(paint,row);return;}
    if(command||choice){
        const auto face=settingFieldFace(r,p(settingFieldWidth(paint.id-setting)),p(5));
        const bool open=paint.window==settingsChoicePopup.anchor;
        ui::card(dc,face,p(7),isHover||pressed||open?c.hover:c.raised,focused||open?c.focus:CLR_INVALID);
        surfaceText(dc,caption,{face.left+p(10),face.top,face.right-p(23),face.bottom},smallFont,tint);
        const auto glyph=choice?(open?Glyph::chevronUp:Glyph::chevronDown):Glyph::chevron;
        const int size=p(choice?14:13);
        ui::icon(dc,glyph,symbolAt(face.right-p(19),(height(r)-size)/2,size),c.quiet);
        return;
    }
    if(chosen||isHover||pressed||focused)
        ui::card(dc,cardBox,p(7),chosen?ui::mix(c.raised,c.accent,.10):pressed?c.raised:CLR_INVALID,focused?c.focus:CLR_INVALID);
    r.left+=p(7);r.right-=p(7);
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
    const RECT track{-index*w,p(4),(count-index)*w,r.bottom-p(4)};
    ui::card(dc,track,p(10),c.base,c.line);
    const RECT inner{p(3),track.top+p(3),w-p(3),track.bottom-p(3)};
    if(index!=chosen&&(paint.hover||paint.pressed))ui::card(dc,inner,p(7),paint.pressed?c.raised:c.hover);
    if(chosen>=0){
        const int left=static_cast<int>(std::lround((at-index)*w));
        ui::card(dc,{left+inner.left,inner.top,left+inner.right,inner.bottom},p(7),
            lightTheme()?c.card:ui::mix(c.raised,c.accent,.14),ui::mix(c.line,c.accent,.55));
    }
    if(paint.focused)ui::card(dc,inner,p(7),CLR_INVALID,c.focus);
    ui::label(dc,paint.caption,inner,font,index==chosen?c.accent:paint.tint,
        DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}
} // namespace dx
