# 実装の構成と担当分担

現行の設計判断、設定スキーマ、描画仕様は [設計](design.md) と [alpha.4 の描画とレイアウト](design/alpha4-rendering.md) を参照してください。

## モジュールと依存関係

| 範囲 | 主な実装ファイル | 依存する状態・処理 | 担当案 |
| --- | --- | --- | --- |
| App Core | [app.h](../src/app/app.h)、[main.cpp](../src/app/main.cpp)、[app_lifecycle.cpp](../src/app/app_lifecycle.cpp)、[app_messages.cpp](../src/app/app_messages.cpp)、[common.h](../src/core/common.h) | 起動引数、単一インスタンス、ウィンドウの所有と終了、Windows メッセージ、設定とサービスの接続 | 共通 |
| トップバー・メディア・コントロールセンター | [bar.cpp](../src/app/bar/bar.cpp)、[dropdown.cpp](../src/app/panels/dropdown.cpp)、[media.cpp](../src/app/panels/media.cpp)、[media_wave.cpp](../src/app/panels/media_wave.cpp)、[panel_content.cpp](../src/app/panels/panel_content.cpp)、[mixer_panel.cpp](../src/app/panels/mixer_panel.cpp)、[list_pane.cpp](../src/app/panels/list_pane.cpp)、[network_page.cpp](../src/app/panels/network_page.cpp)（アプリ別音量）、[output_page.cpp](../src/app/panels/output_page.cpp)、[bluetooth_page.cpp](../src/app/panels/bluetooth_page.cpp)、[plugin_search.cpp](../src/app/tool/plugin_search.cpp)（検索のプラグインの候補）、[plugin_panel.cpp](../src/app/panels/plugin_panel.cpp)、[plugin_view_pane.cpp](../src/app/panels/plugin_view_pane.cpp)、[audio_endpoint.cpp](../src/services/audio_endpoint.cpp)、[audio_mixer.cpp](../src/services/audio_mixer.cpp)、[wifi.cpp](../src/services/wifi.cpp)、[bluetooth.cpp](../src/services/bluetooth.cpp)、[notice_pane.cpp](../src/app/panels/notice_pane.cpp)、[notice_view.cpp](../src/app/panels/notice_view.cpp)、[notice_banner.h](../src/app/panels/notice_banner.h)（通知センターの一覧と新着表示。並び、高さ、新着のまとめ方の計算は、窓を使わない `notice_view` と `notice_banner`） | パネル状態、GSMTC のスナップショット、取得したアートや音声・無線の状態、素材、モーション | A |
| Dock | [dock_ui.cpp](../src/app/dock/dock_ui.cpp)、[icon_images.cpp](../src/graphics/icon_images.cpp) | WindowTracker、前面・重なり判定、ピン、DWM サムネイル、画面と作業領域 | A |
| 設定・プラグインストア・検索・アプリ一覧 | [tool_window.cpp](../src/app/tool/tool_window.cpp)、[settings_commands.cpp](../src/app/tool/settings_commands.cpp)、[search.cpp](../src/app/tool/search.cpp)、[app_grid.cpp](../src/app/tool/app_grid.cpp)、[launcher_screen.cpp](../src/app/tool/launcher_screen.cpp)、[launcher_pages.h](../src/app/tool/launcher_pages.h)、[launcher_backdrop.cpp](../src/app/tool/launcher_backdrop.cpp)、[launcher_icons.cpp](../src/app/tool/launcher_icons.cpp)、[app_catalog.cpp](../src/services/app_catalog.cpp)、[settings_pane.cpp](../src/app/tool/settings_pane.cpp)、[settings_layout.cpp](../src/app/tool/settings_layout.cpp)、[settings_paint.h](../src/app/tool/settings_paint.h)、[store_window.cpp](../src/app/tool/store_window.cpp)（プラグインストアのウィンドウ）、[config_effects.cpp](../src/services/config_effects.cpp) | Config、共通レイアウト、アプリ索引・検索の非同期応答、シェルの画像取得 | A |
| テーマ・描画・アニメーション | [design.h](../src/graphics/design.h)、[design.cpp](../src/graphics/design.cpp)、[glass.h](../src/graphics/glass.h)、[glass.cpp](../src/graphics/glass.cpp)、[motion.h](../src/graphics/motion.h)、[motion_stage.cpp](../src/graphics/motion_stage.cpp)、[app_controls.cpp](../src/app/app_controls.cpp) | DIP、物理画素、Win32 の入力面、Direct2D・DirectWrite、GDI/GDI+、プリマルチプライド BGRA の素材とリージョン | テーマ・演出は A、描画基盤は共通 |
| 通知・メディアサービス | [services.h](../src/services/services.h)、[services.cpp](../src/services/services.cpp)、[media_session.cpp](../src/services/media_session.cpp)、[notifications.cpp](../src/services/notifications.cpp)、[history.cpp](../src/services/history.cpp) | C++/WinRT、メディア・通知のスナップショット、通知アクセス、DPAPI 履歴 | Windows API・通知は B、メディア UI は A |
| 壁紙・ウィジェット | [wallpaper.cpp](../src/desktop/wallpaper.cpp)、[thumbnails.cpp](../src/graphics/thumbnails.cpp)、[widget.cpp](../src/desktop/widget.cpp)、[plugin_widgets.cpp](../src/app/panels/plugin_widgets.cpp)（プラグインのウィジェット）、[plugin_widget_edit.cpp](../src/app/panels/plugin_widget_edit.cpp)（配置の編集）、[weather.cpp](../src/services/weather.cpp)、[app_wallpaper.cpp](../src/app/app_wallpaper.cpp)、[wallpaper_panel.cpp](../src/app/panels/wallpaper_panel.cpp)（壁紙の画面）、[wallpaper_library.h](../src/services/wallpaper_library.h)（履歴とギャラリーの並び） | Explorer のデスクトップ親、Media Foundation と D3D11、シェルのサムネイル（ない場合は WIC）、監視・天気スナップショット | 動画・Windows 連携は B、ギャラリーや編集 UI は A と調整 |
| システム監視・ディスプレイ・復旧 | [system_data.cpp](../src/services/system_data.cpp)、[metrics.cpp](../src/services/metrics.cpp)、[window_tracker.cpp](../src/desktop/window_tracker.cpp)、[app_display.cpp](../src/app/app_display.cpp)、[recovery.cpp](../src/recovery/recovery.cpp) | CPU/RAM・PDH、WinEvent、DPI とモニター情報、AppBar、Explorer の識別と子ガード | B |
| 設定スキーマ・ビルド・配布 | [config.h](../src/services/config.h)、[config.cpp](../src/services/config.cpp)、[CMakeLists.txt](../CMakeLists.txt)、[テストの登録](../cmake/LuardexTests.cmake)、[Presets](../CMakePresets.json)、[CI](../.github/workflows/windows-release.yml)、[packaging](../packaging/) | 設定の読み書きとバックアップ、Windows SDK、CTest、ポータブル ZIP、MSIX | 共通 |
| 性能検証 | [tests](../tests/)、[alpha.4 性能比較](archive/alpha4/performance.md) | リリース EXE と候補の入力準備、関連プロセスの集計、フレーム計測 | B、画面・モーションを A と確認 |

## 共有状態とイベント

- `app/app.h` は `App` を宣言します。画面ごとの状態は、それぞれのフォルダーの `*_state.h`（`tool/launcher_state.h`、`tool/plugin_page_state.h`、`panels/widget_state.h` など）と `panels/desk_widgets.h` に分けています。共有のメッセージ・タイマー・コントロール ID は `app_ids.h`、設定の行やパネルのモーションなどの型は `app_types.h` にあります。`main.cpp` は引数を解釈して `App::run` を呼び、起動・終了は `app_lifecycle.cpp`、メッセージの振り分けは `app_messages.cpp` が扱います。設定ペインの HWND・描画・スクロールは `settings_pane.cpp` が扱います。プラグインストアは設定と並ぶ別のウィンドウで、窓の開閉と枠は `store_window.cpp`、行の作成と配置は設定と共通の `settings_pane.cpp` と `settings_layout.*` が扱います。子ウィンドウの一括移動など、ちらつきを抑える補助は `settings_paint.h` にあります。トップバー、Dock、パネル、設定は App の HWND、`cfg`、`snapshot`、`dpi`、画面・作業領域、フォント・ブラシ、素材を共有します。
- 設定の行・列、折り返し、各セルの矩形は `settings_layout.*` が計算します。App は既存の DPI・UI 倍率で換算した寸法を渡し、設定ペインや子 HWND、スクロール位置、フォーカス、`SetWindowPos` を引き続き管理します。カラムの境界、空行、入力欄の高さを [計算テスト](../tests/SettingsLayoutScenario.cpp) で確認します。
- `App::callback` は `GWLP_USERDATA` から App を取り出して `handle` へ渡します。サービス・バックグラウンド処理は `WM_SERVICE` や専用の `WM_APP` メッセージで結果を通知します。ラジオやファイル検索の `AsyncSurface` とアプリ索引は mutex で保護され、終了時に所有 HWND が外れます。ファイル検索は世代で古い応答を判別します。
- `WM_DISPLAYCHANGE`・`WM_DPICHANGED` で画面情報と配置を再計算します。現行の `display()` の基準は座標原点側のプライマリ画面とバーの DPI です。テーマ変更は素材を更新し、電源・セッション通知や前面ウィンドウの変化は Dock・壁紙のポリシーに伝わります。
- `app_messages.cpp` の `WM_TIMER` は 1 秒の定期更新とガードの心拍、Dock の端検知、再配置、設定の遅延保存、検索、壁紙フレームを振り分けます。トップバーの幅と独立した詳細パネルは、ディスプレイ周期に合わせた待機可能タイマーを共有します。利用できないときはウィンドウタイマーへ切り替えます。Dock と設定には別のモーションタイマーがあります。 [計測手順](archive/alpha5/performance.md)
- [storage.h](../src/core/storage.h) はプロファイル別のデータ保存先、原子的な書き込み、診断ログを提供します。復旧ジャーナルは起動プロファイルにかかわらず配布プロファイルの保存先を使います。
- `WM_GETOBJECT` には `app_accessibility.cpp` が答えます。種類・状態・描画した文字は App の現在の状態から読み、COM オブジェクトは [accessibility.h](../src/app/accessibility.h) が持ちます。ガラスの入力窓は `WM_SURFACE_OBJECT` で本体の窓に尋ねます。 [UI Automation での検証](ui-automation.md)
- 設定は `config.cpp` の `Config` が読み書きします。`schemaVersion` 1 と、スキーマ番号のない旧設定を扱い、既定値・範囲制限・インポートを通します。設定・通知履歴・復旧記録は [設計](design.md) で扱うローカルデータです。
- AppBar の予約は App が管理し、標準タスクバーの非表示は同じ EXE の `--guard` で起動したガードの準備後に行います。復旧記録の対象は Explorer の HWND・PID・生成時刻で照合します。通常終了、明示復旧、強制終了後のガード復旧と、`TaskbarCreated` 後の再接続が関係します。 [復旧手順](recovery.md)

- `services.h` は設定・アプリ一覧・CPU/RAM 計測の公開ヘッダーを取り込みます。メディアと通知の実装は `services_state.h` にある `Services::State` と同じ mutex を共有し、`services.cpp` が起動・終了をまとめます。

## 並行開発で先に相談するファイル

| ファイル | 競合しやすい変更 | レビューで共有する点 |
| --- | --- | --- |
| `app.h`、`app_ids.h`、`app_types.h`、`main.cpp`、`app_lifecycle.cpp`、`app_messages.cpp`、`common.h` | `App` のメンバー、UI 初期化と Windows 連携、メッセージ・タイマー ID、終了順 | 変更する関数・ID、所有権、開始と停止、影響する画面 |
| `bar.cpp`、`dropdown.cpp`、`media.cpp`、`panel_content.cpp`、`app_controls.cpp`、`design.*`、`glass.*` | メディアとコントロールの配置、テーマ、形状、透過入力 | 共通のトークンと描画境界、実機の明暗・DPI・フレーム間隔 |
| `tool_window.cpp`、`store_window.cpp`、`settings_commands.cpp`、`settings_pane.cpp`、`config.*`、`services_state.h` | 画面変更、設定項目、通知とメディアサービス | 旧設定と既定値、入出力、設定保存の所有者 |
| `app_display.cpp`、`app_wallpaper.cpp`、`window_tracker.*`、`wallpaper.*`、`recovery.*` | 全画面と電源状態、Explorer 再接続、復旧記録 | OS API の失敗時の動作、通常終了と異常時復旧の両方 |
| `CMakeLists.txt`、`cmake/LuardexTests.cmake`、`CMakePresets.json`、`.github/workflows/windows-release.yml` | モジュール分離とテスト登録、SDK と CI | ターゲットの利用側、Windows ビルドと両テストへの影響 |

同じファイルを編集する前に、関数単位で担当と合わせる順序を Issue・PR に書きます。共通担当の変更は双方でレビューします。 [開発ガイド](../CONTRIBUTING.md)

## alpha.5 着手時の所有権調査

基準の `v0.1.0-alpha.4` と共同開発基盤のソースを確認した。既存 ADR は設計経緯を示す。実装では ADR-01 の ShellHost に相当する具象クラスは `App` で、アプリ内の UI、設定、サービスの接続を担う。設定スキーマは引き続き `Config` の version 1。Win32 メッセージ ID、タイマー ID、子コントロール ID は主に `app_ids.h` で定義し、`App` の実装ファイルから直接参照する。

| リソース・境界 | 所有者と終了順 |
| --- | --- |
| HWND、入力、タイマー | UI スレッドの `App` がバー、Dock、設定、AppBar、子 HWND を所有。子は親の破棄に従う。画像を伴う DWM プレビューは Dock の処理で登録解除する。 `WM_TIMER` はバーで App に入り、終了時のウィンドウ破棄でも消える。カプセルの待機可能ハンドルは `run()` の終了時に閉じる。 |
| 可視素材と描画 | 各 `GlassSurface` が素材・入力 HWND、メモリ HDC、選択前の GDI オブジェクト、DIB を所有する。破棄前に選択を戻す。 `SetWindowRgn` 成功後のリージョンは OS が所有し、失敗時は呼び出し元が破棄する。App はフォントとブラシ、描画モジュールは Direct2D／DirectWrite リソースと文字レイアウトを解放する。 |
| Windows メッセージ・相互参照 | `settingsPaneMessage` が子ペインのコマンドを親へ `SendMessageW` で転送し、親の操作・フォーカスはペインのスクロールを呼ぶ。 `serviceChanged` はスナップショット更新から `panelWidgets`・`measureBar`・`layoutBar` に戻り、Win32 の描画・所有者通知を経て App の状態を読む。これらは `DesktopExtension` ターゲット内の `App` メソッド間の呼び出しです。 |
| 非同期・スレッド境界 | アプリ索引、検索、ラジオ、天気、サムネイルは共有状態を保持するワーカーから結果を返す。UI 所有 HWND は mutex 下で解除される経路がある。検索・天気は世代で古い応答を識別する。サービスの C++/WinRT ハンドラーとコルーチンはスナップショットや権限を共有する。各デタッチスレッドの中断・待機経路は一様ではない。 |
| COM、D3D11、DXGI、Media Foundation | `Wallpaper` がデバイス、マネージャー、スワップチェーン、メディアエンジンを保有する。COM インターフェースには `ComPtr`、WinRT には投影型を使用。 `Wallpaper::stop` はエンジンを Shutdown して関連参照を解放し、開始済みなら MF を終了する。App の終了時は壁紙・サービスを解放してから描画基盤とウィンドウを順に片付ける。 |
| 復旧 | 互換層が Explorer の HWND・PID・生成時刻を照合し、同じ EXE の別プロセスが復旧を担う。AppBar の予約解除とタスクバー表示の要求は App の終了処理に残す。復旧順序とガードは独立して実機試験する。 |

## リソース監査で確認した箇所

- **起動リソースの解放順**　`wWinMain` は `lifetime.h` の `StartupResources` を `try` の外、`App` より前に置く。早期 return と起動時の例外を含め、`App`、GDI+、単一インスタンスの mutex、apartment の順に、取得できたものだけを解放する。例外時も `App` のデストラクターが `shutdown` を通す。`startup-release` の試験が確認するのは `StartupResources` の解放順だけ（`App` は試験内の代役）。`wWinMain` の宣言順は試験ではなくコードレビューで確認した。同じファイルの `StartPriority`（起動の間だけ優先度を上げる）は、`try` の中で `App` より前に置き、`App` が参照する。`start-priority` の試験は、上げて戻すことと、子プロセスが通常の優先度で始まることを確認する。`--exit` の終了待ちは `exit-wait` の試験で確認する。実アプリの起動失敗と COM／GDI+ の解放は実機で未確認。
- **復旧ジャーナルの読み取り**　解析と保持・削除・退避の判定は、ウィンドウを操作しない [recovery_journal.cpp](../src/recovery/recovery_journal.cpp) にまとめ、[合成データの試験](../tests/RecoveryJournalScenario.cpp) で切断・不正行・読み取り失敗を確認する。扱いは [復旧手順](recovery.md) に記載する。実タスクバーを使う確認と #6 の Explorer 再起動試験は別に行う。
- **誰も待たないスレッド**　天気、サムネイル、検索、ランチャーの背景とアイコン、無線と明るさ、壁紙の監視、通知領域、音量のスレッドは、`src/core/background.h` の `runInBackground` で始めて数える。自分の状態は共有ポインターで持ち、送り先の HWND を外すか、停止のイベントで終わらせる。終了時は、設定の保存とタスクバーの復元が済んだ後に 0.5 秒まで待つ。まだ Shell、ドライバー、サーバーの応答を待つものがあれば、GDI+ と静的なオブジェクトを片付けずにプロセスを終える。上限つきで待つスレッド（Wi-Fi、Bluetooth、アプリ一覧、プラグインのパッケージ）は、間に合わなければ `abandon` で同じ扱いにする。`std::thread` の `detach()` を直接使わない。通知、メディア、Bluetooth のペアリングの WinRT の応答はスレッドプールで続き、数えていない。終了後に届いても、触れるのは自分の状態と診断ログだけで、ログの保存先は破棄しない。
- **所有権の確認を続ける箇所**　実機の終了・再起動を反復し、ハンドル数と GDI オブジェクト数を測る。
- **容量と負荷の確認を続ける箇所**　素材 DIB は確保画素数を制限し、DirectWrite とサムネイルは上限を持つ。Dock のアイコンや App のアイコン表は対象アプリの変化と終了を含めて測り、静的な確認と長時間の保持量を分ける。D3D/MF は初期化失敗、再接続、ロック・スリープからの復帰と GPU 側の解放を実機で追う。

デザイン値の共有と今後の画面変更は [デザインシステム](design-system.md) を参照。
