# 現在の開発状況

- **公開版を確認**　[Releases](https://github.com/tstyr/Luardex/releases) と、`Luardex.exe` のプロパティか設定の「情報」に出る版で、利用者が使っている版を特定します（ポータブル ZIP に `VERSION.json` は入りません）。最新の公開版は [v0.1.0-alpha.9](release/alpha9.md) です。
- **共同開発の基準を確認**　[main](https://github.com/tstyr/Luardex/tree/main) の最新 SHA を取得し、[要求台帳](requirements.md#現行の要求と実装範囲) と担当実装を照合します。過去版との差は [CHANGELOG](../CHANGELOG.md) と、対象タグからの Git 差分で確認します。
- **着手・レビューの重複を確認**　[Open Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen) と [Open PR](https://github.com/tstyr/Luardex/pulls?q=is%3Apr+is%3Aopen) をモジュール名・ファイル名・要求 ID で検索し、PR のベース、先頭、積み重ね関係を確認します。[共同開発の手順](development/workflow.md)
- **候補の品質を確認**　その SHA の [Actions](https://github.com/tstyr/Luardex/actions)、[実機台帳](testing/実機検証項目.md)、[リリース判定条件](release/readiness.md) を照合します。公開タグ、main、PR の結果を候補ごとに区別します。
- **次の優先順を確認**　[ロードマップ](backlog.md) から、作業の前提と目的を確認します。作業中の状態は GitHub に記録します。

## 直近の取り込みと検証（2026-12-31）

- **取り込み済み**　外部連携ブリッジ（[#583](https://github.com/tstyr/Luardex/pull/583)）、シーンと画面構成の復元（[#586](https://github.com/tstyr/Luardex/pull/586)）、ウィジェットの刷新と重ね置き（[#588](https://github.com/tstyr/Luardex/pull/588)）、プライバシーシールドとマイク表示（[#589](https://github.com/tstyr/Luardex/pull/589)）、アクションパレット（[#590](https://github.com/tstyr/Luardex/pull/590)、[#596](https://github.com/tstyr/Luardex/pull/596)）、AI 使用量（[#591](https://github.com/tstyr/Luardex/pull/591)）、オンデマンド起動（[#592](https://github.com/tstyr/Luardex/pull/592)、[#598](https://github.com/tstyr/Luardex/pull/598)）、プラグインストア（[#593](https://github.com/tstyr/Luardex/pull/593)）、テーマパック（[#594](https://github.com/tstyr/Luardex/pull/594)）、横断連携（[#599](https://github.com/tstyr/Luardex/pull/599)）、進捗ピル・私的ウィジェット保護・OBS 用スクリプト（[#604](https://github.com/tstyr/Luardex/pull/604)）、一覧の公開ジョブの修正（[#605](https://github.com/tstyr/Luardex/pull/605)）、ストアの停止の修正（[#606](https://github.com/tstyr/Luardex/pull/606)）。
- **`windows-server` での確認**　新機能群を Windows Server 2025 の非 RDP コンソールで部分的に確認しました。[検証記録](testing/windows-server-feature-verification-2026-12-31.md) と実機台帳の 9 項目は `partial` です。実画面の確認の大半は `e2aa8687` で行い、#604 で加えた表示は自動テストだけです。
- **`windows-11-physical`**　この記録の範囲は Windows 11 の実機では未確認です。`windows-server` の結果を Windows 11 の判定には使いません。

## 現時点で確認すべき境界

標準タスクバーの復旧、設定保全、実機での操作と性能、本番配布・ライセンスが Beta 判定の中心です。機能が main にある場合でも、出荷経路が有効か、どの候補・環境で動作が確認できたかを別々に調べます。調査時点の版、PR #546 の状態と main との差分は [構成監査](development/repository-review.md#調査範囲) に記録しています。
