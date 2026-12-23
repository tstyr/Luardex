# Luardex C++ ランチャー検索のプラグイン

ランチャーの検索に候補を出す例です。入力した語だけから、四則演算の結果、単位の換算、現在の日時と UUID を出します。選ぶと値をクリップボードへコピーします。通信、ファイルへの保存、ほかのプログラムの実行はしません。

`contributes` の `search` と権限 `launcher:query` は組で指定します。有効化の確認画面に、入力した語がこのプラグインへ渡ることが表示されます。仕様は [plugin-protocol.md](../../../docs/plugin-protocol.md) の「ランチャー検索」です。

## ビルドと確認

```powershell
cmake -S . -B build -A x64 -DLUARDEX_SDK=<SDK のフォルダー>
cmake --build build --config Release
cmake --install build --config Release --prefix sample-search
LuardexPluginTool validate --plugin-dir sample-search
LuardexPluginTool smoke --plugin-dir sample-search --search "12*3"
```

`smoke` は指定した語（省略時は `1+1`）で 1 回検索し、件数を表示します。

## 使う

`sample-search` フォルダーをプラグインのフォルダーに置き、設定の「プラグイン」で「再読み込み」の後に Sample Search を有効化します。削除するときは、先に設定で無効化してからフォルダーを取り除きます。
