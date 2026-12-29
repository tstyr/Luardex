# 共同開発と引き継ぎ

Codex Cloud、Codex CLI、Claude Code が共通で使う手順です。共通ルールは [AGENTS.md](../../AGENTS.md) にあります。

## 作業開始

1. [開発状況](../status.md) から対象の Issue、Open PR、main の SHA を確認します。Issue がある場合は担当、完了条件、関連 PR とベースを確認します。着手内容、対象ファイル、重複時の取り込み順は Issue／PR で調整します。
2. `git status --short --branch`、`git fetch origin`、`git log -1 origin/main` と `git diff --stat origin/main...HEAD` で作業ツリーと基点を確認します。既存の変更を保持し、必要に応じ最新 main を基に独立ブランチ／worktree を使用します。積み重ね PR は親と依存する理由、比較先を記録します。
3. 下の表で担当分だけ開きます。製品の要求、実装、実機判定の文書が食い違うときは [情報の正本](../README.md#情報の正本) を見て、対象時点・版をそろえます。現行実装は対象 SHA のコードとテスト、公開版はタグ・成果物、作業状況は GitHub、実機結果は候補 SHA の台帳行を照合します。要求との差は Issue で確認します。

## 担当別の参照先

| 変更範囲 | 最初に読むもの | 追加確認 |
| --- | --- | --- |
| 起動・終了・Explorer・AppBar | [復旧](../recovery.md)、[所有権とイベント](../architecture.md#共有状態とイベント) | HW-A、HW-B04/B05、HW-R |
| トップバー、Dock、パネル、設定、ランチャー、UIA | [デザインシステム](../design-system.md)、[モジュール表](../architecture.md#モジュールと依存関係) | [UIA](../ui-automation.md)、HW-B〜E、HW-C、HW-L |
| Windows サービス、壁紙、組み込みウィジェット | [設計](../design.md)、[モジュール表](../architecture.md#モジュールと依存関係) | HW-E/F、HW-T05、HW-X13/X14 |
| プラグイン、SDK、サンプル、レジストリ | [公開契約](../plugin-protocol.md)、[開発](../plugin-development.md) | [レジストリ](../plugin-registry.md)、HW-G/W/T、対象 SDK の雛形ルール |
| 設定保存、インストーラー、更新と MSIX | [配布と更新](../distribution.md)、[復旧](../recovery.md) | HW-S/I/U、[リリース判定](../release/readiness.md) |
| 性能、計測、CI | [性能目標](../performance-targets.md)、[開発ガイド](../../CONTRIBUTING.md) | HW-P、[ポータブルテスト](../../tests/portable/README.md)、各 workflow |

## 並行開発とレビュー

- [競合しやすいファイル](../architecture.md#並行開発で先に相談するファイル) は、関数、設定キー、Win32 メッセージ ID、テスト登録単位で範囲を合わせます。共有ファイルの整理と機能変更は独立させます。
- 取り込み前には最新のベースと先頭を確認します。親へのマージだけでは main への到達を確認できないため、親が届いたら子のベースを main へ変更します。完了確認は `git fetch` と `git merge-base --is-ancestor <PR の先頭> origin/main`。Squash の場合は差分で確認します。取りこぼしの回収が必要なら最新 main の作業ブランチでマージコミットを使い、回収 PR も Squash しません。 [開発ガイド](../../CONTRIBUTING.md#issue-からマージまで)
- テストは変更箇所と同じ入口から実行し、Windows Release／Debug／ASan、Cloud Linux、模擬環境、Windows 11 実機で各々どこまで確認できたかを PR に記録します。CI の成功はログと対象 SHA を照合します。文書と台帳には `python3 tests/docs/check.py` を実行します。
- 要求や提供範囲の変更は [要求台帳](../requirements.md#現行の要求と実装範囲)、契約の変更は公開プロトコルと SDK、配布・復旧の変更は対応する手順を更新します。実機確認を要する場合は [台帳](../testing/実機検証項目.md) の既存 ID を更新するか、新 ID と詳細を追加します。既存 ID は改名・再利用せず、統合理由と後継を記録します。
- 完了時に、変更内容、候補 SHA、実行した検証と結果、未検証・残件の ID、関連 Issue、証跡、Windows 状態の復元を PR に記録します。出荷前に必要な実機作業は、担当と条件を Issue で共有します。

## 途中で引き継ぐ

Issue／PR にブランチ、ベースと最新 SHA、変更範囲、未コミットの作業場所、検証環境、試したコマンドと観測結果、残る実機 ID、次の操作、止まっている前提を記録します。実機作業では復元済みの Windows 設定と起動中の試験プロセスも記載します。個人情報を含む証跡は [報告手順](../../SECURITY.md) に従います。

melo が利用できるセッションでは [melo の引き継ぎ](../melo-handoff.md) で概要とリンクを共有できます。GitHub を通じて作業を引き継げます。
