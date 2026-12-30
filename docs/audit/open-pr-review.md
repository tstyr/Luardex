# 並行 PR の品質レビュー

監査基準は main `3aaeebc`。2026-12-29 13:37 UTC 前後の Open PR 16件を対象にした。調査中に #526、#532、#534 が main に到達した。以下は確認した先頭での評価。後続の差分が入ったときは再照合する。重大度は [改善項目](improvements.md) に準拠。修正の提案は担当 PR・Issue の受入条件に置く。

|PR と確認した先頭|重大度・根拠・発生条件|影響と受入条件|
|---|---|---|
|[PR #511](https://github.com/tstyr/Luardex/pull/511) `4e52ad2` 復旧直後の Explorer 再起動|**P0・静的。** `src/app/app_display.cpp` の reconnect が `std::exchange` で再確認記録を消費してから `recheckTaskbarSpace`。後者の `src/recovery/recovery.cpp` は JournalLock(0) で一時競合を拒否。再確認の瞬間だけ他の復旧がロックを持つと、次の tick で使う記録がない|通常の再試行は新記録を生成しない。期限内の一時失敗で再試行できるようにし、再非表示の新しい世代とセッション終了で無効にする。ロック失敗1回→解除→値再確認、8秒境界、2回連続再起動をテスト。#494/#6 で扱う|
|[PR #510](https://github.com/tstyr/Luardex/pull/510) `677ac27` 副画面の再非表示|**P0・静的。** `src/app/app_display.cpp` は一度だけ160 ms、`src/app/app_messages.cpp` は同一 ID で WM_TIMER を処理し自己解除。`KillTimer` は保留済みメッセージを取り除かない。手動表示直後に新しく非表示し、前世代のタイマーが残る条件を区別できない。通常の tick は tucked のみを見る|古いタイマーが新しい予約を先に消費するか、160 ms より遅い再表示を見逃す余地。時刻と操作世代を照合し、その間の手動復旧に従う。2画面で遅延・解除・再設定を実測。#511 と recovery/app_display が重なるため、統合後に一連の順序を確認|
|[PR #528](https://github.com/tstyr/Luardex/pull/528) `0ef5986` 多言語の契約試験|**P1・モックの範囲を確認。** `tests/plugins/interop/test_interop.py:81,113` は公開スキーマを使い、initialize にプラグイン自身の requires を features として渡す。ホストの機能不足の事前拒否、Windows のパーサー、プロセス設定を検査する仕組みは含まない|Python/TypeScript の11シナリオを Cloud で追加確認。Linux モックとして採用価値あり。製品準拠の判定には実際のホスト feature 集合の fixture、行完成前のバッファ上限、Windows CLI との比較を追加。他言語や実アプリ・Windows の成功として集計しない|
|[PR #530](https://github.com/tstyr/Luardex/pull/530) `cd6ee62` ローカル時刻付き歌詞の1行表示|**P2・静的。** PR の `samples/plugins/media-control/view.h` は shown.lines を立て、既存 `timing.h:145` が次の行を求める。子の無効化通知と描画は別。 `src/plugins/plugin_manager.cpp:14,1092` の通常1秒と節電時の頻度制限が短い間隔の切替を丸める|表示に使える最新行で追従し、短い行の全件表示は保証しない。0.2/0.8/2秒間隔の合成タイムライン、seek、休止と可視復帰、上限内の描画要求、同時パネルを確認。実データの再配布を追加しない。#405 と PR に記録|
|[PR #535](https://github.com/tstyr/Luardex/pull/535) `9fcdff4` 標準ウィジェットの一覧|**P1・配置をモックで確認、互換性は静的。** `src/desktop/widget_stack.h` は同じ隅に並べ、収まらない時の縮退がない。1080p/100%の右下へ時計8個で先頭 y=-261。別件として `src/services/config.cpp:94,197–218,302–324` は最大12件読取後に不足する種類を追加し、同じ schemaVersion 1 で全件保存|自動配置が画面外へ出る。読取と保存の上限を揃え、必要な既定の行とユーザー保存分を分ける。16:9・縦長・混在 DPI で有効分が範囲内か、満杯の理由を提示。旧版の編集は最初の各種のみ残し、更新側の版条件にも伝わらない（A02/A11）。復帰後も ID と座標の再取得が可能な設計を受入条件にする|
|[PR #536](https://github.com/tstyr/Luardex/pull/536) `c720a41`（画素比較は `9c4978d`） 背景バッファの削減|**P2・比較試験。** `src/app/tool/launcher_backdrop.cpp` の循環行と閾値計算を本体から抜き出して120条件を比較し、tone/spread の出力一致。2560×1440の4行で中間領域は122,880 B。最終 DIB は一枚で14,745,600 B残る|演算と一時領域には利点あり。追加差分は同一の初回表示だけで未取得の背景を再利用。画素演算は同じ。背景変更と連続開閉時に古い世代を破棄し、初回選択までを測り、PR #518 と同じ指標の取り違えを避ける。4K、回転、長時間使われない時の解放、暗色・明色・高コントラスト、壁紙差し替え中の世代破棄を確認。#491 に集約|
|[PR #537](https://github.com/tstyr/Luardex/pull/537) `853b05a` ウィジェットの隙間配置|**P1・境界をモックで確認。** `src/plugins/widget_place.h` の clear は既存領域を15 DIP広げるが候補座標は16 DIP離す。600×300の作業域で既存 `[0,200]`・`[430,600]` の全高の間に200×100を置く。候補 (215,16) は clear の条件を満たし、実装は重なる (384,16) にフォールバック|Linux 化された widget-arrange は合格。候補と判定で同じ間隔を使い、狭いが置ける状態と満杯の重なりを区別する。境界の±1 DIP と高 DPI 丸めを試験に追加。#535 の標準ウィジェットは別経路なので双方で確認|
|[PR #294](https://github.com/tstyr/Luardex/pull/294) `148d045` OSS ライセンス案|**P0・出荷判断。** `docs/licenses.md` と `packaging/Build-{Portable,PluginSdk}.ps1` の差分では条件は案で、setup・更新ペイロードに未同梱。SDK/サンプル、ロゴ、既配布版、権利者の合意は未確定|適用を確約せず、同意と配布ごとの LICENSE/NOTICE・対応ソースを実物で確認。main との競合解消は合意と並行できる。プロセス分離だけで全ケースの法的な扱いは結論づけない。公開文は管理者が最終確認|

## 監査後半に追加された PR

|PR と確認した先頭|重大度・根拠・発生条件|影響と受入条件|
|---|---|---|
|[PR #538](https://github.com/tstyr/Luardex/pull/538) `edb3256` 非表示前の再検査|**P0・単体試験合格、統合待ち。** `src/recovery/taskbar_transaction.h` は記録を保存してから各トレイとガードを確認。正規値0/2のジャーナルを扱う。 `recovery.cpp` では確認から非同期の SW_HIDE までに手順上の隙間が残る|記録していない操作をしない前提と、同時の Explorer 交代時に復旧へ進むことを検査。#510/#511 とそれぞれ機械的なマージは可能だった。3変更を合わせた状態の操作順とエラー経路は A01。既存 Issue に集約|
|[PR #539](https://github.com/tstyr/Luardex/pull/539) `9374982` 一時ファイルの確保|**P1・静的。** `src/core/storage.cpp` の CREATE_NEW は一時名の競合と以前の復旧データの切詰めを防ぐ。すでに存在する保存先に二つの書き手が置換する場合、内容の世代は比較しない。ReFS の属性・ACL 再試行も残る|初回の競合保護と、複数回の連続保存で .bak が意図した直前版になることを区別。後者は必要な呼び出し元だけ直列化。読み取り専用・ACL・復旧記録、#534/#535 と合流後の ConfigScenario を確認|
|[PR #540](https://github.com/tstyr/Luardex/pull/540) `b77b5d9` SDK の検索文脈|**P1・静的。** `sdk/cpp/luardex_plugin.h` は新しい文脈コールバックを優先し、旧関数へフォールバック。検索ループ自体は同期なので、worker の検索中に届く cancel はリソースを即時解放できない。 `SearchRequest::query` はコール中のみ有効な view|旧 SDK と新 SDK に同じ JSONL を流し、世代省略を0扱いする契約、limit 1/8と異常値、古い結果が選べないことを確認。非同期実装が文字列を保持する場合は範囲内で所有コピーを作る。F01/P01 は待機・非同期配送の残件に限定|
|[PR #541](https://github.com/tstyr/Luardex/pull/541) `8fae3d1` タイル配置の失敗からの復帰|**P1・モック合格、入力は未確認。** `src/app/tool/{launcher_tiles.h,launcher_screen.cpp}` で一括失敗後に全件を再配置。個別 SetWindowPos まで拒否されるとログを出すが、visibleGrid とキーの選択状態は新ページへ進む|同じ場所に前のタイルが残った状態で新しい内容を選ばないか確認。失敗スロットの一時無効化か配置の再試行を検討。ASan/UBSan の launcher-tiles 1件の合格と、名前とクリック対象の一致を分ける。#491/#536 と統合後再測定|
|[PR #542](https://github.com/tstyr/Luardex/pull/542) `e40e839` MF ヘッダーの局所化|**P1・静的。** `src/desktop/wallpaper.{h,cpp}` の前方宣言と include 順を審査。統計ログの例外境界は改善するが、jthread の代入は準備スレッド完了を待つ。デバイス停止中の上限は A13 に残る|Windows SDK 26100 の通常／PCH／ASan コンパイルと構造体パッキングの検査。GDI・MF・D3D の終了順、遅いデバイスでの `--exit` とタスクバー復旧を確認|
|[PR #543](https://github.com/tstyr/Luardex/pull/543) `a11b9b4` 壁紙の監視と通知の寿命|**P1・単体試験合格。** `src/app/panels/wallpaper_updates.h` がパスの所有者となり、post 失敗時の破棄を検査。 `wallpaper_panel.cpp` は post の失敗で監視ループから出るため、開いたまま再表示せずに回復する経路は要確認|閉じた画面の古いデータを防ぐ変更は進める価値あり。一時的な配送失敗後に次の壁紙へ追従するか、監視終了を伝えるかを確認。再描画中の COM 遅延とは別。新規の所有権変更は担当 PR に任せる|
|[PR #544](https://github.com/tstyr/Luardex/pull/544) `ceb18a5` 空の CTest を失敗扱いにする|**P1・構成の試験合格。** `CMakePresets.json` と `.github/workflows/windows-release.yml` で Release/Debug/ASan に同じ noTestsAction。3構成で成功/0件/失敗の終了コードを確認。0件以外でも出荷に必要な特定テストが欠ける場合は件数だけでは防げない|候補の JUnit で必須テスト名と構成を照合し、公式サンプルの CLI 検証まで成功した候補だけを出荷票へ記録。 `tests/Plugin-External.ps1` の追加診断は担当案を利用。Windows での PowerShell／Build.ps1 は未実行|
|[PR #545](https://github.com/tstyr/Luardex/pull/545) `8762bce` 初回の検索コントロールを遅延生成|**P1・静的。** `src/app/tool/search.cpp` の fillResults は一覧生成に失敗すると appSearch を立てずに戻る。`src/app/app_lifecycle.cpp` の handleSearchKey も false となり、同じ Enter がグリッドのキー処理に渡る。非空の検索欄と見えているタイルがあれば、検索結果を選ぶつもりでグリッドの先頭を起動し得る|一覧作成を強制失敗にして、意図しない起動は0件、入力を残して再試行できることを確認。検索欄にクエリがある間は Enter を消費し、失敗理由を表示する案。#491 の受入に初回入力と Tab/IME を入れる|

## 調査中に統合された変更

- **#534 `026587b`** が #533 の ReFS での保存を書き直した。 `src/core/storage.cpp:73` は ERROR_ACCESS_DENIED 時に `REPLACEFILE_IGNORE_MERGE_ERRORS` で再試行。PR には ReFS Release の118件合格と読み取り専用の拒否がある。診断対象はファイル属性、DACL の継承、.bak、置換途中の失敗が同時に起きる場合。インストール配下かユーザーデータか、共有フォルダーか、どの書込先に代替を許すか確認し、必要なら適用範囲を絞る。権限差そのものは今回未測定。既存 PR のフォローアップとして扱う。
- **#532 `8ebbc8c`** が標準ウィジェットを独立描画。 `src/graphics/motion_stage.cpp:195` で1枚ごとに DComp target と非表示 holder を持つ。 `src/desktop/widget.cpp:78` は描画に失敗すると attachFailed で破棄し10秒後に再試行。WorkerW 再作成、DComp を使えないセッション、デバイス喪失、ロック解除における復帰と繰り返す時のピークをベータ表に追加。複数個を増やす #535 より先に、3個の既定構成を測る。
- **#526 `4db7c19` 系列から main `c419683`**。設定の端をドラッグしたときのサイズ変更と倍率変更時の配置を統合済み。 `tests/WindowScenario.cpp` の判定と、DPI 変更中の入力・フォーカス・範囲の実機証跡は別扱い。サイズ変更そのものを新規提案にしない。

## 取り込み順に関する提案

1. 復旧の #510/#511/#538 を候補 SHA 上で確認し、#6 の操作を通す。1画面で通常起動と復旧が動くことは、再起動や副画面での条件を代替しない。
2. #535 を #532 統合後の main に向け、#534 と重なる設定試験を合流。新形式で保存→旧版→新版を使用する試験を先に合意する。#537 のテストシムは別の CTest として確認。
3. #536 と #530 は実機の効果と挙動が確認できた対象だけを候補に含める。#528 は独立した学習材料と検証。正式な SDK の採用条件は公開契約の一部として審査する。
