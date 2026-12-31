# Luardex 開発ドキュメント

[現在の開発状況](status.md) · [担当別の入口](development/workflow.md#担当別の参照先) · [Windows 11 実機検証](testing/実機検証項目.md) · [開発ガイド](../CONTRIBUTING.md)

## 情報の正本

| 知りたいこと | 更新する場所 |
| --- | --- |
| 現在の開発状況 | [開発状況](status.md) が入口。取り込み済みの実体は [main](https://github.com/tstyr/Luardex/tree/main)、作業中の状態・担当は [Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen) と [PR](https://github.com/tstyr/Luardex/pulls?q=is%3Apr+is%3Aopen)、公開版は [Releases](https://github.com/tstyr/Luardex/releases)。 |
| 機能の要求と実装範囲 | [要求台帳](requirements.md#現行の要求と実装範囲)。製品の設計判断は [設計](design.md)、表示は [デザインシステム](design-system.md)、外部プラグインの契約は [プロトコル](plugin-protocol.md) と [SDK スキーマ](../sdk/schemas/)。 |
| 開発順と優先理由 | [ロードマップ](backlog.md)。個別の担当・状態・完了条件は Issue／PR。 |
| Windows 11 実機検証の項目と判定 | [実機検証項目](testing/実機検証項目.md)。個別の操作は行の詳細にあり、測定値と証跡は候補ごとの記録を参照。 |
| 既知の問題 | 現行の不具合と修正状況は [Open Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen)。[既知の制約](known-issues.md) は alpha.9 利用時の説明。 |
| 性能目標・計測 | [性能目標と計測入口](performance-targets.md)。値の正本は版・環境ごとの測定記録。 |
| Beta／正式版の判定 | [リリース判定](release/readiness.md)。出荷済みの版ごとの記録は [変更履歴](../CHANGELOG.md) と Releases。 |
| 技術的負債 | 個別の作業は [Issues](https://github.com/tstyr/Luardex/issues)。分割順と依存は [分割計画](refactoring-plan.md)、調査と対応候補は [構成監査](development/repository-review.md)。 |
| AI エージェントの共通ルール | [AGENTS.md](../AGENTS.md)。日々の作業と引き継ぎは [共同開発の手順](development/workflow.md)。 |

## 実装と運用の資料

- **設計・UI**　[実装と所有権](architecture.md)、[設計資料](design/README.md)、[トップバーの展開](topbar-dropdown.md)、[通知領域](tray-apps.md)、[UI Automation](ui-automation.md)、[テーマパック](theme-packs.md)。
- **プラグイン**　[開発](plugin-development.md)、[ホストの振る舞い](plugins.md)、[公開契約](plugin-protocol.md)、[レジストリ](plugin-registry.md)、[公式サンプル](../samples/plugins/README.md)。
- **開発・検証**　[環境](archive/alpha1/environment.md)、[ビルド・貢献](../CONTRIBUTING.md)、[Windows 11 の短いスモーク手順](windows11-check.md)、[設定画面の寿命の測定](testing/settings-lifetime.md)、[Windows Server 2025 の新機能群の検証記録（2026-12-31）](testing/windows-server-feature-verification-2026-12-31.md)。
- **復旧・配布・セキュリティ**　[復旧](recovery.md)、[配布と更新](distribution.md)、[GitHub 管理](github-maintenance.md)、[ライセンス状況](licenses.md)、[非公開報告](../SECURITY.md)。
- **監査**　[構成監査](development/repository-review.md)、[alpha.8 配布監査](qa/alpha8/README.md)、[PR #546 技術監査（固定 SHA）](https://github.com/tstyr/Luardex/blob/36fe8f96480c8afc1a888b6c31b8ee8240c97955/docs/audit/current-state.md)。

## 過去の仕様と検証記録

以下は当時の版・候補・環境の資料です。文中の「現在」「未検証」はその時点の記述です。旧資料への URL と証跡を保持するため、既存パスを使います。

| 分類 | 記録 |
| --- | --- |
| 初期・マイルストーン | [初期仕様](archive/alpha1/specification.md)、[M0](archive/alpha1/m0.md)、[受け入れ試験](archive/alpha1/validation.md)、[初期性能](archive/alpha1/performance.md) |
| alpha.2 | [仕様](archive/alpha2/specification.md)、[検証](archive/alpha2/validation.md)、[性能](archive/alpha2/performance.md) |
| alpha.3 | [仕様](archive/alpha3/specification.md)、[描画](archive/alpha3/rendering.md)、[検証](archive/alpha3/validation.md)、[性能](archive/alpha3/performance.md) |
| alpha.4 | [仕様](archive/alpha4/specification.md)、[描画](design/alpha4-rendering.md)、[検証](archive/alpha4/validation.md)、[性能](archive/alpha4/performance.md) |
| alpha.5 | [統合](archive/alpha5/integration.md)、[性能](archive/alpha5/performance.md) |
| alpha.7／8 | [alpha.7 配布準備](release/alpha7.md)、[alpha.8 リリース](release/alpha8.md)、[alpha.7 性能](archive/alpha7/performance.md)、[alpha.8 性能](archive/alpha8/performance.md) |
| alpha.9 | [alpha.9 リリース](release/alpha9.md)（性能の測定を含む） |
| 機能ごとの証跡 | [ランチャー](testing/launcher-validation.md)、[操作センター](testing/control-center-validation.md)、[プラグイン](testing/plugin-validation.md)、[別 PC](second-pc-validation.md)、[UI 比較](archive/alpha2/ui-comparison.md) |
| 設計提案・当時の判断 | [プラグイン API 案](archive/plugin-roadmap.md)、[2026-12-23 作業記録](archive/alpha7/overnight-report-2026-12-23.md)、[alpha.8／alpha.9 候補監査](qa/alpha8/README.md) |
