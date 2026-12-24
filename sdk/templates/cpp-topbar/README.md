# Luardex C++ トップバープラグイン

Windows 11 の PowerShell で実行します。Visual Studio 2022 / Build Tools の C++ x64、Windows SDK 10.0.26100.0、CMake が必要です。このフォルダーは任意の場所へコピーできます。`LUARDEX_SDK` は配布内の `cpp` と `cmake` の親です。

```powershell
$sdk = 'C:\用意した SDK\sdk'
$tool = 'C:\用意した SDK\bin\LuardexPluginTool.exe'
cmake -S . -B build -G 'Visual Studio 17 2022' -A x64 "-DLUARDEX_SDK=$sdk"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix "$PWD/dist"
& $tool validate --plugin-dir "$PWD/dist" --json
& $tool smoke --plugin-dir "$PWD/dist" --action greet --expect-change --json
```

自分のプラグインでは `plugin.json` の ID、表示名、版を決めてください。通常の smoke はボタン操作を省略できます。例のテストは `greet` が invalidate を送り、表示を更新するところまで確認します。

`ctest` は、このプラグインを起動して一通り描かせ、続けて [`test.json`](test.json) の操作と期待を確かめます。描いた内容を見るには `& $tool smoke --plugin-dir "$PWD/dist" --show` を実行します。新しいプラグインを作るときは、このフォルダーを写す代わりに `LuardexPluginTool new --template cpp-topbar --id <ID> --out <フォルダー>` を使うと、ID、表示名、プログラム名が入れ替わります。

## 開発プロファイルに導入

```powershell
$root = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev/plugins'
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item dist (Join-Path $root 'topbar-hello') -Recurse
& 'C:\Luardex\Luardex.exe' --dev-profile --keep-taskbar --settings
```

設定の「プラグイン」で「再読み込み」の後に Top Bar Hello を有効化します。トップバーの Greet を押すと表示が切り替わります。「個別設定」の Greeting を保存すると、次の描画から挨拶が変わります。ライトテーマでボタンは Greet (light) と表示します。変更を反映するには対象を無効化してファイルを差し替え、再度有効化して確認します。実行ファイルか権限・機能の宣言を変えた場合、「再起動」では起動せず、再承認が必要と表示します。削除するときは、先に設定で無効化してから `topbar-hello` フォルダーを取り除きます。

プロトコルの詳細は SDK に含まれる `docs/plugin-protocol.md`（ソースツリーではリポジトリの `docs/`）を参照してください。
