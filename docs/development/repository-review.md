# リポジトリ構成監査と移行計画

> 2026-12-31 の追記: 下の「文書の競合と整備」にある、旧記録を同じパスで保持する方針は改めました。過去の版の記録は、見出しを変えずに [archive](../archive/README.md) などへ移しています。いまの置き場所は [索引](../README.md#置き場所) を参照してください。

## 調査範囲

2026-12-29 UTC。基準は [main 3fb513d](https://github.com/tstyr/Luardex/tree/3fb513dab8046872c532c9f95c2a76a8f3ed425e)。追跡対象668ファイル、77ディレクトリを Git ツリーで再帰棚卸しし、ソース・ビルド・テストの入口、サイズ上位、共有ヘッダーの参照、文書と実機記録を照合しました。公開版は [v0.1.0-alpha.8](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.8)。基準 main は公開タグから111コミット進んでいます。Open Issue 29件と Open PR 20件は確認時点の値です。 [Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen) · [PR](https://github.com/tstyr/Luardex/pulls?q=is%3Apr+is%3Aopen)

PR #546 はドラフト、未マージです。先頭 `36fe8f96480c8afc1a888b6c31b8ee8240c97955`、監査基準 `3aaeebc94264f741319f2a9313e7d6ab82596713`。9資料のうち、A01/A14 の復旧、A02/A11/A12 の保存・更新、A04/A05/A16 の操作と終了、B1〜B8 の出荷条件、C01/C04/C05 の契約・配布を、該当の台帳行、リリース判定、分割計画に反映しました。監査後の Media Foundation の構造体パッキング局所化と配布監査の Git 引数変更を確認し、壁紙・配布の試験条件を照合しています。証跡と分析は監査 PR の固定 SHA にあります。 [PR #546](https://github.com/tstyr/Luardex/pull/546) · [改善項目](https://github.com/tstyr/Luardex/blob/36fe8f96480c8afc1a888b6c31b8ee8240c97955/docs/audit/improvements.md) · [監査時の検証](https://github.com/tstyr/Luardex/blob/36fe8f96480c8afc1a888b6c31b8ee8240c97955/docs/audit/verification.md)

## 構成と責務

| パス | 追跡数 | 責務と確認結果 |
| --- | ---: | --- |
| ルート | 11 | README 日英、貢献、AI ルール、変更履歴、窓口、ビルド入口。製品ビルドは CMake と Build.ps1 に集中。 |
| [src](../../src/) | 282 | app は UI と Windows メッセージ、core は保存・同期等の共有基盤、desktop は壁紙・標準ウィジェット・ウィンドウ追跡、graphics は共通表示、services はデータ取得と設定。plugins は host/worker/registry、recovery はガードと記録、launcher・setup・update・updater は各配布経路、tools は作者向け診断、resources はマニフェスト・アイコン。 [モジュール表](../architecture.md) |
| [tests](../../tests/) | 113 | 直下の C++ は主に Windows CTest。portable は共有ロジックと SDK 検査、hardware は対話セッション・計測、update／plugins／registry／gallery は領域別。PowerShell のスモーク・測定と CTest は目的が異なる。 |
| [sdk](../../sdk/) | 39 | C++ ヘッダー、CMake 支援、JSON 契約、4つの外部向けテンプレート。雛形の AGENTS は消費者向けで、ルート AGENTS と併用。 |
| [samples](../../samples/) | 89 | 16種のプラグイン例と付属 manifest・台本・ビルド。作者向け公開物と製品内の標準ウィジェットは別経路。 |
| [packaging](../../packaging/) | 15 | ポータブル ZIP、MSIX、setup、プラグインと SDK、署名・インベントリ検証。意図的に追跡するアイコン・画像資産あり。 |
| [registry](../../registry/) | 11 | 公開一覧の作成、スキーマ、サイト、公開済み版の制約。実際の公開運用は [プラグインレジストリ](../plugin-registry.md)。 |
| [cmake](../../cmake/) | 5 | バージョン、PCH、サニタイザー。ルート CMake が主ターゲットとテストを登録し、update は独立した CMake。 |
| [.github](../../.github/) | 11 | 5つの workflow が Windows build/CI、draft release、portable C++、SDK schema、registry を担当。Issue と PR の入力様式を配置。path filter と成果物は候補ごとに確認。 |
| [docs](../) | 92 | 版別仕様と記録、設計、開発・配布・復旧、実機手順、alpha.8 監査。図・動画は設計参照、監査の Python/C++ は再現コード。 |

棚卸しでは、無視ルールに一致する追跡済みファイルはありませんでした。設計比較の動画2本は約4.34 MB・2.03 MB で、削除すると設計記録のリンクが失われます。その他の大きい資料は実機手順書で、操作を参照する単位は既存の HW-ID と節を維持しました。大きなファイルの一覧は `git ls-files -z | xargs -0 du -b | sort -nr`、サブディレクトリ一覧は `git ls-tree -rd --name-only <SHA>` で再現できます。

## 文書の競合と整備

| 以前の構成 | 整備後 |
| --- | --- |
| `docs/` 直下に版別・現行資料が混在し、入口が README、引き継ぎ、要求台帳に分散。 | [索引](../README.md) と [開発状況](../status.md) で入口を固定。現行の要求を先頭に置き、旧記録は同じパス・見出しで保持。 |
| 既知の制約に書かれた日本語のみ・壁紙の遷移なしは alpha.8 の記述。現行履歴には英語主要画面、静止画の遷移、画面選択がある。 | 制約を公開版の説明として分類。現行の提供範囲は [要求台帳](../requirements.md) で追い、候補にのみある変更は条件付きで記録。 |
| backlog に実機順・リリース条件、実機手順書に進行表と報告先、要求台帳にも過去の合否。 | [ロードマップ](../backlog.md)、[リリース判定](../release/readiness.md)、[実機台帳](../testing/実機検証項目.md) に役割を持たせる。82件の元手順と試行データ、従来の GitHub URL を保持。 |
| 開発ルールが AGENTS、CONTRIBUTING、引き継ぎ、melo に重複。 | 共通ルールは AGENTS、日々の手順は [共同開発](workflow.md)、melo は接続可能時のリンク共有。 |
| 旧資料に MB と MiB の表記差、Server／RDP と Windows 11 の異なる計測が併存。 | 既存 HW-P01 の実装単位を [性能目標](../performance-targets.md) で明示し、測定値を各証跡へリンク。 |

## 競合する境界と段階的な移行

| 境界 | 根拠と影響 | 独立して進める順 |
| --- | --- | --- |
| App／設定／Win32 画面 | `app.h` 1,811行、cpp 47本から直接参照。`settings_pane.cpp` 1,944行、`app_messages.cpp` 1,126行。未マージのランチャー・復旧は共有メッセージや画面座標に触る。 | 現行の入力と終了の CTest／実機証跡を固定 → 設定の純粋な配置・データ境界から分ける → HWND・メッセージ・終了順を別 PR で検証。 |
| Explorer／AppBar／保存 | `app_display`、Dock、`recovery`、storage に跨る。#510/#511/#538 は復旧の別段階、#539 は保存。ReFS 保存は #534 が基準。 | 対象 PR の依存をそろえる → HW-R01〜R04・S01〜S03 と旧版復帰を先に実証 → 復旧・保存を機能別の PR で扱う。 |
| ランチャーと描画 | `launcher_screen.cpp` 1,468行、`app_grid.cpp` 1,234行。#536/#541/#545/#547 が背景、配置、初回表示、再レイアウトを変更。#543 は壁紙パネルの寿命。 | 候補ごとに試行を分離 → 同一候補で組合せ試験 → ビュー状態と明示した入力状態の境界を計測付きで分割。 |
| PluginManager と SDK／ギャラリー | `plugin_manager.cpp` 1,403行、`PluginScenario.cpp` 2,878行。`src/update` のパッケージ処理をプラグインも共有。#528/#540 は契約、#530/#537/#550 は個別 UI と挙動。 | wire とスキーマ、実ホストの互換試験を揃える → 状態、worker、パッケージの所有権を独立レビュー → 共有処理の移動は製品と SDK の外部ビルドを保って別 PR。 |
| ウィジェット設定 | #532 が既に main。#535 → #548 → #551 は配置形式・編集・大きさの積み重ね。 | 旧設定移行と往復の証跡 → 画面別編集 → 大きさと混在 DPI。各 SHA を固定し、他機能のリファクタリングと分ける。 |
| CMake／テスト分類／命名 | root CMake が多数のテストターゲットを登録。C++ 製品ファイルは snake_case、旧テストは PascalCase の Scenario、Python/PowerShell の既存規則は別。#544 が空 CTest の判定を変更中。 | 現在のターゲット・CTest 名を固定 → 境界単位で新規テストを既存サブ領域へ → 同じテスト名と preset を保って CMake の分割を検討。命名は新規ファイルから近隣に合わせる。 |

作業への変換は [Issues](https://github.com/tstyr/Luardex/issues) と [既存分割計画](../refactoring-plan.md) を起点に行います。PR の状態と最新先頭は [GitHub](https://github.com/tstyr/Luardex/pulls) を参照してください。候補の CI の変更は #544、ライセンスは #294 の判断を追います。
