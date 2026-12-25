# 公式サンプル

本体の描く部品だけで作ったプラグインです。API キーは使いません。外部サービスと通信するのは `github` だけです。

| フォルダー | 内容 | 表示先 | 定期処理 |
| --- | --- | --- | --- |
| [clock](clock/main.cpp) | 時計。秒、24 時間表示、日付をウィジェットごとに設定 | ウィジェット | 表示中だけ。秒ありは 1 秒、なしは 1 分ごと |
| [system-monitor](system-monitor/main.cpp) | CPU とメモリの使用量 | トップバー、パネル、ウィジェット | パネルかウィジェットの表示中だけ 2 秒ごと |
| [gpu-monitor](gpu-monitor/main.cpp) | GPU の使用率と専用メモリ（Windows の性能カウンター） | 同上 | 同上。カウンターは表示中だけ開く |
| [media-control](media-control/main.cpp) | 再生中の曲と、前へ・再生・次へ | 同上 | なし。表示中だけ Windows のイベントを受け取る |
| [pomodoro](pomodoro/main.cpp) | 25 分と 5 分のタイマー。長さは個別設定 | 同上 | 停止中はなし。実行中は 1 分ごと、パネルかウィジェットの表示中は 1 秒ごと |
| [hydration](hydration/main.cpp) | 飲んだ水の数。slider、button、progress の例 | ウィジェット | なし |
| [pc-status](pc-status/main.cpp) | ディスクの空き、電源、ネットワーク。本体の通知（`events:power`、`events:network`）を受け取る例 | ウィジェット | ディスクだけ。表示中だけ 30 秒ごと |
| [file-search](file-search/main.cpp) | 名前の一部でファイルを探し、「フォルダーで表示」か「開く」 | トップバー、パネル、ウィジェット | ウィジェットで検索が終わるのを待つ間だけ 1 秒ごと |
| [notes](notes/README.md) | 2 枚のメモ。打つのが止まると保存する | トップバー、パネル、ウィジェット | なし |
| [todo](todo/README.md) | 2 つのやること一覧。加える、完了、並べ替え、消す | 同上 | なし |
| [github](github/README.md) | 設定した公開リポジトリのスター、Issue と PR、リリース、`main` の CI | 同上 | パネルかウィジェットの表示中だけ。15 分に 1 回 |

`hello` と `counter` は、通信層の確認に使う最小の例です。

## ビルドと導入

SDK の zip を展開した場合は `sdk\samples`、リポジトリではこのフォルダーで実行します。

```powershell
cmake -S . -B build
cmake --build build --config Release
cmake --install build --config Release --prefix dist
```

別の場所にコピーしてビルドするときは、`-DLUARDEX_SDK=<sdk フォルダー>` を指定します。

`dist` の下の 1 フォルダーが 1 つのプラグインです。

```powershell
..\..\bin\LuardexPluginTool.exe smoke --plugin-dir dist\clock
```

使うプラグインのフォルダーを、設定の「プラグイン」の「フォルダーを開く」で開く場所へコピーし、「再読み込み」の後で有効にします。

`ctest --test-dir build -C Release` は、全サンプルを起動して一通り描かせます。`clock`、`pomodoro`、`hydration` では、`test.json` に書いた操作と期待も確かめます。

`file-search` にも `test.json` があり、検索を実行しない操作だけを確かめます。

`notes`、`todo`、`github` にも `test.json` があります。`github` は通信しない操作だけです。

## 利用者の情報

`media-control` は、再生中の曲名と演者を Windows から直接読みます。manifest の `permissions` は本体が渡す情報だけを制限するため、この読み取りは有効化の確認画面に出ません。プラグインは利用者の権限で動くので、信頼できるものだけを有効にしてください。

`file-search` は、`permissions` が空のまま、Everything か Windows Search からこの PC のファイル名、場所、大きさ、更新日時を読みます。この読み取りも確認画面に出ません。

`notes` と `todo` は、書いた内容を `plugin-data` のフォルダーに暗号化せずに保存します。`github` は、設定したリポジトリ名を `api.github.com` に送ります。どれも `permissions` は空で、確認画面には出ません。保存先と消し方は各フォルダーの README にあります。

## 制約

- トップバーの項目は、画面に出ているかを本体が知らせません。値を出し続けるサンプルは常に動くことになるため、`system-monitor` と `gpu-monitor` はボタンだけを置き、値はパネルに出します。
- `system-monitor` の CPU は Windows の `GetSystemTimes` の値です。論理プロセッサが 64 を超える PC では、一部のプロセッサグループだけが対象になります。
- `pomodoro` と `hydration` の状態は、プラグインを終了すると消えます。
- `pc-status` が表示するのは、ドライブ文字のある固定ディスクのうち、Windows のあるドライブと、残りの割合が最も少ないほかの 1 台です。それ以外は台数だけを出します（残り 10% 未満の警告があるときは警告を優先します）。充電中かどうかは本体が通知しないため表示しません。
