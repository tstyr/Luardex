# Luardex C++ 展開パネルのプラグイン

トップバーの「状態」を押すと開くパネルの例です。画面の部品（文字、アイコン、ボタン、切り替え、スライダー、進捗、区切り線、バッジ、ラベル、数値、横並び、縦並び、グループ、カード、余白、一覧、画像、入力欄、格子、折れ線）をすべて使います。読み取るのはメモリの使用量と日付だけで、外部への通信はしません。再生中の曲の画像は本体が描き、プラグインには渡りません。入力したメモは、プラグインが動いている間だけ持ちます。定期的な更新はパネルが開いている間だけ動きます。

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

`smoke` はトップバーの項目を取得し、パネルを 1 回描画して部品数を表示します。

`ctest` は、このプラグインを起動して一通り描かせ、続けて [`test.json`](test.json) の操作と期待を確かめます。描いた内容を見るには `& $tool smoke --plugin-dir "$PWD/dist" --show` を実行します。別のプラグインを作るときは `LuardexPluginTool new --template cpp-panel --id <ID> --out <フォルダー>` を使います。ID、表示名、プログラム名が入れ替わります。

## 開発プロファイルに導入

```powershell
$root = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev/plugins'
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item dist (Join-Path $root 'system-status') -Recurse
& 'C:\Luardex\Luardex.exe' --dev-profile --keep-taskbar --settings
```

設定の「プラグイン」で「再読み込み」の後に System Status Panel を有効化し、トップバーの「状態」を押します。パネルは外側のクリックか Esc で閉じます。削除するときは、先に設定で無効化してから `system-status` フォルダーを取り除きます。

パネルを表示できるのは、`features` に `panel`、`native-ui`、`view-image`、`view-field`、`view-grid`、`view-chart` がある版の Luardex だけです。`plugin.json` の `requires` に書いてあるため、対応しない版では起動せず理由を表示します。仕様は `docs/plugin-protocol.md` を参照してください。
