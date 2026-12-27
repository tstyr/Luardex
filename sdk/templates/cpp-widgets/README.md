# Luardex C++ デスクトップウィジェットのプラグイン

デスクトップに置くウィジェットの例です。1 つのプログラムが、時計（秒と日付の表示を個別に設定できます）、システム情報（メモリの使用量と起動からの時間。低く置くと起動からの時間を省きます）、操作できるカウンターの 3 個を描きます。定期的な更新は、そのウィジェットが画面に出ている間だけ動きます。外部への通信はしません。カウンターの値は、本体が渡す保存先（`host.dataFolder`）の `count.txt` に残し、次に起動したときに読みます。

必要なもの: Visual Studio 2022 / Build Tools の C++ x64、Windows SDK、CMake。このフォルダーは任意の場所へコピーできます。`LUARDEX_SDK` は配布内の `cpp` と `cmake` の親です。SDK は 0.13.0-preview.1 以降が必要です（`dataFolder` を使うため）。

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

`ctest` は、このプラグインを起動して一通り描かせ、続けて [`test.json`](test.json) の操作と期待を確かめます。描いた内容を見るには `& $tool smoke --plugin-dir "$PWD/dist" --show` を実行します。別のプラグインを作るときは `& $tool new --template cpp-widgets --id <ID> --out <フォルダー>` を使います。ID、表示名、プログラム名が入れ替わります。`plugin.json` の `preview` は、設定の「詳しく」に出す見本です。自分のプラグインの内容に直してください。

## 開発プロファイルに導入

```powershell
$to = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev\plugins\LuardexWidgetPlugin'
New-Item -ItemType Directory -Force $to | Out-Null
Copy-Item dist\* $to -Recurse -Force
& 'C:\Luardex\Luardex.exe' --dev-profile --keep-taskbar --settings
```

設定の「プラグイン」で「再読み込み」の後に Sample Widgets を有効化し、各ウィジェットの「デスクトップに置く」をオンにします。位置と大きさは、同じページの「配置を編集」で変えられます。削除するときは、先に設定で無効化してから `LuardexWidgetPlugin` フォルダーを取り除きます。

入れ直すときは、先に設定でこのプラグインをオフにしてから、上の `$to` の 3 行をもう一度実行します（動いている間は実行ファイルを上書きできません）。`dist` の**中身**を写すため、2 回目も入れ子になりません。`dist` からなくなったファイルは残るので、残したくないときは `LuardexWidgetPlugin` フォルダーを消してから写します。「再読み込み」の後にオンに戻すと、内容の確認がもう一度出ます。

以前の手順で作った `sample-widgets` フォルダーが `plugins` に残っていると、同じ `id` が 2 つになり、どちらも読み込まれません。残っていれば、プラグインをオフにしてから、中にできた `dist` も含めてそのフォルダーごと消します。自分で足したファイルがあれば、先に移します。

ウィジェットを置けるのは、`features` に `widget` と `native-ui` がある版の Luardex だけです。`plugin.json` の `requires` に書いてあるため、対応しない版では起動せず理由を表示します。仕様は `docs/plugin-protocol.md` を参照してください。
