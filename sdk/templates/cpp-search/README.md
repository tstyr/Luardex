# Luardex C++ ランチャー検索のプラグイン

ランチャーの検索に候補を出す例です。入力した語だけから、四則演算の結果、単位の換算、現在の日時と UUID を出します。選ぶと値をクリップボードへコピーします。通信、ファイルへの保存、ほかのプログラムの実行はしません。

`contributes` の `search` と権限 `launcher:query` は組で指定します。有効化の確認画面に、入力した語がこのプラグインへ渡ることが表示されます。仕様は SDK の `docs/plugin-protocol.md` の「ランチャー検索」です。

## ビルドと確認

必要なもの: Visual Studio 2022 / Build Tools の C++ x64、Windows SDK、CMake。このフォルダーは任意の場所へコピーできます。`LUARDEX_SDK` は配布内の `cpp` と `cmake` の親です。

```powershell
$sdk = 'C:\用意した SDK\sdk'
$tool = 'C:\用意した SDK\bin\LuardexPluginTool.exe'
cmake -S . -B build -G 'Visual Studio 17 2022' -A x64 "-DLUARDEX_SDK=$sdk"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$PWD/dist"
& $tool validate --plugin-dir "$PWD/dist"
& $tool smoke --plugin-dir "$PWD/dist" --search "12*3"
```

`smoke` は指定した語（省略時は `1+1`）で 1 回検索し、件数を表示します。`--show` を付けると候補も表示します。`test.json` には候補を選ぶ操作を入れていません。選ぶとクリップボードの内容が置き換わるためです。

`ctest` は、このプラグインを起動して一通り描かせ、続けて [`test.json`](test.json) の操作と期待を確かめます。描いた内容を見るには `& $tool smoke --plugin-dir "$PWD/dist" --show` を実行します。別のプラグインを作るときは `& $tool new --template cpp-search --id <ID> --out <フォルダー>` を使います。ID、表示名、プログラム名が入れ替わります。`plugin.json` の `preview` は、設定の「詳しく」に出す見本です。自分のプラグインの内容に直してください。

## 開発プロファイルに導入

```powershell
$to = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev\plugins\LuardexSearchPlugin'
New-Item -ItemType Directory -Force $to | Out-Null
Copy-Item dist\* $to -Recurse -Force
& 'C:\Luardex\Luardex.exe' --dev-profile --keep-taskbar --settings
```

設定の「プラグイン」で「再読み込み」の後に Sample Search を有効化します。削除するときは、先に設定で無効化してから `LuardexSearchPlugin` フォルダーを取り除きます。

入れ直すときは、先に設定でこのプラグインをオフにしてから、上の `$to` の 3 行をもう一度実行します（動いている間は実行ファイルを上書きできません）。`dist` の**中身**を写すため、2 回目も入れ子になりません。`dist` からなくなったファイルは残るので、残したくないときは `LuardexSearchPlugin` フォルダーを消してから写します。「再読み込み」の後にオンに戻すと、内容の確認がもう一度出ます。

以前の手順で置いた `sample-search` フォルダーが `plugins` に残っていると、同じ `id` が 2 つになり、どちらも読み込まれません。残っていれば、プラグインをオフにしてから、そのフォルダーごと消します。自分で足したファイルがあれば、先に移します。
