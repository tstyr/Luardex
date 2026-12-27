# Luardex プラグインの開発ルール

- この雛形のフォルダーで作業します。`plugin.json` の API は 0、manifest は 1 です。同じ版の SDK に含まれる `docs/plugin-protocol.md` と `schemas/` を参照します。
- `plugin.json` の名前と説明には、改行などの制御文字、文字の向きを変える記号、見えない記号を使えません（結合した絵文字は使えます）。`LuardexPluginTool validate` が項目と記号を示します。
- 検索の候補は `luardex::Results` で組み立てます。制限と届き方は仕様の「ランチャー検索」に従います。
- 本体の src、App、Config、ルート CMake に依存せずに完成させます。設定とイベントは `luardex_data.h`、定期処理は `luardex_refresher.h` を使います。
- stdout は通信に使います。診断は SDK の `log()` へ送り、個人情報や秘密情報を渡しません。callback は状態を読んですぐ返し、長時間の処理はバックグラウンドへ移します。
- ファイルに保存する場合は、`plugin.connected` で受け取る `host.dataFolder` に置きます。実行ファイルの場所から保存先を組み立てず、パスはログに出しません（`docs/plugin-development.md` の「データの保存先」）。
- 入力した語を記録、保存、外部へ送信しません。送る必要がある場合は、利用者にわかる説明と同意を用意してください。結果の選択で、任意のコマンドやプログラムを実行しません。
- [README](README.md) の CMake、`ctest`（smoke と `test.json`）、validate を順に実行します。動作を変えたら `test.json` の期待も変えます。開発プロファイルに置き、設定で明示して有効化します。候補の表示と選択、対象の再起動、無効化、終了、削除を確認します。
- 実装済み・検証済み・実機確認待ちを分け、SDK/API 版と使用したコマンドを報告します。
