# Luardex プラグインの開発ルール

- この雛形のフォルダーで作業します。`plugin.json` の API は 0、manifest は 1 です。同じ版の SDK に含まれる `docs/plugin-protocol.md` と `schemas/` を参照します。
- `plugin.json` の名前と説明には、改行などの制御文字、文字の向きを変える記号、見えない記号を使えません（結合した絵文字は使えます）。`LuardexPluginTool validate` が項目と記号を示します。
- ウィジェットの画面はビュー（`luardex::View`）で組み立てます。部品、制限、操作の届き方は仕様の「ウィジェット」と「ビュー」に従います。
- 本体の src、App、Config、ルート CMake に依存せずに完成させます。設定とイベントは `luardex_data.h`、定期処理は `luardex_refresher.h` を使います。
- stdout は通信に使います。診断は SDK の `log()` へ送り、個人情報や秘密情報を渡しません。callback は状態を読んですぐ返し、長時間の処理はバックグラウンドへ移します。
- ファイルに保存する場合は、`plugin.connected` で受け取る `host.dataFolder` に置きます。実行ファイルの場所から保存先を組み立てず、パスはログに出しません（`docs/plugin-development.md` の「データの保存先」）。
- 定期的な処理は `widgetState` で開始し、画面から外れたら止めます。画面に出ていない間の監視や通信はしません。
- [README](README.md) の CMake、`ctest`（smoke と `test.json`）、validate を順に実行します。動作を変えたら `test.json` の期待も変えます。開発プロファイルに置き、設定で明示して有効化します。設置、表示の切り替え、操作、対象の再起動、無効化、終了、削除を確認します。
- 実装済み・検証済み・実機確認待ちを分け、SDK/API 版と使用したコマンドを報告します。
