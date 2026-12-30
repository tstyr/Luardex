# 現在の開発状況

- **公開版を確認**　[Releases](https://github.com/tstyr/Luardex/releases) と配布物に入る `VERSION.json` で、利用者が使っている版を特定します。
- **共同開発の基準を確認**　[main](https://github.com/tstyr/Luardex/tree/main) の最新 SHA を取得し、[要求台帳](requirements.md#現行の要求と実装範囲) と担当実装を照合します。過去版との差は [CHANGELOG](../CHANGELOG.md) と、対象タグからの Git 差分で確認します。
- **着手・レビューの重複を確認**　[Open Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen) と [Open PR](https://github.com/tstyr/Luardex/pulls?q=is%3Apr+is%3Aopen) をモジュール名・ファイル名・要求 ID で検索し、PR のベース、先頭、積み重ね関係を確認します。[共同開発の手順](development/workflow.md)
- **候補の品質を確認**　その SHA の [Actions](https://github.com/tstyr/Luardex/actions)、[実機台帳](testing/実機検証項目.md)、[リリース判定条件](release/readiness.md) を照合します。公開タグ、main、PR の結果を候補ごとに区別します。
- **次の優先順を確認**　[ロードマップ](backlog.md) から、作業の前提と目的を確認します。作業中の状態は GitHub に記録します。

## 現時点で確認すべき境界

標準タスクバーの復旧、設定保全、実機での操作と性能、本番配布・ライセンスが Beta 判定の中心です。機能が main にある場合でも、出荷経路が有効か、どの候補・環境で動作が確認できたかを別々に調べます。調査時点の版、PR #546 の状態と main との差分は [構成監査](development/repository-review.md#調査範囲) に記録しています。
