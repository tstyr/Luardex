# Luardex の開発ルール

Codex Cloud、Codex CLI、Claude Code などで共通に適用します。開発の入口は [引き継ぎガイド](docs/handoff.md) です。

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
- PR の「Merged」表示だけで作業完了と判定しません。積み重ねた PR は親ブランチへマージしても `main` に届きません。子 PR は親のマージ後にベースを `main` へ変え、完了前に `git fetch` して `git merge-base --is-ancestor <PR の先頭コミット> origin/main` を確認します。Squash Merge した場合は内容の差分で確認します。取りこぼしの回収は、最新の `main` からブランチを作ってマージコミットで取り込み、回収 PR も Squash Merge しません。 [開発ガイド](CONTRIBUTING.md#issue-からマージまで)
- エラーを握り潰さず、Windows API の失敗時は現在の動作と代替経路を確認します。ダミーは完成扱いにせず、要求台帳と PR で実装済み・未実装、検証済み・未検証を区別します。 [開発ガイド](CONTRIBUTING.md) · [要求・検証台帳](docs/requirements.md)

## 性能と検証

- 目標はアイドル時の関連プロセス合計の Private Working Set 30 MB 以下、アイドル CPU 平均 0.1% 以下、入力準備まで 1 秒以内、アイドル GPU 負荷を可能な限りゼロとし、60 Hz から高リフレッシュレートまで対応することです。実測値には条件、計測時間、集計範囲を添えます。 [alpha.4 性能比較](docs/alpha4-performance.md)
- UI 変更は Windows 11 実機で明暗、DPI、Hz、入力範囲を確認します。アニメーションではフレーム間隔、最大遅延、処理時間を記録します。実機を使えないときは対象を「実機検証待ち」として引き継ぎます。 [実機検証](docs/alpha4-validation.md)

## プラグインの開発

- 作者向けの入口は [プラグイン開発](docs/plugin-development.md) と [雛形の AGENTS](sdk/templates/cpp-topbar/AGENTS.md) です。プラグインは公開 SDK と仕様でビルドできるようにします。
- 本体の変更では、アプリの表示先・イベント権限・通信契約・個別設定の影響を PR に記載します。通常の起動許可、セーフモード、プロファイル分離、復旧の順序を保ちます。

## 秘密情報と個人情報

API キー、アクセストークン、パスワード、署名証明書・秘密鍵、通知本文、個人設定、個人のローカルパス、不要な位置情報、認証情報を含むクラッシュログはコミット、Issue、PR、公開ログに含めません。共有する添付には合成した入力か、該当箇所を伏せた記録を使います。 [報告手順](SECURITY.md)
