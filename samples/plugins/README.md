# 公式サンプル

本体の描く部品だけで作ったプラグインです。外部サービスと API キーは使いません。

| フォルダー | 内容 | 表示先 | 定期処理 |
| --- | --- | --- | --- |
| [clock](clock/main.cpp) | 時計。秒、24 時間表示、日付、別の都市 2 つまでの時刻。大きくすると今週 | ウィジェット | 表示中だけ。秒を出すときは 1 秒、それ以外は 1 分ごと |
| [weather](weather/main.cpp) | 本体の天気（`events:weather`）で、今の値、これからの時間、この先の日。自分では通信しない | ウィジェット | 定期処理なし。表示中に、取得の 1 時間後と 3 時間後、都市と PC の日付の変わり目に 1 回ずつ |
| [calendar](calendar/main.cpp) | 今月の表、今日の印、前後の月、週の始まりの設定。予定表には接続しない | ウィジェット | 表示中だけ。日付の変わり目、時計の変更、スリープからの復帰のとき |
| [system-monitor](system-monitor/main.cpp) | CPU とメモリの使用量。直近 60 点の折れ線と最大値 | トップバー、パネル、ウィジェット | パネルかウィジェットの表示中だけ 2 秒ごと |
| [gpu-monitor](gpu-monitor/main.cpp) | GPU の使用率と専用メモリ（Windows の性能カウンター） | 同上 | 同上。カウンターは表示中だけ開く |
| [media-control](media-control/main.cpp) | 再生中の曲と、前へ・再生・次へ | 同上 | なし。表示中だけ Windows のイベントを受け取る |
| [pomodoro](pomodoro/main.cpp) | 25 分と 5 分のタイマー。長さは個別設定 | 同上 | 停止中はなし。実行中は 1 分ごと、パネルかウィジェットの表示中は 1 秒ごと |
| [hydration](hydration/main.cpp) | 飲んだ水の数。slider、button、progress の例 | ウィジェット | なし |
| [pc-status](pc-status/main.cpp) | ディスクの空き、電源、ネットワーク。本体の通知（`events:power`、`events:network`）を受け取る例 | ウィジェット | ディスクだけ。表示中だけ 30 秒ごと |
| [file-search](file-search/main.cpp) | 名前の一部でファイルを探し、「フォルダーで表示」か「開く」 | トップバー、パネル、ウィジェット | ウィジェットで検索が終わるのを待つ間だけ 1 秒ごと |

`hello` と `counter` は、通信層の確認に使う最小の例です。

## ウィジェットの大きさ

`clock`、`system-monitor`、`gpu-monitor`、`weather`、`calendar` は、本体が渡す大きさ（`widget-size`）で出す内容を選びます。小さいときは一番大事な値だけを出し、大きくすると部品が増えます。

- `clock` の都市は「ロンドン」「ニューヨーク」のような主な都市名（一覧は [face.h](clock/face.h)）か、Windows の時間帯の ID で指定します。時差と夏時間は Windows の時間帯の情報を使います。大きくすると今週を出します（「大きいときは今週を表示」でオフ）。秒は「秒を表示」のときだけです。
- `system-monitor` と `gpu-monitor` の折れ線は、測れた値を直近 60 点まで並べます。隠れている間の点はないため、横軸は時刻を表しません。最大値はその 60 点のものです。
- `weather` は、設定の「天気」で都市を保存し、「トップバーに表示」か「ウィジェットに表示」をオンにすると値が届きます。届かないとき、値が古いときは、理由とできることを示します。`events:weather` の許可を求め、本体が持つ都市名と予報を受け取って表示します。保存もログへの出力もしません。
- `calendar` は、日曜を赤、土曜を琥珀色で示します（本体の格子に青はありません）。祝日は扱いません。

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

`ctest --test-dir build -C Release` は、全サンプルを起動して一通り描かせます。`clock`、`weather`、`calendar`、`pomodoro`、`hydration` では、`test.json` に書いた操作と期待も確かめます。

`file-search` にも `test.json` があり、検索を実行しない操作だけを確かめます。

## 利用者の情報

`media-control` は、再生中の曲名と演者を Windows から直接読みます。manifest の `permissions` は本体が渡す情報だけを制限するため、この読み取りは有効化の確認画面に出ません。プラグインは利用者の権限で動くので、信頼できるものだけを有効にしてください。

`file-search` は、`permissions` が空のまま、Everything か Windows Search からこの PC のファイル名、場所、大きさ、更新日時を読みます。この読み取りも確認画面に出ません。

## 制約

- トップバーの項目は、画面に出ているかを本体が知らせません。値を出し続けるサンプルは常に動くことになるため、`system-monitor` と `gpu-monitor` はボタンだけを置き、値はパネルに出します。
- `system-monitor` の CPU は Windows の `GetSystemTimes` の値です。論理プロセッサが 64 を超える PC では、一部のプロセッサグループだけが対象になります。
- `pomodoro` と `hydration` の状態は、プラグインを終了すると消えます。
- `pc-status` が表示するのは、ドライブ文字のある固定ディスクのうち、Windows のあるドライブと、残りの割合が最も少ないほかの 1 台です。それ以外は台数だけを出します（残り 10% 未満の警告があるときは警告を優先します）。充電中かどうかは本体が通知しないため表示しません。
