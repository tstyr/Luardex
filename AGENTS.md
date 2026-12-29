# Luardex の開発ルール

Codex Cloud、Codex CLI、Claude Code などで共通に適用します。着手時は [開発状況](docs/status.md) → [担当別の資料](docs/development/workflow.md#担当別の参照先) の順で確認します。資料一覧は [ドキュメント索引](docs/README.md) です。

## 製品方針

- Windows 11 向けの超軽量な C++20・Win32 ネイティブ拡張です。macOS、Seelen UI、Arch Linux のデスクトップ環境などから着想を得て、独自の統一された操作体験を作ります。
- Explorer、DWM、Snap、Alt+Tab、既存アプリとの互換性、標準のウィンドウ管理と安全なタスクバー復旧を維持します。
- 独自ウィンドウマネージャー、Explorer の置き換え、恒久的な OS 改変、常駐 UI への Electron・WebView2 の導入は禁止です。 [設計](docs/design.md) · [復旧手順](docs/recovery.md)

## 変更とレビュー

- Issue の範囲と完了条件に沿って作業します。原則 1 Issue・1 ブランチとし、独立した変更は PR を分けます。main への直接 push と force push は行いません。
- 同じモジュールやファイルを並行変更する場合は Issue・PR で先に調整します。共有ヘッダー、設定スキーマ、App、CMake、復旧処理の変更は、呼び出し元と影響範囲を PR に明記します。 [担当分担と依存関係](docs/architecture.md)
- 無関係な整形や大規模な移動を避けます。追加依存の目的と配布への影響を説明します。既存テストの削除によって検証を通さないでください。
- 新規コミットの前に `git var GIT_AUTHOR_IDENT` と `git var GIT_COMMITTER_IDENT` を確認します。本人に関連付けられるメールをリポジトリ単位で使います。Codex Cloud とローカル環境でそれぞれ確認し、既存コミットの作者と履歴を維持します。 [開発ガイド](CONTRIBUTING.md#issue-からマージまで)
- 手書きするコミットと Squash Merge の最終メッセージは、件名を `type(scope): 要約` とし、本文に変更理由を書きます。関連 Issue があれば `Refs:` に記録します。 [コミットメッセージ](CONTRIBUTING.md#コミットメッセージ)
- 作業前に Issue、作業中の PR、担当範囲を確認し、終わりに変更点と検証結果を残します。melo の接続を利用できる場合は共有コンテキストも参照できます。 [引き継ぎ手順](docs/melo-handoff.md)
- 積み重ね PR は親と比較ベースを明記し、作業完了前に変更が main に到達したことを確認します。 [共同開発とレビュー](docs/development/workflow.md#並行開発とレビュー)
- エラーを握り潰さず、Windows API の失敗時は現在の動作と代替経路を確認します。ダミーは完成扱いにせず、要求台帳と PR で実装済み・未実装、検証済み・未検証を区別します。 [開発ガイド](CONTRIBUTING.md) · [要求台帳](docs/requirements.md)

## 性能と検証

- 数値目標、測定条件と過去の結果は [性能目標](docs/performance-targets.md) を参照します。
- 実装・CI・Cloud の結果と実機の判定を分け、Windows 11 の候補 SHA と実機 ID を [実機台帳](docs/testing/実機検証項目.md) に記録します。UI 変更は明暗、DPI、Hz、入力範囲で確認します。
- 完了時の更新先、テストの記録と未完了作業の引き継ぎは [共同開発の手順](docs/development/workflow.md#並行開発とレビュー) に従います。

## プラグインの開発

- 作者向けの入口は [プラグイン開発](docs/plugin-development.md) と [雛形の AGENTS](sdk/templates/cpp-topbar/AGENTS.md) です。プラグインは公開 SDK と仕様でビルドできるようにします。
- 本体の変更では、アプリの表示先・イベント権限・通信契約・個別設定の影響を PR に記載します。通常の起動許可、セーフモード、プロファイル分離、復旧の順序を保ちます。

## 秘密情報と個人情報

API キー、アクセストークン、パスワード、署名証明書・秘密鍵、通知本文、個人設定、個人のローカルパス、不要な位置情報、認証情報を含むクラッシュログはコミット、Issue、PR、公開ログに含めません。共有する添付には合成した入力か、該当箇所を伏せた記録を使います。 [報告手順](SECURITY.md)
