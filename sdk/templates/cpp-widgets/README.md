# Luardex C++ デスクトップウィジェットのプラグイン

デスクトップに置くウィジェットの例です。1 つのプログラムが、時計（秒と日付の表示を個別に設定できます）、システム情報（メモリの使用量と起動からの時間）、操作できるカウンターの 3 個を描きます。定期的な更新は、そのウィジェットが画面に出ている間だけ動きます。外部への通信はしません。

必要なもの: Visual Studio 2022 / Build Tools の C++ x64、Windows SDK、CMake。このフォルダーは任意の場所へコピーできます。`LUARDEX_SDK` は配布内の `cpp` と `cmake` の親です。

```powershell
$sdk = 'C:\用意した SDK\sdk'
$tool = 'C:\用意した SDK\bin\LuardexPluginTool.exe'
cmake -S . -B build -G 'Visual Studio 17 2022' -A x64 "-DLUARDEX_SDK=$sdk"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$PWD/dist"
& $tool validate --plugin-dir "$PWD/dist" --json
& $tool smoke --plugin-dir "$PWD/dist" --json
```

`smoke` は宣言したウィジェットを 1 回ずつ描画して部品数を表示します。

`ctest` は、このプラグインを起動して一通り描かせ、続けて [`test.json`](test.json) の操作と期待を確かめます。描いた内容を見るには `& $tool smoke --plugin-dir "$PWD/dist" --show` を実行します。新しいプラグインを作るときは、このフォルダーを写す代わりに `LuardexPluginTool new --template cpp-widgets --id <ID> --out <フォルダー>` を使うと、ID、表示名、プログラム名が入れ替わります。

## 開発プロファイルに導入

```powershell
$root = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev/plugins'
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item dist (Join-Path $root 'sample-widgets') -Recurse
& 'C:\Luardex\Luardex.exe' --dev-profile --keep-taskbar --settings
```

設定の「プラグイン」で「再読み込み」の後に Sample Widgets を有効化し、各ウィジェットの「デスクトップに置く」をオンにします。位置と大きさは、同じページの「配置を編集」で変えられます。削除するときは、先に設定で無効化してから `sample-widgets` フォルダーを取り除きます。

ウィジェットを置けるのは、`features` に `widget` と `native-ui` がある版の Luardex だけです。`plugin.json` の `requires` に書いてあるため、対応しない版では起動せず理由を表示します。仕様は `docs/plugin-protocol.md` を参照してください。
