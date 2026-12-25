# Luardex 共同開発の引き継ぎ

Windows 11 x64 の標準デスクトップに、可変カプセルのトップバー、Dock、全画面ランチャー、壁紙、通知、ウィジェットを加えるネイティブアプリです。`main` が共同開発の入口、`v0.1.0-alpha.8`（プレリリース）が公開中の配布版です。 [ソース](https://github.com/tstyr/Luardex) · [配布版](https://github.com/tstyr/Luardex/releases) · [開発ガイド](../CONTRIBUTING.md)

## 最初に確認すること

1. ポータブル ZIP を展開し、`Luardex.exe --dev-profile --keep-taskbar --settings` で、標準タスクバーを表示したまま試します。動いている版がある場合は先に終了します。
2. トップバー、Dock、ランチャー、設定を開きます。復旧のショートカットは **Ctrl+Alt+Shift+F12**。画面を操作できないときは `Luardex.exe --restore-windows` を実行します。 [復旧手順](recovery.md)
3. 自分の Windows のビルド番号、表示倍率、リフレッシュ レートで Release をビルドし、違いを Issue に書きます。配布版の結果と、自分でビルドしたものの結果は分けて記録します。

## 守る動作

- Explorer、DWM、Snap、Alt+Tab などの Windows 標準のウィンドウ管理と共存します。常駐する画面は C++20 と Win32 で動かします。
- 標準タスクバーは、復旧ガード（別プロセス）の準備ができてから隠します。通常の終了、復旧コマンド、本体が落ちた後の復旧を、それぞれ確かめます。
- 動画の壁紙は、通常の作業中と最大化中も再生し、ゲームと判断した全画面アプリの間は止めます。
- プラグインは別のプロセスで動かし、表示先と受け取る情報を確認してから有効にします。

[初期仕様](specification.md) が出発点です。実装済み、実機で確認済み、残りの区別は [要求・検証台帳](requirements.md)、版ごとの違いは [変更履歴](../CHANGELOG.md) にあります。

## 作業を始めるとき

- 環境構築、初回ビルド、AI 開発環境、Issue から PR までの流れ: [開発ガイド](../CONTRIBUTING.md) · [AI 共通ルール](../AGENTS.md)
- 実装ファイル、モジュールの依存、共有する設定・描画・復旧処理: [アーキテクチャと担当分担](architecture.md)
- 次に何をするか: [ベータまでのバックログ](backlog.md)
- GitHub の運用とリリース: [管理者ガイド](github-maintenance.md) · [配布と更新](distribution.md) · [重大な障害と脆弱性の報告](../SECURITY.md)

設定の形式、App、描画の土台、復旧、ビルドと配布は、ほかの変更に広く影響します。PR に呼び出し元と影響範囲を書き、一緒にレビューします。

## いまの状況

alpha.7 では、全画面ランチャー、設定とパネルの作り直し、プラグインのパネル・ウィジェット・検索を加え、公開前に復旧、設定の保存、待機時の負荷を見直しました。alpha.8 は新しい画面を加えず、壊れた設定の読み方、プラグインの追加・更新、混んでいる PC での起動、終了時の動きを直した版です。

**いちばん大きな残りは、Windows 11 の実機での確認です。** alpha.8 までの開発は主に Windows Server 2025（1 画面、150%、リモート デスクトップ）で確かめています。試し方は [Windows 11 での確認手順](windows11-check.md)、Codex などに任せるときの項目と手順は [実機検証の指示書](testing/CODEX_REAL_HARDWARE_VALIDATION.md)、残りの全体は [バックログ](backlog.md)、分かっている制約は [既知の制約](known-issues.md)、性能の測定は [alpha.8 の性能](alpha8-performance.md)、公開前に確かめたことは [alpha.8 のリリース記録](alpha8-release.md) にあります。

## 友達に送る文面

> Luardex を一緒に開発するため、まず [README](https://github.com/tstyr/Luardex) と [引き継ぎガイド](https://github.com/tstyr/Luardex/blob/main/docs/handoff.md) を見てください。[配布版](https://github.com/tstyr/Luardex/releases) は、標準タスクバーを表示したまま試せます。最初に、あなたの PC でビルドと起動、復旧のショートカットを確かめ、Windows のビルド番号、表示倍率、リフレッシュ レートと一緒に Issue に書いてください。
