# Luardex 技術監査 ①　現在地と出荷判断

2026-12-29 UTC、[main 3aaeebc](https://github.com/tstyr/Luardex/tree/3aaeebc94264f741319f2a9313e7d6ab82596713) が対象。公開タグ `v0.1.0-alpha.8` から109コミット進んでいる。監査は Cloud Linux 上で行った。実機の数値は出典当時の参考値。以下のパスはリポジトリ直下基準。

[改善と負債](improvements.md) ｜ [新機能](feature-proposals.md) ｜ [実行基盤](plugin-architecture.md) ｜ [互換性と配布](plugin-compatibility.md) ｜ [開発順と上位10件](roadmap.md) ｜ [検証記録](verification.md) ｜ [ベータ判定](beta-readiness.md) ｜ [並行 PR](open-pr-review.md)

**判断は開発継続、ベータ移行は保留。** 最大の価値は Explorer を残したまま、復旧可能なシェル拡張とプロセス分離したプラグインを組み合わせられること。次版では復旧の実証、設定を古い版で開くときの保護、版・公開契約の整合を優先する。次に「入れておける数」と「今動かす数」を分ける。OS 復旧、配布の信頼、プラグインの表現力は別々の合格条件で進められる。

## 何を根拠にしたか

- [README](../../README.md)、[AGENTS.md](../../AGENTS.md)、[開発ガイド](../../CONTRIBUTING.md)、[引き継ぎ](https://github.com/tstyr/Luardex/blob/3aaeebc94264f741319f2a9313e7d6ab82596713/docs/handoff.md)、[設計](../design.md)、[責務表](../architecture.md)、[要求台帳](../requirements.md)、[既知の制約](../known-issues.md)、[ベータ条件](../backlog.md)、[分割計画](../refactoring-plan.md)、[前回監査](../qa/alpha8/README.md) と実装・履歴を照合。前回の候補の CI 失敗は今回の HEAD の判定に転用しない。
- 859コミットの履歴から直近と関連パスを確認。リモート214枝（取得時）、うち164枝は先頭が main の祖先ではない。Squash や積み重ねがあり、この数は未実装数を表さない。例として `feature/402-plugin-recovery` に対応する再起動規則は main にある。再着手前に先頭の祖先判定と実差分の両方を見る。
- [Open Issue](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen) 29件、[Open PR](https://github.com/tstyr/Luardex/pulls?q=is%3Apr+is%3Aopen) 16件を照合した時点の整理。表の番号は同一リポジトリ。確認した先頭は [並行 PR](open-pr-review.md) に記録した。

|既存の担当範囲|監査での扱い|
|---|---|
|#494 [PR 511](https://github.com/tstyr/Luardex/pull/511)、#495 [PR 510](https://github.com/tstyr/Luardex/pull/510)、#6|明示復旧後の再確認と副画面再非表示は別々の変更。初回の取引を固める #538 も分けて確認し、統合後の順序試験を A01 にする|
|#341 [PR 526](https://github.com/tstyr/Luardex/pull/526)、#3、#106、#149、#445|設定の端のサイズ変更は #526 で統合済み。混在 DPI、Dock、バー、表示欠けは既存作業。#525 の見出し位置修正とも区別|
|#142、#257、#265、#273、#285、#296、#300、#340、#346、#491|ランチャー刷新・検証を継続。#512 の名前設定は取り込み済み。効果が出ず閉じた [PR 518](https://github.com/tstyr/Luardex/pull/518) の遅延ツールチップ案は再提案しない。F01 は候補の配信先と公平性に限定|
|#269、#278、#281、#295、#311、#314|メディア・音量・接続・コントロールセンターの画面改修は提案から外す|
|#2、#4、#5、#241、#251、#271|性能、動画、通知、パネル、ウィジェット、検索の実機待ち。Cloud 合格で閉じない|
|[PR 294](https://github.com/tstyr/Luardex/pull/294)|GPL 案は検討中。権利者の同意・再配布条件が確定するまで、SDK やサンプルの再配布可とは扱わない|

履歴上 `19635a4` の画面選択、`771938b` の前面アプリ別レイアウト、`c58a4ec` の主要画面の英語、`3794350` の初回設定、静止画の遷移、`61a7f75` のレジストリ検査は既存資産。バックログの候補欄や配布版の説明には時差がある。公開版・main・実機済みを分けて追う。

## 実装と依存関係

```text
main.cpp → App::run / init → Win32 メッセージループ → 各ウィンドウ・描画
             ├─ Recovery ↔ ガードプロセス / Explorer / 復旧記録
             ├─ Services・WindowTracker・索引 → スナップショット / メッセージ
             ├─ PluginManager → 個別 worker → PluginProcess → 子 EXE
             └─ 更新・ギャラリー → 取得 / 検証 / 展開 → 独立した適用処理
```

|観点|確認した挙動と評価|追跡先|
|---|---|---|
|責務と保守性|C++20、Win32、C++/WinRT。UI、デスクトップ、サービス、復旧、更新の分割は進む。反面 `src/app/app.h` は1,811行、47本の cpp が直接 include。設定の構築、入力、非同期寿命の変更が広く波及する|`src/app/app_messages.cpp`、`src/app/tool/settings_pane.cpp`、A07|
|依存と配布量|`CMakeLists.txt` の DesktopExtension は D2D/DWrite、GDI+、DWM、D3D11/MF、UIA、PDH、WinHTTP、bcrypt 等の OS ライブラリと静的 LuardexUpdateCore に依存。後者のパッケージ処理はプラグインも使用。MSVC ランタイムは静的。リンク宣言から常駐量は算出できない|`src/update/CMakeLists.txt`、`cmake/LuardexPrecompiled.cmake`、A09|
|起動と終了|`src/app/app_lifecycle.cpp` の init はバー・Dock 表示後にホットキー、ガード経由の非表示、サービス、復元、索引開始を行い、メッセージをポスト。表示ログと応答ログの間にも同期処理がある。shutdown は worker 停止・通知先切断を開始して後処理する|`src/app/app_messages.cpp` の startedDue、`src/app/tool/plugin_packages.cpp`、A04・A05|
|CPU・メモリ・描画|フレーム時計とメッセージを待機し、アイコン圧縮、表示時の更新、バックグラウンド画像取得を使用。1秒 tick にガード監視と UI 更新が同居し、5回ごとに再同期。毎回全処理が重いとは断定できない|`src/app/tool/launcher_icons.cpp`、`src/graphics/capsule_motion.cpp`、`src/app/app_messages.cpp:133`、A05|
|応答・入力|ランチャーのページ、背景、タイルとキーボード処理が密接。検索は IME 変換中を除外し世代で古い結果を破棄。設定の manifest 探索と有効化時のハッシュは同期呼び出し|`src/app/tool/launcher_screen.cpp`、`plugin_search.cpp`、`plugin_settings.cpp`（同ディレクトリ）、A04・F01|
|環境差|Windows 11 x64 が製品対象。`src/resources/app.manifest` は amd64、PerMonitorV2、長いパス対応。互換 GUID だけで Windows 10 対応は言えない。`packaging/AppxManifest.xml` は最低 10.0.22621.0 で Windows 10 を対象外にする。ポータブル版の起動可否は別問題|`src/plugins/widget_idle.h` は新旧省電力通知を併用。Explorer、DWM、WinRT、DPI は A10|
|障害復旧|`src/recovery/recovery.cpp` はガード、トレイ識別、監視を担当。`recovery_journal.cpp` は読めない記録を残し、破損時は現トレイも対象にして復旧後に隔離。Explorer が入れ替わる瞬間はモックの範囲外|`src/app/main.cpp`、[復旧](../recovery.md)、A01|
|設定と個人情報|製品・開発プロファイルを分離。設定は版0/1、項目単位の型回復、退避・バックアップ・置換。停止権限を正しく読めないときはプラグインを外す。通知履歴は DPAPI を使用。外部 EXE はユーザー権限を持つ|`src/core/data_profile.cpp`、`src/core/storage.cpp`、`src/services/config.cpp`、`src/services/history.cpp`、A02・A06・C02|
|更新・セットアップ|取得・署名検証、状態記録、ヘルスチェック、ロールバック、セットアップは実装あり。製品鍵リストが空で本番適用と署名付き出荷は保留。レジストリも独立した空の鍵リスト|`src/update/trusted_keys.h`、`src/update/apply.cpp`、`src/setup/setup.cpp`、`src/plugins/registry_keys.h`、A09・C04|
|品質|Release、Debug、ASan、SDK 外部ビルド、Linux の限定シナリオ、スキーマ検証がある。公開データとネイティブ判定の境界には差が残る。Windows CI は実機の代用にはならない|`.github/workflows/`、`tests/portable/`、A03・A08・C01|

## 性能をどう読むか

[alpha.8 の候補測定](../archive/alpha8/performance.md) は Server 2025 build 26100、i7-6700、GTX 1070、RDP 1画面 2560×1600・150%・32 Hz。初期設定でタスクバーを隠し、20秒後から40秒、本体＋ガード、交互5組の中央値は PWS 15.18 MiB、全論理 CPU 比 0.0680%。起動は交互各7回で表示235 ms、入力応答425 ms。対して [#491](https://github.com/tstyr/Luardex/issues/491) の155〜271 ms は `71e571f`、Windows 11 26300.10251、200/100 Hz・125/100% の2画面、空の開発プロファイルでの**初回全画面ランチャー**。測定対象も版も異なる。現 HEAD の CPU、PWS、GPU、入力遅延、フレーム間隔はすべて未測定。

採用判断では [AGENTS.md](../../AGENTS.md) の既定構成の関連プロセス合計 PWS 30 MB 以下、CPU 平均0.1%以下、入力1秒以内、アイドル GPU は極小を維持する。高負荷構成では本体＋ガード、各 Job、全体を併記し、利用者が選んだ追加負荷を区別する。[検証計画](verification.md) に条件を固定した。
