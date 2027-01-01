# Luardex 開発ドキュメント

[現在の開発状況](status.md) · [担当別の入口](development/workflow.md#担当別の参照先) · [Windows 11 実機検証](testing/実機検証項目.md) · [開発ガイド](../CONTRIBUTING.md)

## はじめに

Luardex は、Windows 11 x64 の標準デスクトップに、トップバー、Dock、ランチャー、壁紙、通知、ウィジェットを加える C++20／Win32 アプリです。

- **実装を始める**　[AGENTS.md](../AGENTS.md) → [開発状況と GitHub の確認先](status.md) → [共同開発の手順と担当別資料](development/workflow.md)。
- **試用・ビルド**　[公開版](https://github.com/tstyr/Luardex/releases) または [開発ガイド](../CONTRIBUTING.md) を参照し、標準タスクバーを表示したまま `Luardex.exe --dev-profile --keep-taskbar --settings` で起動します。実行中の版や通常プロファイルを扱うときは [安全手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#1-守ること) に従います。
- **実機結果を残す**　[実機台帳](testing/実機検証項目.md) から担当の ID を選び、SHA と環境を固定して検証します。復旧キーは **Ctrl+Alt+Shift+F12**、コマンドは `Luardex.exe --restore-windows` です。 [復旧手順](recovery.md)
- **作業を引き継ぐ**　[引き継ぎの必須項目](development/workflow.md#途中で引き継ぐ) を対象の Issue／PR に残します。

## 情報の正本

| 知りたいこと | 更新する場所 |
| --- | --- |
| 現在の開発状況 | [開発状況](status.md) が入口。取り込み済みの実体は [main](https://github.com/tstyr/Luardex/tree/main)、作業中の状態・担当は [Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen) と [PR](https://github.com/tstyr/Luardex/pulls?q=is%3Apr+is%3Aopen)、公開版は [Releases](https://github.com/tstyr/Luardex/releases)。 |
| 機能の要求と実装範囲 | [要求台帳](requirements.md#現行の要求と実装範囲)。製品の設計判断は [設計](design.md)、表示は [デザインシステム](design-system.md)、外部プラグインの契約は [プロトコル](plugin-protocol.md) と [SDK スキーマ](../sdk/schemas/)。 |
| 開発順と優先理由 | [ロードマップ](backlog.md)。個別の担当・状態・完了条件は Issue／PR。 |
| Windows 11 実機検証の項目と判定 | [実機検証項目](testing/実機検証項目.md)。個別の操作は行の詳細にあり、測定値と証跡は候補ごとの記録を参照。 |
| 既知の問題 | 現行の不具合と修正状況は [Open Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen)。[既知の制約](known-issues.md) は alpha.9 利用時の説明。 |
| 性能目標・計測 | [性能目標と計測入口](performance-targets.md)。値の正本は版・環境ごとの測定記録。 |
| Beta／正式版の判定 | [リリース判定](release/readiness.md)。出荷済みの版の変更点は [変更履歴](../CHANGELOG.md)、公開時の記録は下の [リリース記録](#実装と運用の資料) と Releases。 |
| 技術的負債 | 個別の作業は [Issues](https://github.com/tstyr/Luardex/issues)。分割順と依存は [分割計画](refactoring-plan.md)、調査と対応候補は [構成監査](development/repository-review.md)。 |
| AI エージェントの共通ルール | [AGENTS.md](../AGENTS.md)。日々の作業と引き継ぎは [共同開発の手順](development/workflow.md)。 |

## 実装と運用の資料

- **設計・UI**　[実装と所有権](architecture.md)、[設計資料](design/README.md)、[描画とレイアウト](design/alpha4-rendering.md)、[トップバーの展開](topbar-dropdown.md)、[通知領域](tray-apps.md)、[UI Automation](ui-automation.md)、[テーマパック](theme-packs.md)、[デスクのファイル](desk-packs.md)、[自分のシーン](own-scenes.md)、[作業の進み具合](live-activity.md)。
- **プラグイン**　[開発](plugin-development.md)、[ホストの振る舞い](plugins.md)、[公開契約](plugin-protocol.md)、[レジストリ](plugin-registry.md)、[公式サンプル](../samples/plugins/README.md)。
- **開発**　[ビルド・貢献](../CONTRIBUTING.md)、[共同開発の手順](development/workflow.md)、[melo の引き継ぎ](melo-handoff.md)、[分割計画](refactoring-plan.md)、[GitHub 管理](github-maintenance.md)。
- **検証の手順**　[Windows 11 の短いスモーク手順](windows11-check.md)、[実機検証の指示書](testing/CODEX_REAL_HARDWARE_VALIDATION.md)、[追加の手順](testing/candidate-procedures.md)、[別の PC でのビルドと確認](second-pc-validation.md)、[設定画面の寿命の測定](testing/settings-lifetime.md)。
- **検証の証跡**　[ランチャー](testing/launcher-validation.md)、[コントロールセンター](testing/control-center-validation.md)、[プラグイン](testing/plugin-validation.md)、[Windows Server 2025](testing/windows-server-2025-validation.md)、[Windows Server 2025 の新機能群（2026-12-31）](testing/windows-server-feature-verification-2026-12-31.md)。
- **復旧・配布・セキュリティ**　[復旧](recovery.md)、[配布と更新](distribution.md)、[ライセンス状況](licenses.md)、[非公開報告](../SECURITY.md)。
- **リリース記録**　[alpha.7（公開の手順を含む）](release/alpha7.md)、[alpha.8](release/alpha8.md)、[alpha.9（性能の測定を含む）](release/alpha9.md)。
- **監査**　[構成監査](development/repository-review.md)、[技術監査](audit/current-state.md)（[対応状況](audit/improvements.md#対応状況)）、[alpha.8 配布監査と alpha.9 候補の判定](qa/alpha8/README.md)。

## 置き場所

| 場所 | 入れるもの |
| --- | --- |
| `docs/` の直下 | いまの製品と開発に使う資料。`alpha4-*.md` と `alpha5-*.md` の 4 つは、以前の URL を開いた人のための案内だけ。 |
| [`design/`](design/README.md) | 画面と描画の設計、比較の画像と録画。 |
| [`development/`](development/workflow.md) | 共同開発の手順と構成監査。 |
| [`testing/`](testing/実機検証項目.md) | 実機台帳、検証の手順、台帳が証跡に使う記録。 |
| [`release/`](release/readiness.md) | 出荷の条件と、版ごとのリリース記録。 |
| [`audit/`](audit/current-state.md)、[`qa/`](qa/alpha8/README.md) | 監査の記録と再現用のコード。 |
| [`archive/`](archive/README.md) | 役目を終えた、過去の版の記録。 |

版の記録は、直下に置かず、上の表の場所に置きます。役目を終えた資料は `archive/<版>/` へ移し、見出しは変えません。リポジトリの外から `main` の URL で参照されている資料を移すときは、元の場所に案内を残します。

## 過去の仕様と検証記録

当時の版・候補・環境の資料です。文中の「現在」「未検証」は、その時点の記述です。

| 版 | 記録 |
| --- | --- |
| alpha.1 | [仕様](archive/alpha1/specification.md)、[M0](archive/alpha1/m0.md)、[検証環境](archive/alpha1/environment.md)、[受け入れ試験](archive/alpha1/validation.md)、[性能](archive/alpha1/performance.md) |
| alpha.2 | [仕様](archive/alpha2/specification.md)、[検証](archive/alpha2/validation.md)、[性能](archive/alpha2/performance.md)、[UI 比較](archive/alpha2/ui-comparison.md) |
| alpha.3 | [仕様](archive/alpha3/specification.md)、[描画](archive/alpha3/rendering.md)、[検証](archive/alpha3/validation.md)、[性能](archive/alpha3/performance.md) |
| alpha.4 | [仕様](archive/alpha4/specification.md)、[検証](archive/alpha4/validation.md)、[性能](archive/alpha4/performance.md) |
| alpha.5 | [統合](archive/alpha5/integration.md)、[性能と計測手順](archive/alpha5/performance.md) |
| alpha.7 | [性能](archive/alpha7/performance.md)、[2026-12-23 作業記録](archive/alpha7/overnight-report-2026-12-23.md) |
| alpha.8 | [性能](archive/alpha8/performance.md) |
| 版によらないもの | [プラグイン API の設計案](archive/plugin-roadmap.md) |
