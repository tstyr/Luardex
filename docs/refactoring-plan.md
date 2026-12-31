# ソース分割の計画

状態: **R1〜R6 は実施済み、R7 と R8 が一部残っています**（2026-12-30 に `main` `cc68616` で確認）。関連 [#7](https://github.com/tstyr/DesktopExtension/issues/7)（完了）。

| 段階 | 状態 |
| --- | --- |
| R1 フォルダへの移動 | 実施済み（[8c7c93a](https://github.com/tstyr/Luardex/commit/8c7c93a)） |
| R2・R3 `app.h` と `.inc` の独立 | 実施済み（[c347a82](https://github.com/tstyr/Luardex/commit/c347a82)、[57563b9](https://github.com/tstyr/Luardex/commit/57563b9)）。`.inc` は残っていない |
| R4 `App` の実装を画面と責務で分ける | 実施済み（[3951a31](https://github.com/tstyr/Luardex/commit/3951a31)） |
| R5 サービスと保存処理を分ける | 実施済み（[30649a0](https://github.com/tstyr/Luardex/commit/30649a0)、[ddd60c9](https://github.com/tstyr/Luardex/commit/ddd60c9)） |
| R6 `desktop.cpp` を分ける | 実施済み（[607ea16](https://github.com/tstyr/Luardex/commit/607ea16)） |
| R7 大きな関数を分ける | `drawButton`（58行）、`run`（69行）、`buildSettings`（59行）は分割済み（[50d1978](https://github.com/tstyr/Luardex/commit/50d1978)、[74c8b80](https://github.com/tstyr/Luardex/commit/74c8b80)、[979f58f](https://github.com/tstyr/Luardex/commit/979f58f)）。`App::handle` は [3791647](https://github.com/tstyr/Luardex/commit/3791647) で分けた後に増え、476行 |
| R8 専用の状態を `App` から切り出す | 残っている。`app.h` は1,879行 |

いま行数が多いのは `settings_pane.cpp`（1,954行）、`app.h`（1,879行）、`launcher_screen.cpp`（1,460行）、`plugin_manager.cpp`（1,405行）、`app_grid.cpp`（1,232行）、`app_messages.cpp`（1,131行）です。次に分けるときの順と前提は [構成監査](development/repository-review.md#競合する境界と段階的な移行) を参照してください。

**以下は計画したときの記述です**（2026-12-19、`main` `fa36d32` が基準）。

`src/` 直下に平置きの63ファイルを7つのフォルダに分け、`main.cpp` に取り込まれている `.inc` 13本を独立したファイルにします（11本は `.cpp`、天気の描画部品2本は `.h`）。そのあと、残る大きな関数と共有状態を小さくします。動作、設定スキーマ、復旧処理は変えません。

進める前に、二人で次の3点を決める必要があります。

1. [AGENTS.md](../AGENTS.md) は「大規模な移動を避ける」と定めています。R1 をその例外として認めるか。
2. [フォルダ構成](#目標の構成) の名前と分け方でよいか。
3. R1 をいつ入れるか。`src/` を変更する作業中の PR がないときに限ります。

## 現状

| 項目 | 実測 |
| --- | --- |
| `src/` の C++ ソース（`.cpp`・`.h`・`.inc`） | 10,939行 |
| `main.cpp` と `.inc` 13本の合計 | 5,746行・約294 KB（全体の53%） |
| `App` クラス | メソッド約150、データメンバー約210 |

**`.inc` はファイルとしては分かれていますが、コンパイル上は1つの翻訳単位です。** どの `.inc` を直しても全体が再コンパイルされます。`.inc` 同士の依存は `#include` に現れず、取り込み順に頼っています。

`App` のデータメンバーのうち、約70個は1つのファイルからしか使われていません。一方、`cfg`、`panel`、`dropdown`、`bar`、フォントなど24個は5つ以上のファイルから使われています。前者はまとめて切り出せますが、後者は当面 `App` に残します（数は正規表現による推定です）。

大きな関数は次のとおりです。ファイルを分けるだけでは小さくならないので、R7 で個別に扱います。

| 関数 | 場所 | 行数 | 大きい理由 |
| --- | --- | ---: | --- |
| `App::handle` | `lifecycle.inc` | 401 | 全ウィンドウのメッセージを1つの `switch` で処理 |
| `App::drawButton` | `dock_ui.inc` | 237 | バー、Dock、パネル、設定、ギャラリーのボタンをすべて描画 |
| `App::buildSettings` | `settings_layout.inc` | 205 | 設定14ページを1か所で組み立て |
| `App::settingsCommand` | `settings_ui.inc` | 182 | 全ページの操作を1か所で処理 |
| `App::panelWidgets` | `panels_ui.inc` | 141 | 全パネルの部品を生成 |
| `App::run` | `lifecycle.inc` | 127 | メッセージループに検索・一覧・天気のキー操作が混在 |
| `App::drawWeather` | `weather_ui.inc` | 113 | 天気パネル全体を描画 |

`App` の外にも、役割が混ざっている箇所があります。

- `services.cpp`（908行）に、設定の読み書き、メディア、通知、アプリ一覧、CPU/RAM の計測が同居しています。設定だけを使うコードも、`services.h` 全体に依存します。
- `common.h` が宣言する `dataPath`、`atomicWrite`、`log` の実装は `recovery.cpp` にあります。このため、設定の保存を試す `ConfigScenario` まで復旧処理をリンクしています。
- `desktop.cpp`（383行）に、ウィンドウ追跡、動画壁紙、音量の取得が同居しています。

## 目標の構成

現在の依存の向きに合わせて分けます。[担当分担](architecture.md) とはおおむね対応しますが、一致しないものもあります。

```text
src/
  core/       共通の型と関数、データの保存場所
  graphics/   描画、素材、モーション、画像の取得
  services/   設定、メディア、通知、天気、システム情報、常駐アプリの取得
  desktop/    ウィンドウ追跡、壁紙、ウィジェット
  recovery/   標準タスクバーの復旧とガード
  app/        App 本体。bar/ dock/ panels/ tool/ に画面ごとの処理
  resources/  app.rc、マニフェスト、アイコン
```

- **依存の向き**　`app` はすべてを参照でき、ほかのフォルダから `app` は参照しません。`graphics`、`services`、`recovery` は `core` だけを、`desktop` は `core` と `graphics` だけを参照します。現在の `#include` は、この配置でそのまま規則を満たします。例外は上記の `common.h` の実装だけで、R5 で解消します。
- **担当**　`app` の各画面は A、`services`・`desktop`・`recovery` は B、`core`・`graphics`・`resources` と App Core は共通を基本とします。現在の分担との違いは、`icon_images`（Dock・A）と `thumbnails`（壁紙・B）が `graphics` に、`config_effects`（設定・A）が `services` に入る点です。この3つの担当は変えません。
- **インクルード**　`src/` を基準に `#include "graphics/glass.h"` と書きます。`../` は使いません。
- **大きさの目安**　1ファイル400行、1関数100行を目安にします。超えたら分割を検討する合図とし、CI では強制しません。
- **テスト**　`tests/` は平置きのままとし、`#include` だけを直します。
- **名前空間**　`dx` と `dx::ui` を維持します。フォルダに合わせた名前空間は作りません。

## 進め方

1段階を1 Issue・1 PR とします（R5、R7、R8 は複数の PR に分けます）。**移動だけの PR と中身を変える PR を混ぜません。** 各段階のあとで止めても、`main` は動作する状態を保ちます。

| 段階 | 内容 | 種類 | 前提 | 主な担当 |
| --- | --- | --- | --- | --- |
| R0 | 合意と、作業中の変更の取り込み | 調整 | なし | 二人 |
| R1 | フォルダへの移動 | 移動のみ | R0 | 共通 |
| R2 | `App` の宣言を `app/app.h` に出す | 機械的 | R1 | 共通 |
| R3 | `.inc` を `.cpp` にする | 機械的 | R2 | A・共通 |
| R4 | `App` の実装を画面と責務ごとのファイルに分ける | 関数の移動 | R3 | A・共通 |
| R5 | `services.cpp` と保存処理を分ける | 関数の移動 | R1 | B・共通 |
| R6 | `desktop.cpp` を分ける | 関数の移動 | R1 | B |
| R7 | 大きな関数を分ける | 構造の変更 | R4 | 画面の担当 |
| R8 | 専用の状態を `App` から切り出す | 構造の変更 | R4 | 画面の担当 |

R5 と R6 は、R2〜R4 と並行できます。`CMakeLists.txt` の変更だけは取り込み順を決めます。

**R1〜R3 だけでは肥大化は解消しません。** 効果が出るのは R4 と R7 です。R1〜R5 に加えて、R7 の `handle`、`drawButton`、`buildSettings` までを優先します。R6、R8、R7 の残りは、その画面を変更する機会に進めて構いません。

| 大きなファイル | R3 のあと（試作の実測） | R4 のあと（推定） | R7 のあと（目標） |
| --- | ---: | ---: | ---: |
| `lifecycle` の変換後 | 901行 | 最大のファイル（`app_messages.cpp`）で約560行 | 400行以下 |
| `app.h` | 768行（天気の描画部品 約225行を含む） | 約350行 | R8 でさらに縮小 |
| `dock_ui.cpp` | 630行 | 変わらず | 約400行 |
| `settings_ui.cpp` | 580行 | 3ファイル、各約200行 | — |
| `main.cpp` にあった `App` の実装 | 532行 | 4ファイル、各約50〜220行 | — |
| `settings_pane.cpp` | 501行 | 変わらず | 約300行 |

### R0　合意と、作業中の変更の取り込み

次の2件は `main.cpp`、`lifecycle.inc`、`CMakeLists.txt` を変更するため、R1 より先に取り込みます。

- [PR #61](https://github.com/tstyr/DesktopExtension/pull/61)　ログオフ取消後の再非表示。
- [PR #70](https://github.com/tstyr/DesktopExtension/pull/70) の `main` への載せ直し。`crossfade.*` を追加します。

#7 は最初の分離（設定の寸法計算）を対象とし、以降は別の小さい Issue に分けると記録しています。R1 以降は新しい Issue にします。

### R1　フォルダへの移動

- **作業範囲**　[対応表](#ファイルの対応表) のとおり `git mv` で移動します。`.inc` もこの時点で最終の場所に置き、移動を1回で済ませます。変更するのは、`#include`、`CMakeLists.txt` のパスと `include_directories(src)` の1行、`Make-BrandAssets.py` のアイコンの出力先、[architecture.md](architecture.md) のリンクだけです。
- **対象外**　整形、改名、関数の移動。
- **完了条件**　`git diff -M` で全ファイルがリネームと判定され、変更行がパスの書き換えだけであること。CTest がすべて合格し、EXE のサイズが変わらないこと。

### R2・R3　`.inc` を `.cpp` にする

R2 では、`App` とその前にある定数・型・補助関数を無名名前空間から `app/app.h` に移します。この段階では、`main.cpp` が引き続き `.inc` を取り込みます。複数のファイルが使う補助関数（`surfaceText`、`symbolAt`、`bufferedPaint`、`matchesSearch`、`logCapsuleTrace` など）も、ここで共有ヘッダーに出します。

R3 では、ほかのファイルへの呼び出しが少ないものから変換します。1つの PR にまとめても、次の順に分けても構いません。

1. `weather_ui`、`calendar_ui`、`app_grid`、`settings_layout`
2. `tray_ui`、`surface_ui`、`dropdown`、`dock_ui`
3. `panels_ui`、`settings_ui`、`lifecycle`

[architecture.md](architecture.md) の「同じ翻訳単位」の説明と、先に相談するファイルの表も、R3 と R4 で実態に合わせて直します。

注意点は次のとおりです。

- **名前の衝突**　`settings_layout.inc` を単純に `.cpp` にすると、寸法計算の `settings_layout.cpp` と衝突します。`settings_pane.cpp` に改名します。
- **GUID の定義**　`<initguid.h>` は `app.h` に入れず、`weather_ui.cpp` の先頭で `<oleacc.h>` より前に取り込みます。
- **完全型**　`App` は `WeatherArt` と `WeatherChart` を `unique_ptr` で持ちます。この2つは `.h` に変え、`app.h` から取り込みます。
- **同名の関数**　`localDate` は `widget.cpp` と `calendar_ui.inc` に別々の定義があります。1つのファイルだけで使う関数は、無名名前空間に残します。

### R4　`App` の実装を分ける

関数の中身は変えず、置き場所だけを変えます。

| 移動元 | 移動先 | 主な関数 |
| --- | --- | --- |
| `main.cpp`、`panels_ui` | `app/bar/bar.cpp` | `measureBar`、`layoutBar`、`scheduleFrame`、`animate`、`mainCommand`、`drawBar` |
| `main.cpp` | `app/app_display.cpp` | `display`、`material`、`syncSurface`、`reserve`、`taskbar`、`reconnect` |
| | `app/app_wallpaper.cpp` | `startVideo`、`addWallpaper`、`applyWallpaper`、`policy` |
| `main.cpp`、`surface_ui`、`panels_ui` | `app/panels/media.cpp` | アートワーク、再生位置、スペクトラム |
| `surface_ui` | `app/app_controls.cpp` | `buttonSkin`、`sliderSkin`、`scrollSkin`、ツールチップ |
| | `app/panels/panel_content.cpp` | `drawPanelContent`、`drawList`、`audioChanged` |
| `settings_ui` | `app/tool/tool_window.cpp` | `showTool`、`buildTool`、`drawTool`、`animateTool` |
| | `app/tool/search.cpp` | `indexApps`、`requestFiles`、`fillResults`、`openResult` |
| | `app/tool/settings_commands.cpp` | `settingsCommand`、ギャラリー |
| `lifecycle` | `app/app_lifecycle.cpp` | `init`、`shutdown`、`~App`、`run` |
| | `app/app_messages.cpp` | `callback`、`handle`、`timer`、`serviceChanged` |
| | `app/main.cpp` | `wWinMain` と起動引数 |

`app.h` からは、メッセージ・タイマー・コントロールの ID を `app/app_ids.h` に、`SettingsRow` や `DropdownMotion` などの型を `app/app_types.h` に出します。ID の値は変えません。

### R5　`services.cpp` と保存処理を分ける

| 新しいファイル | 内容 | 移動元 |
| --- | --- | --- |
| `core/storage.*` | `dataPath`、`atomicWrite`、`log` | `recovery.cpp` |
| `services/config.*` | `Config` の読み書き | `services.cpp` の前半 |
| `services/media_session.cpp` | GSMTC の取得、再生操作、シーク | `services.cpp` の中盤 |
| `services/notifications.cpp` | 通知の同期、許可、履歴 | `services.cpp` の中盤 |
| `services/services_state.h` | 上の2つと `services.cpp` だけが使う `Services::State` | `services.cpp` の中盤 |
| `services/app_catalog.*` | アプリ一覧、起動、アイコン | `services.cpp` の後半 |
| `services/metrics.*` | CPU/RAM の計測 | `services.cpp` の末尾 |

メディアと通知は `Services::State` と1つの mutex を共有しています。クラスは分けず、実装ファイルだけを分けます。`services.h` は新しいヘッダーをまとめて取り込む形で残し、R2〜R4 と並行しても利用側の `#include` を変えずに済むようにします。`core/storage` の切り出しは復旧処理のファイルに触れるため、独立した PR にして担当 B がレビューします。復旧ジャーナルの場所と復旧の順序は変えません。

### R6　`desktop.cpp` を分ける

`desktop/window_tracker.*`（`WindowTracker`、`knownGame`）、`desktop/wallpaper.*`（`Wallpaper`、`DesktopHost`）、`services/audio_endpoint.*`（`defaultVolume`、`outputDevices`）に分けます。

`tray_apps.cpp`（542行）は変更が続いているため、今回は対象にしません。

### R7　大きな関数を分ける

関数ごとに PR を分け、判定の順序を変えないことをレビューの重点にします。

- **`drawButton`**　バー、Dock、パネル、設定、ギャラリーの描画に分け、それぞれの画面のファイルに移します。現在は、早く `return` した分岐が優先されます。
- **`handle`**　`switch` は残し、`WM_PAINT`、`WM_DRAWITEM`、`WM_COMMAND`、`WM_HSCROLL`、`WM_CONTEXTMENU` などの長い `case` をメソッドに出します。`break` は `DefWindowProcW` へ進み、`return 0` は進みません。この違いを保ちます。
- **`run`**　検索、アプリ一覧、天気のキー・ホイール操作を、処理したかどうかを返す関数に分けます。
- **`buildSettings` と `settingsCommand`**　設定のページごとに分けます。

### R8　専用の状態を切り出す

まず `App` の中で、関連するメンバーを構造体にまとめます。候補は、1つのファイルだけが使うメンバーの多い Dock（推定13個）とパネルのモーションです。HWND の所有と終了処理は `App` に残します。独立したクラスにするかどうかは、構造体にまとめた結果を見て決めます。

- メンバーは宣言の逆順に破棄されます。たとえば `indexWorker` は、参照先の `index` より後に宣言されています。まとめるときも、この関係を保ちます。
- `App::shutdown` の解放順は変えません。

## ファイルの対応表

R1 での移動先です。`src/` の全63ファイルを含みます。

| 移動先 | ファイル |
| --- | --- |
| `core/` | `common.h`、`data_profile.cpp`、`data_profile.h` |
| `graphics/` | `design.cpp`、`design.h`、`glass.cpp`、`glass.h`、`capsule_motion.cpp`、`capsule_motion.h`、`capsule_trace.cpp`、`capsule_trace.h`、`control_input.h`、`icon_images.cpp`、`icon_images.h`、`thumbnails.cpp`、`thumbnails.h` |
| `services/` | `services.cpp`、`services.h`、`history.cpp`、`history.h`、`config_effects.cpp`、`config_effects.h`、`weather.cpp`、`weather.h`、`system_data.cpp`、`system_data.h`、`audio_spectrum.cpp`、`audio_spectrum.h`、`search_logic.h`、`tray_apps.cpp`、`tray_apps.h`、`tray_icon_render.cpp`、`tray_icon_render.h` |
| `desktop/` | `desktop.cpp`、`desktop.h`、`widget.cpp`、`widget.h` |
| `recovery/` | `recovery.cpp`、`recovery.h`、`recovery_journal.cpp`、`recovery_journal.h` |
| `app/` | `main.cpp`、`lifecycle.inc`、`surface_ui.inc`、`lifetime.h` |
| `app/bar/` | `tray_ui.inc` |
| `app/dock/` | `dock_ui.inc` |
| `app/panels/` | `dropdown.inc`、`panels_ui.inc`、`calendar_ui.inc`、`weather_ui.inc`、`weather_art.inc`、`weather_chart.inc`、`notice_view.cpp`、`notice_view.h` |
| `app/tool/` | `settings_ui.inc`、`settings_layout.inc`、`settings_layout.cpp`、`settings_layout.h`、`app_grid.inc` |
| `resources/` | `app.rc`、`app.manifest`、`DesktopExtension.ico` |

R0 で加わる `crossfade.*` は `graphics/` に置きます。

## 試作の結果

R1 と、R2・R3 をまとめた変換を、リポジトリの外の複製で試しました。コードはこの計画に含めていません。

| 項目 | 現状 | R1 | R2・R3 |
| --- | ---: | ---: | ---: |
| x64 Release のビルド | 成功 | 成功 | 成功 |
| CTest | 13/13 合格 | 13/13 合格 | 13/13 合格 |
| EXE のサイズ（バイト） | 1,255,424 | 1,255,424 | 1,263,104（+0.6%） |
| `dock_ui` だけを変更したときの再ビルド | — | 6.7・6.3秒 | 3.9・3.8秒 |
| 共有ヘッダーを変更したときの再ビルド | — | — | 8.1・6.9秒 |

- R1 の差分は、63ファイルのリネームと119行の追加・118行の削除でした（`architecture.md` のリンクを除く）。
- R1 のあとに #61 を試しにマージすると、競合はありませんでした。
- 競合がなくても、新しいファイルを追加するブランチは直しが必要です。マージ前の #58 で試すと、`notice_view.*` は `src/` 直下に残り、`#include` も古いパスのままでした。
- 計測条件は、Windows 11 Build 26300、MSVC 14.44.35207、CMake 4.4.4、Ninja、x64 Release です。再ビルドは `DesktopExtension` ターゲットだけを対象に、1ファイルの更新日時を変えて、リンクまでの時間を各2回測りました。この時間だけは `792dcdd` での計測です。1画面だけの変更は速くなりますが、`app.h` の変更は現状より少し遅くなります。定数や画面専用の型を `app.h` から画面ごとのヘッダーに移すと、影響を減らせます。
- **未確認**　変換後の EXE の起動、実機での操作、性能の計測。R2 だけを適用した中間の状態。R4 以降の分割。

## 各段階の検証

CTest は寸法、設定データ、復旧ジャーナルなどを確認しますが、`App` の画面はほとんど対象にしていません。R2 以降は、実機での確認を合否に含めます。

| 確認 | R1 | R2〜R6 | R7・R8 |
| --- | :---: | :---: | :---: |
| `.\Build.ps1`（警告が増えない）と CTest | ○ | ○ | ○ |
| Debug ビルド | ○ | ○ | ○ |
| `git diff -M --color-moved` で移動以外の変更がないこと | ○ | ○ | — |
| 実機の起動、終了、`--restore-windows` | ○ | ○ | ○ |
| 実機の画面操作（下の一覧） | — | 変更した画面 | 変更した画面の全項目 |
| `tests/Smoke.ps1 -Case Taskbar` | — | R4・R5 | `handle`・終了処理を変えたとき |
| `tests/Measure-Alpha3.ps1` で変更前と比較 | — | R3・R5 | 描画・タイマーを変えたとき |

画面操作では、変更前の EXE と同じ操作を比べます。明暗と DPI も記録します。

- **バー**　全モジュールのクリック、幅の変化、常駐アプリのアイコンと右クリック
- **パネル**　メディアのシーク、通知の操作、音量、カレンダー、天気のスクロールとキー操作、外側クリックと Esc
- **Dock**　ホバー、プレビュー、並べ替え、右クリック、端からの表示
- **設定**　14ページの切り替え、リサイズ、スクロール、Tab 移動、スライダー、テーマ変更、壁紙の追加
- **検索とアプリ一覧**　日本語変換中の Enter、矢印キー、フォルダ、ホイール
- **終了と復旧**　通常終了、強制終了後のガード復旧

## リスクと戻し方

| リスク | 対策 |
| --- | --- |
| 作業中のブランチと競合する | R1 は `src/` を変更する PR がないときに入れます。作成からマージまでを短くし、melo と Issue で開始と終了を知らせます。 |
| 移動前に作ったブランチが残る | `main` を取り込んだあと、追加したファイルを対応表のフォルダに `git mv` し、`#include` と `CMakeLists.txt` を新しいパスに直してから、ビルドと CTest を行います。 |
| 移動に紛れて動作が変わる | 移動だけの PR とし、整形を混ぜません。改行コードも変えません（試作では改行が変わると全行が競合しました）。 |
| 履歴をたどりにくくなる | R1 は `git log --follow`、R3 以降は `git blame -C -C` で追えます。移動元を PR に記載します。 |
| 起動時間やメモリが悪化する | 単一の翻訳単位で効いていた最適化が変わるため、R3 で計測します。悪化した場合は、リンク時最適化（`/GL`・`/LTCG`）の効果を測ってから判断します。 |
| 終了時や復旧で不具合が出る | 解放順とメンバーの宣言順を変えません。R4・R5 でタスクバー試験を行います。 |

問題があれば、その段階の PR を revert します。R1 は、後続の段階が入ると単独では戻しにくくなります。R1 のあとは配布版や実機で問題がないことを確かめてから R2 に進みます。

## 対象外

- 見た目、操作、設定スキーマ、ウィンドウクラス名、メッセージとタイマーの ID の変更
- 復旧ジャーナルの形式と復旧順序の変更
- 新しい外部依存、フレームワーク、DLL への分割
- 全ファイルの整形や命名規則の統一

## 現行の競合と移行順

並行 PR、共有ファイルの実測サイズと段階的な移行案は [構成監査](development/repository-review.md#競合する境界と段階的な移行) を参照します。
