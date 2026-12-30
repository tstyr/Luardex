# GitHub 管理者ガイド

## main とレビュー

- **Settings → Rules → Rulesets** または **Settings → Branches** で利用できる保護を選び、対象を `main` に限定します。PR 経由、もう一人の開発者の承認1件、force push とブランチ削除の制限を推奨します。
- 通常の PR は履歴の単位に合わせてマージ方法を選びます。複数の作者・ブランチを統合する PR はマージコミットを使用します。共有中のブランチを整理する前に依存 PR を確認します。
- Windows のチェック名は **Windows Release** のジョブ `release-x64`、`debug-x64`、`sanitize-x64` です。文書のみの PR ではパス除外によって起動しないため、これらのジョブは一律の必須チェックに設定せず、コード・ビルド構成の PR で成功をレビュー時に確認します。将来チェックを必須にする場合は、対象外でも結果を返す運用を先に検証します。
- Luardex は公開リポジトリです。2026年12月17日時点で `main` に適用されるルールセットは GitHub API から0件でした。双方で保護の設定を決めるまでは、PR の承認と該当する検証結果を確認してからマージします。
- 緊急修正も小さな PR を使い、使える復旧手順と試験状況を添えてレビューを依頼します。復旧操作自体は [復旧手順](recovery.md) に従います。

## Actions 利用枠

**Settings → Actions** で有効なワークフローを確認し、利用枠・利用実績・予算はリポジトリ所有者の **Billing & licensing** で確認します。既存の Windows Release は main への push、main 向け PR と手動起動を扱います。文書のみの PR を除外します。PR では同じ PR の古い実行を取り消し、main への push ではコミットごとに最後まで実行します。使用するアクションは固定 SHA、権限は読み取りのみで、シークレットとキャッシュは使用しません。確認用の成果物は 7〜14 日で消えます。

新規ワークフローは利用枠を確認できるまで `workflow_dispatch` を初期設定にします。確認できたら、必要なイベントと対象パスを PR で合意します。手動再実行は **Actions → Windows Release → Run workflow** で対象ブランチを選び、同じ SHA で成功済みなら結果を再利用します。 [ワークフロー](../.github/workflows/windows-release.yml) · [GitHub Actions の課金](https://docs.github.com/billing/managing-billing-for-your-products/managing-billing-for-github-actions/about-billing-for-github-actions)

## ラベルと Milestone

現在の `実機検証` を実機待ち、`good first issue` を初参加者向けに使用します。同じ意味の別名は増やしません。アクティブな Issue に合わせ、種類・優先度・主な Area を必要に応じて一件ずつ付けます。

| 分類 | ラベル |
| --- | --- |
| 種類 | `bug`、`enhancement`、`refactor`、`performance`、`documentation`、`testing`、`infrastructure` |
| 優先度 | `priority: P0`（重大障害・緊急復旧）、`priority: P1`（次期の優先作業）、`priority: P2`（通常の機能・配布改善）、`priority: P3`（将来） |
| Area | `area: core`、`area: rendering`、`area: animation`、`area: topbar`、`area: dock`、`area: media`、`area: control-center`、`area: settings`、`area: wallpaper`、`area: notifications`、`area: widgets`、`area: windows-integration`、`area: recovery`、`area: ci` |
| 状態・案内 | `needs-review`、`needs-design`、`実機検証`（Windows Test）、`blocked`、`good first issue` |

1. **Issues → Labels** で既存名と用途を確認します。必要なラベルだけを作成します。推奨色は種類 `5319e7`、優先度 `d93f0b`、Area `1d76db`、状態 `fbca04` です。既存ラベルは個々の利用状況を確認して扱います。
2. **Issues → Milestones** の「alpha.4 フォローアップ」を #1〜#6 の検証・再現の基準として使います。次のプレリリースの範囲が決まった段階で次期 Milestone を作り、採用した Issue を移すか、新規に関連付けます。期限は二人で合意できた場合に設定します。 [バックログ](backlog.md)

## GitHub Projects

1. 所有者の **Projects → New project → Table** で作り、公開範囲を確認してから Luardex をリンクします。二人に必要な権限を割り当てます。
2. **Status** の選択肢を `Backlog` → `Ready` → `In Progress` → `In Review` → `Windows Test` → `Done` に設定します。リポジトリのラベル、Milestone、Assignee を表に表示します。Priority・Area はラベルで管理し、Project 内の入力を増やさず運用できます。
3. まず #1〜#6 と採用した次期 Issue を追加します。Ready は担当・範囲・完了条件が揃った状態、Windows Test は実機確認待ち、Done は Issue の完了条件を確認した状態です。
4. Projects の作成・共有が使えない場合は Issue のラベル・担当・Milestone、PR のレビュー状態を利用します。 [GitHub Projects の作成](https://docs.github.com/issues/planning-and-tracking-with-projects/creating-projects/creating-a-project)

## リリース

1. 対象 Issue、残った既知の問題、実機担当、比較対象のタグを合意します。変更履歴、要求台帳、検証記録を更新する PR をマージします。 [変更履歴](../CHANGELOG.md) · [要求台帳](requirements.md) · [既知の問題](known-issues.md)
2. main 上の候補 SHA で x64 Release と CTest を確認し、配布予定の EXE で起動・復旧と変更箇所の Windows 実機試験を記録します。計測の対象と未検証項目をリリースノートに書きます。
3. 検証した SHA を確認して新しい注釈付きタグ `vX.Y.Z-alpha.N` を作り、そのタグを指定したドラフトを GitHub Releases で用意します。既存の配布タグやアセットの差し替えが必要な場合は、新しい修正版のタグを使います。
4. 検証済みポータブル x64 ZIP、必要なソース ZIP、測定記録を揃え、`Get-FileHash -Algorithm SHA256` で配布ファイルを照合できるようにします。クリーンな展開先で起動、復旧、ハッシュを確認し、alpha はプレリリースとして公開します。署名済み MSIX の配布は、署名・インストール・削除を検証した段階で判断します。 [alpha.4 のアセット](https://github.com/tstyr/DesktopExtension/releases/tag/v0.1.0-alpha.4)
