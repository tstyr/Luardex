# Luardex 共同開発の引き継ぎ

Windows 11 x64 の標準デスクトップに、可変カプセル、Dock、壁紙、通知、検索、ウィジェットを加えるネイティブアプリです。`main` が共同開発の入口、`v0.1.0-alpha.5` が公開中の配布版（プレリリース）です。 [ソース](https://github.com/tstyr/Luardex) · [配布版](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.5) · [開発ガイド](../CONTRIBUTING.md)

## 最初に確認すること

1. ポータブル ZIP を展開し、`Luardex.exe --keep-taskbar --settings` で標準タスクバーを表示したまま試します。稼働中の旧版がある場合は先に終了します。
2. トップバー、設定の外観と壁紙、Dock を確認します。復旧のショートカットは **Ctrl+Alt+Shift+F12**。UI に触れないときは `Luardex.exe --restore-windows` を実行します。 [復旧手順](recovery.md)
3. 自分の Windows ビルド・DPI・Hz で Release をビルドして、違いを Issue に書きます。製品の配布 EXE と開発ブランチのビルドは別々に記録します。 [実機検証](alpha4-validation.md)

## 守る動作

- Explorer、DWM、Snap、Alt+Tab などの Windows 標準のウィンドウ管理と共存します。常駐 UI は C++20/Win32 で動作します。
- トップバーは可変幅のカプセル。設定はサイドバー型。Dock は初期状態でウィンドウの重なりに応じて隠れます。
- 動画壁紙は通常作業中と最大化中も再生し、判別した全画面ゲームで停止します。実行ファイル名による停止ルールと、任意の省電力設定があります。
- 標準タスクバーを隠す前に RecoveryGuard を用意します。通常終了、独立した復旧コマンド、ガードによる強制終了後の復旧をそれぞれ確認します。

[初期仕様](specification.md) と [alpha.4 仕様](alpha4-specification.md) が仕様の出発点です。実装・実機確認・残件の区別は [要求台帳](requirements.md) に記録しています。旧版との差分は [変更履歴](../CHANGELOG.md) を参照してください。

## 作業を始めるとき

- 環境構築、初回ビルド、Codex Cloud・CLI と Claude Code、Issue から PR までの流れを確認します。 [開発ガイド](../CONTRIBUTING.md) · [AI 共通ルール](../AGENTS.md)
- 対象の実装ファイル、モジュールの依存、二人で共有する設定・描画・メッセージ・復旧処理を確認します。 [アーキテクチャと担当分担](architecture.md)
- 検証は Windows CI の形状・設定データと実機の操作を分けます。Issue の優先順位、既存 Issue の依存、次期候補を確認し、Windows 環境を使える担当を決めます。 [バックログ](backlog.md)
- GitHub の運用、管理権限が制限される場合の手順、リリースと配布を確認します。 [管理者ガイド](github-maintenance.md) · [セキュリティと重大障害の報告](../SECURITY.md)

## 現時点の確認と優先順位

alpha.4 は Windows 11・150% DPI・120 Hz で、設定14ページ、リサイズ、明暗、実メディア、Dock、タスクバー復旧、H.264 壁紙を確認しました。全画面の停止試験は登録済みのテスト EXE を使いました。

| 順 | 作業 | 完了の目安 |
|---|---|---|
| 1 | もう一台の Windows 11 で初回ビルド・起動 | 環境、起動、設定、標準タスクバー復旧の結果が揃う。 |
| 2 | アイドルCPUとカプセルのフレーム間隔 | 0.1364% のアイドルCPUと149〜201 msの展開時最大間隔を再現して原因を測り、画質を保ったまま再計測する。 |
| 3 | 実機マトリクス | 100・125・200% DPIの実画面、混在DPI、実ゲームの停止・復帰、スリープ復帰を確認する。 |
| 4 | 通知と復旧の境界条件 | 通知の許可・取消・実履歴、Explorer 再起動からの復旧を検証する。 |

UI・テーマ・アニメーションと Windows 連携・性能検証を分担し、App Core、描画基盤、設定スキーマ、ビルド・配布は一緒にレビューします。優先順位や担当は [Issues](https://github.com/tstyr/Luardex/issues) で更新します。

ガラスは透過と色・縁・影の合成です。真の背景ぼかしは未実装です。ポータブル版では通知一覧をポーリングします。通常時のタイマーは約1.5秒間隔ですが、Windows 側の読み取りが長引くと表示も遅れます。新しい通知は ID 指定でも先に読みますが、実機での効果は未確認です。署名済み MSIX でのインストールと削除は未検証です。 [既知の問題](known-issues.md) · [性能の条件と生データの見方](alpha4-performance.md)

## 友達に送る文面

> Luardex（旧 DesktopExtension）を一緒に開発するため、まず [引き継ぎガイド](https://github.com/tstyr/Luardex/blob/main/docs/handoff.md) と [alpha.5の配布版](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.5) を見てください。標準タスクバーを表示したまま試せます（alpha.5 は Windows 11 の実機では未確認です）。最初にあなたのPCでビルド・起動できるか確認して、DPIや動画壁紙の挙動の違いを [Issues](https://github.com/tstyr/Luardex/issues) に残せると助かります。作業は Issue ごとに分担し、PR でお互いにレビューしましょう。
