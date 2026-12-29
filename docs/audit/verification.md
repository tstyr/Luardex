# Cloud 検証記録

[監査対象](current-state.md) ｜ [改善項目](improvements.md) ｜ [PR の先頭と結果](open-pr-review.md) ｜ [ベータ判定](beta-readiness.md)

2026-12-29 UTC、Debian 13 x86-64 の Codex Cloud。基準は `3aaeebc94264f741319f2a9313e7d6ab82596713`。監査開始時は `5e5e45f`、途中は `0feafc9`。main の更新分を確認し、ポータブル正規のスイートを基準 SHA で再実行した。作業はシェルのみ。テストプログラム・中間生成物は Cloud の作業領域に作成し、リポジトリ差分は Markdown に限定した。

## 実行結果

|手法|結果|検証した範囲|
|---|---|---|
|Linux CTest、GCC 14.2.0、CMake 4.5.2、ASan/UBSan|**11/11 合格**|外観、frame-probe、入力、通知タイミング、トレイ一覧、カプセル・パネル遷移、設定配置、更新規則、プラグインカウンター、ストップウォッチ。 `tests/portable/CMakeLists.txt`|
|SDK JSON、Python 3.12.14、jsonschema 4.26.0|**7/7 合格**|全8 schema、16サンプル＋4雛形の manifest、10サンプル＋4雛形の台本。hash 固定で依存を導入。manifest のファイル実在と OS パスの確認は Windows CLI が必要|
|プロトコル fixture の外形|**37フレームで期待どおり**| `tests/plugins/fixtures/v0/` の valid 14、negotiation 2、view-parts 9 は envelope に適合、invalid 12 は拒否。メソッドの意味や実ホストの IPC は別検査|
|宣言・版の突合|**契約差を確認**|20 manifest で requires が23の host features の部分集合、manifest の関係と ID 集合を確認。合成した panel 単独、search 単独、query 権限単独、UTF-16 上限外はスキーマでは許可。コード上の拒否条件を確認。CMake で alpha.9 の第4成分9に対し hostVersion は0.1.0.8固定|
|静的解析|**clang-tidy 23.1.8、6翻訳単位に12件**| `settings_layout.cpp` の dead store 1件、同型・変換可能な引数の隣接11件。対象は semver、package_path、capsule_motion、capsule_trace、panel_motion、settings_layout。OS 実装の安全性や全コードに対する結果として集計しない|
|復旧と時間制御のモック|**3既存シナリオ合格＋判断の合成試験**| `RecoveryJournalScenario` を、ハンドル、ファイル共有・読取・移動、タスクバーの状態のモックで実行。 `TaskbarPeekScenario` と `RefreshDelayScenario` は型だけ置換。plugin restart の2/10/60秒・停止・reset、版の数値比較も本番ヘッダーで確認|
|更新の合成試験|**問題2件を観測**|本番の copySettings を小さなファイル地図で実行し、復帰後も控えにない JSON が残る。root launcher の run を待機記録用スタブで実行し、recover の wait は INFINITE。A11/A12 に記録|
|Windows x64 GNU ターゲット、Zig 0.14.1|**12 EXE をリンク**|ポータブル11本と `RecoveryJournalScenario.exe`。COFF は別に recovery、recovery_journal、launcher/main、core/storage の4翻訳単位を生成。PE32+ x86-64 を file で確認。Windows バイナリの実行はなし|
|製品の構成とプラグインの型検査|**部分実施・製品ビルド未完了**| `cmake --list-presets=all` は成功。Linux で root を構成すると RC コンパイラ不在。Zig で `src/plugins/plugin_manifest.cpp` は `winrt/Windows.Foundation.h` がなく停止。上記の PE は本体、セットアップ、SDK EXE、MSVC Release の代用にならない|
|依存と CI|**5 workflows の actionlint 合格**| `actionlint` 1.7.9。OS ライブラリ、静的ランタイム、CTest の RESOURCE_LOCK/timeout、path filter、固定された Actions、署名ジョブの権限を読んだ。Python の依存6件のハッシュを検証。秘密を含む出荷や署名処理は実行していない|
|レジストリの公開済み版検査|**終了コード0、公開済み版は空**| `python registry/Check-PublishedVersions.py <SHA>`。現在は `registry/published/` に index.json がなく、既存版への変更を検証するデータがない。署名、サイト公開、起動の認証結果は未検証|

GitHub 提供の run は外部証跡。基準 SHA の [Portable C++ tests](https://github.com/tstyr/Luardex/actions/runs/52529433344) は成功。[Windows Release](https://github.com/tstyr/Luardex/actions/runs/52529433260) は13:35 UTC の確認で実行中。基準より前の main `5e5e45f` では同名の二つの workflow が成功。ローカル Cloud での Windows 実行には数えない。

## PR の追加検証

|候補|実行したこと|未検証|
|---|---|---|
|#528 `0ef5986`|Node 24.22.3、TypeScript 5.9.3、@types/node 24.19.5 で `plugin.mts` の strict type check が合格。 `test_interop.py` の COMMANDS を Python/TypeScript に限定し、Rust/C# 専用の電源ケースを除いた11件が合格。実プロセスと模擬ホストを使用|Rust/C# の再実行、Windows ホストに接続、実際の Flow/YASB/GlazeWM を起動、配布物のリリース。PR 自身の結果は再実行と区別|
|#535 `9fcdff4`|本番候補の `widget_stack.h` を最小の RECT/SIZE/MulDiv と組み合わせ、1920×1080・96 DPI・右下へ時計8個の先頭 y=-261、最後の下端 y=1007 を確認|上限の設定全体の I/O、描画・操作と Windows の実画面|
|#536 `9c4978d`|base と候補の toneBackdrop、spreadBackdrop の処理を抽出。GCC `-O2`・ASan/UBSan、固定 seed 536 の RGB、10入力寸法×6出力寸法×明暗2組で画素一致。160×90→2560×1440 を含む|DWM の画像品質、待機時解放、ランチャーの入力可能時刻。PR 記載の処理時間は別測定|
|#537 `853b05a`|候補の portable widget-arrange 1件が合格。候補の shim で `freeWidgetSpot` を直接呼び、(215,16) は空くが戻り値 (384,16) が重なることを確認|実際の配置編集・既存位置の保存、混在 DPI、候補への修正後の合格|

#538 `edb3256` の taskbar-transaction、#541 `8fae3d1` の launcher-tiles、#543 `a11b9b4` の wallpaper-updates をそれぞれのソースから Cloud GCC＋ASan/UBSan で各1件実行し合格。#538 と #510／#511 の各 merge-tree、#510 と #511 の merge-tree は競合を出さなかった。統合後の Windows 上の挙動は未検証。

#544 `ceb18a5` の CMakePresets を最小プロジェクトへ適用。Release、Debug、ASan のそれぞれで合格テストあり／0件／意図した失敗の終了コードは 0／8／8。ASan のケースはプリセットの選択を確認したもので、MSVC の sanitizer 実行は含まない。#536 の新しい先頭 `c720a41` では画像計算の後に使うキャッシュの扱いと検証文書が変わり、比較した tone/spread 関数は同じだった。

## 再実行の入口

リポジトリのルートを作業位置とする。パッケージの導入は作業領域に作った仮想環境に限定。次は基準 SHA の Git 作業ツリーで実行できる。

```bash
audit_work=/workspace/scratch/luardex-review
python3 -m venv "$audit_work/venv"
source "$audit_work/venv/bin/activate"
python -m pip install cmake==4.5.2 ninja==1.13.2 ziglang==0.14.1
python -m pip install --only-binary=:all: --require-hashes -r tests/portable/sdk-schema-requirements.txt
cmake -S tests/portable -B "$audit_work/native" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DLUARDEX_SANITIZE=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build "$audit_work/native" --parallel 4
ctest --test-dir "$audit_work/native" --parallel 4 --no-tests=error --output-on-failure
python tests/portable/test_plugin_script_schema.py -v
python registry/Check-PublishedVersions.py "$(git rev-parse HEAD)"
```

- **型検査と Windows 向けリンク。** `zig c++ -target x86_64-windows-gnu` を CXX とするラッパーを使い、別 CMake build dir に `-DCMAKE_SYSTEM_NAME=Windows` を指定。ASan/UBSan オプションは Linux にだけ適用。`tests/RecoveryJournalScenario.cpp` は `src/recovery/recovery_journal.cpp` と `-municode -std=c++20 -Isrc -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX` で別リンク。初回の Zig `-fsyntax-only` は生成先の FileNotFound で失敗し、`-c -o <obj>` で確認し直した。
- **復旧モック。** `core/common.h` をテスト用の先頭 include に置き、RECT と固定幅の型、ローカルファイルの Win32 ファイル操作をアダプト。モックは排他共有、read error、rename 拒否を再現。 `RecoveryJournalScenario.cpp` の wmain は合成作業パスを渡すラッパーで実行。タスクバーの値と窓は既存シナリオのコールバックに任せる。OS のカーネル、AppBar の配送、Explorer は実行しない。
- **更新モック。** `src/update/apply.cpp` から copySettings をそのまま抽出。スナップショットに settings.json の旧内容、live に新内容と余分な plugin-settings/new.json を用意。readSmallFile/atomicWrite をメモリ上のファイル地図へ置換。旧内容に戻り成功する一方、余分なファイルが残ることを検査。root launcher の run の WaitForSingleObject は引数を記録して即時復帰するスタブ。待機時間の実測とは区別。
- **契約差。** `tests/portable/test_plugin_script_schema.py` の validator を利用し、`tests/plugins/fixtures/v0` を全行検証。サンプル manifest の基本フィールドを使い、`contributes=[panel]`、`contributes=[search]`、`permissions=[launcher:query]` と未知権限、未知キー、API 1 を個別に検査する。UTF-16 長の差は33個の非 BMP 文字で確認。
- **バージョン。** `project(Probe NONE)` の作業用 CMakeLists に既存 `cmake/LuardexVersion.cmake` を include し、`-DLUARDEX_VERSION=0.1.0-alpha.9` で generated/luardex_version.h の BUILD を読む。SDK は変更不要。
- **統合候補。** PR を別 worktree で読む。#528 の模擬ホストは Python/Node が動く最小構成と、Rust/C# を含む一式で総数を区別。#537 は `widget-arrange` を先に通し、作業域 600×300、既存左右幅200/170、新規200×100 を追加して15 DIPの隙間を試す。#535 は実際の header を用い未設定の種類・上限前後も確認する。テストデータはすべて合成。

## 実機で残る検証と合格の測り方

[既存の82項目の指示書](../testing/CODEX_REAL_HARDWARE_VALIDATION.md) を追補する。OS の検証は候補 SHA と配布・インストール経路を揃える。最初に標準タスクバー保持の構成で動作を確認し、復旧試験は専用セッションを使う。

|Windows 11 の条件|残る項目|記録するもの|
|---|---|---|
|1画面 100%/60 Hz、2画面 125/100%と高Hz、200%および負座標。ビルド番号明記|メッセージと入力、IME、DPI、Windows の標準キーと UIA、Explorer・Dock・タスクバー復旧|開始／終了の作業領域と自動非表示、復旧時間、フォーカス、テーマ、高コントラスト|
|クリーン入力、インストール版・ZIP、NTFS/ReFS、異常終了・低空き容量・レジューム|署名済み本番のインストール・更新・削除と設定移行、通知・GSMTC・無線、動画デバイス、実際のゲーム|版・署名対象・スナップショット、順序と終了コード、再試行・縮退、権限取消後の旧結果破棄|
|同条件A/B、既定と選択した追加機能。起動時・常駐・開閉200往復・長時間|CPU、GPU、PWS、Private Bytes、GDI/USER/ハンドル、応答。子の Job 使用量とコアを区分|専用 PC、背景負荷、warm-up 20秒/40秒、交互5組から開始。中央値と P95/最大、短測定と長時間の傾き|
|ランチャーの初回、起動から0/10/30秒、対象画面を指定|表示、アイコン、最初に名前付きタイルを選べた時刻、検索のローカル候補と外部候補|試行ごとに cold/warm を分け、`Input answered` とレイアウト・IPC・DWM の時刻を区分。#491 の120 ms目標は計測区間を揃えて比較|
|0・8・32導入で全無効、可視／不可視、異常な子、1件だけ重い機能を許可|本体の限界、Job の適用成否、検索・RPC のキャンセル、子・HWND の残留、セーフモード|本体・ガード・子のプロセス数、最初の起動、処理の待ち時間、CPU の分母、保存・アプリ終了時の結果|

Windows 10、ARM64 の製品サポート、ハードウェア上の性能、Windows API/ABI の挙動、本番署名運用は未検証。ポータブル試験と静的レビューにより候補を絞り、実機合格の欄は測定した環境についてのみ更新する。
