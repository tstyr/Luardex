# プラグイン公開契約

Luardex は [JSON-RPC 2.0](https://www.jsonrpc.org/specification) の一部を UTF-8 の標準入出力で使います。API 0 は開発中です。 [構造 schema](../sdk/schemas) · [互換性 fixture](../tests/plugins/fixtures/v0) · [作者向け入口](plugins.md)

| バージョン | 意味 |
| --- | --- |
| `manifestVersion: 1` | `plugin.json` の読み取り形式 |
| `apiVersion: 0` | ホストとプラグイン間の通信契約。initialize で一致を確認 |
| `version` | プラグインの版。3 部、各部 1～6 桁。先頭ゼロを許容 |
| SDK 配布版 | SDK・schema・テンプレートの組。ビルドには同じ配布版のファイルを使う |

## Manifest と対応機能

`manifestVersion`、`apiVersion`、`id`、`name`、`version`、`entry` は必須です。`contributes` と `permissions` は省略時は空です。未知のキーは読み飛ばし、配列の重複値や未知値は拒否します。ID は英小文字・数字と部分内のハイフンを持つドット区切りの 2 部以上で最大 64 文字です。名前は 1～64 UTF-16 コード単位、entry は 1～200 です。名前と entry の U+0000～U+001F は拒否します。entry は実在する相対 `.exe` パスで、ドライブ指定、`..`、正規化後にフォルダーを出るリンクは拒否します。同じ ID の有効な manifest が複数ある場合はすべて保留します。manifest は UTF-8 BOM を許容します。

| 機能 | 宣言 | 通信層 | アプリ |
| --- | --- | --- | --- |
| トップバー | `contributes: ["topbar"]` | render / action | 表示・操作対応 |
| 展開パネル | `contributes: ["topbar","panel"]` | render / action / panel.opened / panel.closed | ボタンから開くパネルに表示・操作対応 |
| ウィジェット | `contributes: ["widget"]` と `widgets` 定義 | render / action / widget.shown / widget.hidden | 設定で置いたものをデスクトップに表示・操作対応 |
| テーマ | `permissions: ["events:theme"]` | theme.changed | 初回描画前と変更時 |
| 個別設定 | `settings` 定義 | settings.changed | 初回描画前と保存後 |
| メディア | `permissions: ["events:media"]` | media.changed | 起動後と変化時（毎秒 4 回まで） |
| 前面のアプリ | `permissions: ["events:window"]` | window.foreground | 起動後と切り替え時（毎秒 4 回まで） |
| 電源とスリープ | `permissions: ["events:power"]` | power.changed | 起動後と変化時（毎秒 4 回まで） |
| 画面の構成 | `permissions: ["events:display"]` | display.changed | 起動後と変化時（毎秒 4 回まで） |
| ネットワーク | `permissions: ["events:network"]` | network.changed | 起動後と変化時（毎秒 4 回まで） |
| 開いているアプリ | `permissions: ["events:apps"]` | apps.changed | 起動後と一覧の変化時（毎秒 4 回まで） |

権限はホストが渡すイベント情報を制御します。プラグインは OS 上で利用者の権限で動きます。

## 版と対応機能

本体とプラグインは、次の情報で互いの対応を判断します。

| 情報 | 向き | 内容 |
| --- | --- | --- |
| `apiVersion` | 双方 | 通信契約。一致しないと起動しません |
| `hostVersion` | initialize の params | 本体の版。4 つの数（alpha.6 は `0.1.0.6`） |
| `features` | initialize の params | 本体が実際に提供する機能名。現在は `topbar`、`theme`、`settings`、`panel`、`native-ui`、`widget`、`search`、`media-events`、`window-events`、`quick-actions`、`power-events`、`display-events`、`network-events`、`app-events`、`view-image`、`view-field`、`view-grid`、`view-chart`、`widget-size` |
| `sdkVersion` | initialize の result（省略可） | SDK の版。32 文字以内の診断用。判定には使いません |
| `minHostVersion` | manifest（省略可） | 必要な本体の版。3 つか 4 つの数（4 つ目の省略は 0） |
| `requires` | manifest（省略可） | 必要な機能名の配列。16 個以内、各 `a-z 0-9 -` の 32 文字以内 |

表示先（`topbar` など）の対応は `features` で伝えます。受け取る通知の権限は manifest の `permissions` で宣言し、有効化の確認画面に示します。

`minHostVersion` が本体より新しい場合と、`requires` に本体の `features` にない名前がある場合は、起動せず理由を表示します（CLI の `validate` も同じ判定で終了コード 3）。開発中の版は同じ番号のまま機能が増えるため、機能の有無は版ではなく `requires` と `features` で判定してください。

互換性の扱い:

- 古い本体は `minHostVersion` と `requires` を読み飛ばします（d436716 の CLI で確認）。版や機能の確認が必要なプラグインは、`features` にない機能を使わないように作ってください。`features` を送らない本体では、空として扱います。
- 古い SDK は `hostVersion` と `features` を読み飛ばします。本体は、宣言していないプラグインへ新しい method や target を送りません。
- 未知の manifest キーと params のキーは読み飛ばします。`contributes` と `permissions` の未知の値は、同意を説明できないため拒否し、新しい版が必要な可能性を表示します。
- API 0 の間は、既存の型と意味を変えずに追加します。廃止する場合は、少なくとも 1 つの alpha の間、旧い形を受け付けたまま CHANGELOG と本書に非推奨を記載してから削除します。

## フレームと順序

LF または CRLF で区切ります。BOM を含む通信行は無効です。空行は読み飛ばし、LF のない末尾断片は破棄します。EOF は接続終了です。ID は数値の整数 1～2147483647 です。ID が省略された method だけが通知です。`params` は省略可能なオブジェクト、`result` はオブジェクト、`error` は符号付き 32-bit 整数の `code` と文字列の `message` を持つオブジェクトです。応答は同じ ID と、result または error の片方を持ちます。待機中の ID と異なる応答は通信失敗です。ホストに要求待ちがないときの応答は捨てます。バッチ、文字列 ID、null ID は無効です。

| 方向 | メソッド | 種別 | 値・順序 |
| --- | --- | --- | --- |
| ホスト → 個体 | initialize | 要求 | `{apiVersion,id,hostVersion,features}` → `{apiVersion,sdkVersion?}`。最初の要求 |
| ホスト → 個体 | render | 要求 | `{target}` → `{items}`。初期化成功後。target は topbar（widget の items は旧形式で、アプリは送らない） |
| ホスト → 個体 | render（パネル） | 要求 | `{target:"panel",panel}` → `{view}`。パネルが開いている間だけ |
| ホスト → 個体 | action | 通知 | `{id}`。ボタン識別子。パネルからは `{id,panel,value?,item?,text?,committed?}` |
| ホスト → 個体 | panel.opened、panel.closed | 通知 | `{panel}` |
| ホスト → 個体 | render（ウィジェット） | 要求 | `{target:"widget",widget,settings?,size?}` → `{view}`。画面に出ている間だけ。操作の action は `{id,widget,value?,item?,text?,committed?}` |
| ホスト → 個体 | widget.shown、widget.hidden | 通知 | `{widget}` |
| ホスト → 個体 | event | 通知 | `{name,data}`。接頭辞のイベント権限が必要 |
| ホスト → 個体 | quickAction | 要求 | `{id}` → `{ok?,message?}`。manifest で宣言したクイックアクションが選ばれたとき |
| ホスト → 個体 | shutdown | 通知 | 終了要求 |
| 個体 → ホスト | invalidate | 通知 | 描画更新を要求 |
| 個体 → ホスト | log | 通知 | `{message}`。文字列 |

未知通知に返信はありません。ホストへの要求と SDK への未知要求は `-32601` です。SDK は初期化前の render を `-32602` で拒否し、初期化前の action / event を無視します。無効な envelope を受けるとホストは個体を終了し、SDK は行を無視します。SDK の callback 例外は要求なら `-32603`、通知なら診断を出します。

## 描画と制限

| 項目 | 条件 |
| --- | --- |
| text | `text` は 1～128 UTF-16 コード単位 |
| icon | `glyph` は U+E000～U+F8FF の 1 文字 |
| number | `value` は有限。`unit` は省略可、指定時は 1～8 UTF-16 コード単位 |
| button | `id` は ASCII の `[a-z0-9._-]` で 1～32 桁。`label` は 1～32 UTF-16 コード単位 |

button の任意キー `panel`（`id` と同じ形式）は、押すと開くパネルの識別子です。パネルを扱わない本体は読み飛ばし、押すと通常の `action` を送ります。`panel` を宣言していないプラグインの値は本体が無視します。

任意の項目に `#RRGGBB` 色を指定できます。文字欄に U+0000～U+001F、U+007F は使えません。項目単位の検証に失敗すると結果全体を拒否します。schema の maxLength は Unicode コードポイント数です。UTF-16 制限、相対パスの解決、有限数、通信状態と ID の照合は実行時に検証します。

| 制限 | 既定値 | 実装・確認 |
| --- | --- | --- |
| 1 行・manifest | 各 64 KiB。行終端を除く | `wire::lineBytes`、`pluginManifestBytes`、plugin-host |
| JSON の入れ子 | 32 | `wire::jsonDepth`、plugin-host |
| 描画 | 1 応答 8 項目、アプリ全体 8 項目 | `wire::maxItems`、`pluginBarSlots` |
| 同時有効 | 8 | `pluginMaxRunning` |
| 起動・要求・停止 | 3000 / 500 / 500 ms | `PluginLimits`、plugin-host |
| 未読・未送信 | 256 / 64 行。追加で方向別に 256 / 128 KiB のキュー容量 | `PluginLimits`、`outgoingLines`、plugin-host |
| 描画間隔 | 250 ms。ウィジェットは 1 秒 | `renderMs`、`widgetRenderMs` |
| ウィジェット | 1 プラグインの宣言 4、画面全体 8 | `pluginWidgetLimit`、`pluginWidgetsShown` |
| ログ | 512 UTF-16 コード単位、未取得 50 件 | `logCharacters`、`logLines` |
| Job Object | 4 プロセス、1 プロセス 256 MiB | `PluginLimits`、plugin-host |
| 自動の再開 | 2 / 10 / 60 秒後、10 分の間に 3 回まで | `plugin_recovery.h`、plugin-recovery |
| 起動時の保護、UI 制限 | [起動時の保護](plugins.md#起動時の保護) | `pluginMitigations`、`pluginUiRestrictions`、plugin-recovery |

## ビュー

パネルやウィジェットのように、項目の列より細かい画面を本体が描くための宣言です。ビューは「展開パネル」に表示します。`features` に `native-ui` がない本体へは返さないでください。C++ の組み立ては `sdk/cpp/luardex_view.h` です。部品の見た目と操作は、開発プロファイルのデバッグメニューにある「プラグインの画面部品」でも確認できます。

render の結果は `{"view": 部品}` です。形は [view.schema.json](../sdk/schemas/view.schema.json) にあります。

| type | キー（`?` は省略可） |
| --- | --- |
| `column`、`row`、`card` | `children` |
| `group` | `title?`、`children` |
| `text` | `text`、`style?`（`body`、`strong`、`title`）、`color?` |
| `label` | `text`（補足の小さい文字） |
| `number` | `value`、`unit?`、`color?` |
| `icon` | `glyph`、`label?`（読み上げる名前。ないアイコンは装飾）、`color?` |
| `badge` | `text`、`tone?`（`neutral`、`accent`、`warning`、`danger`） |
| `separator` | なし |
| `spacer` | `size?`（0〜64 DIP、既定 8） |
| `progress` | `value`（0〜1）、`label?` |
| `button` | `id`、`label`、`glyph?`、`disabled?` |
| `toggle` | `id`、`label`、`value`、`disabled?` |
| `slider` | `id`、`label`、`value`、`min`、`max`、`step?`（既定は範囲の 1/100）、`disabled?` |
| `list` | `id`、`label`、`items`（`id`、`title`、`detail?`、`glyph?`）、`selected?`、`disabled?` |
| `image` | `source`（`media.artwork` だけ）、`size?`（16〜320 DIP の正方形、既定 48）、`label?`（読み上げる名前。ない画像は装飾） |
| `field` | `id`、`label`、`value?`（空も可）、`placeholder?`、`live?`（入力の途中も届ける）、`disabled?` |
| `grid` | `columns`（1〜12）、`cells`（`text`（空も可）、`tone?`、`strong?`） |
| `chart` | `values`（0〜1 が 2〜120 個、古い順）、`label?`、`color?`、`height?`（24〜160 DIP、既定 48） |

最後の 4 つは SDK 0.10 で加えました。知らない `type` はビュー全体の拒否になるので、`features` に `view-image`、`view-field`、`view-grid`、`view-chart` がある本体にだけ返すか、`requires` に書いてください。

- `image` の `media.artwork` は、再生中の曲の画像を本体が描きます。画像のデータも、画像があるかどうかも、プラグインには渡しません。画像がない間は、同じ大きさの面に音符を描きます。曲が変わると本体だけで描き直し、`render` は求めません。
- `field` は 1 行の入力欄です。Enter で `action` に `{id, text, committed:true}` と、`panel` か `widget` が付いて届きます。空の `text` も届きます。`live` が真なら、入力が 250 ms 止まるごとに `committed:false` でも届きます。送る前の古い文字は捨てて最新だけを送り、IME の変換中は送りません。止まる前に同じ画面のほかの部品を操作したときは、入力した文字を先に送ってから、その操作を送ります。`text` は `value` と同じ上限です。本体は入力した文字を記録しません。
- `field` の書きかけの文字は、プラグインが描き直しても残ります。確定した後は、次のビューの `value` を表示します。確定で欄を空にするには、空の `value`（または `value` なし）を返します。欄にキーボードがない間に `value` を前と違う値にすると、書きかけを置き換えます。
- 書きかけをプラグインから空にするには、前と違う値から `""` に変える必要があります。`live` の欄を使うプラグインは、受け取った文字を次のビューの `value` に返しておき、消したいときに `""` を返してください。一度も違う値を返していなければ、`""` を返しても書きかけは残ります。
- Esc の扱いは表示先で違います。ウィジェットの欄は、入力を始めたとき（欄を開いたとき）の文字に戻して閉じます。`live` の欄では、その文字を `committed:false` で届けます。パネルでは、パネルを閉じて書きかけを捨て、何も送りません。外側のクリックなど、ほかの理由でパネルが閉じたときも同じです。
- `grid` は同じ幅の列に左上から順に並べ、文字を中央に置きます。`tone` は `badge` と同じ 4 つで、`accent` は塗った面に乗せます。暦の今日のような 1 つを示すときに使います。
- `chart` は線と、その下の薄い面です。軸と動きはありません。画面の読み上げには `label` と最後の値を % で渡します。

制限:

| 対象 | 上限 | 理由 |
| --- | --- | --- |
| 部品 | 64 個 | パネル 1 枚で見渡せる量にし、描画と配置の時間を抑えます |
| 入れ子 | 6 段 | 行・カード・グループの組み合わせに足り、再帰を浅く保ちます |
| list の行 | 1 つ 50、ビュー全体で 100 | 行は画面内でスクロールします |
| image | ビュー全体で 4 個（入れ子を含む） | 画像の縮小と描画の時間を抑えます |
| grid のセル | 1 つ 84、ビュー全体で 168 | 7 列の暦（曜日と 6 週）2 つに足ります |
| 文字列 | 本文 128、ラベル 32、単位 8 | 項目と同じ値です |
| field、grid の文字列 | `value` と `text` 128、`placeholder` 64、セル 32 | 欄は本文、セルはラベルと同じ値です |
| slider | 値は ±1e9、段数は 10000 | 標準のスライダーで表せる範囲です |
| 1 行の大きさ | 64 KiB | 通信の上限のままです |

`id` は `a-z 0-9 . - _` の 32 文字以内で、ビュー内で重複できません。1 か所でも誤りがあるとビュー全体を拒否します。知らないキーは読み飛ばし、知らない `type` は拒否します。後から増えたものには機能名を加えます。新しい `type` だけでなく、既存の部品に新しい `source`、値、キーを足すときも同じです。使う前に `features` を確認してください。

## 展開パネル

`contributes` に `panel`（`topbar` が必要）を宣言し、トップバーのボタンに `panel` を付けます。`features` に `panel` と `native-ui` がある本体で表示できます。この 2 つを `requires` に書くと、対応しない本体では起動せず理由を表示します。全部品を使う例は [sdk/templates/cpp-panel](../sdk/templates/cpp-panel/README.md) です。

ボタンを押すと、本体はプラグイン名を見出しにしたパネルを開きます。最初のビューが届くまで「読み込み中」を表示し、停止した場合は理由と「再試行」を表示します。自動の再開を待つ間は見出しの下に「まもなく再開します」と出し、「再試行」ですぐに起動し直せます。同じボタン、Esc、外側のクリック、ほかのパネルや設定を開く操作、全画面アプリ、ロック、スリープで閉じます。幅は 360 DIP、高さはビューに合わせて最大 600 DIP で、超える分はスクロールします。

- 開くと `panel.opened`、続けて `render`（`target:"panel"`）を送ります。結果は「ビュー」の形です。開けるパネルは本体全体で 1 つで、別のパネルを開くと前のパネルへ `panel.closed` を送ります。
- 画面を更新したいときは `invalidate` を送ります。開いている間だけ、50 ms 以上の間隔で描き直します。閉じている間は `render` を要求しません。
- 画面の部品は、プラグインが次のビューを描くまで利用者の選んだ値を保ちます。本体が受け付けない値は元に戻します。
- 部品の操作は `action` で届きます。`value` は toggle では真偽値、slider では数値です。`item` は list で選んだ行の id、`text` と `committed` は field の文字と確定です。本体は、表示中のビューにあって無効でない部品の、範囲内の値だけを送ります。
- slider の値は 50 ms 以上の間隔で、まだ送っていない古い値を捨てて最新の値を送ります。field の入力途中の文字も同じで、確定した文字は捨てません。送る前の操作は 16 件までです。
- `action` の処理はすぐに返してください。パネルの `render` はその後で処理されるため、500 ms を超えると応答なしとして個体を終了します。
- 不正なビュー、応答なし、終了の場合は、そのプラグインだけを停止して理由を持ちます。開く指示は残るため、再起動すると同じパネルを描き直します。
- 1 行に収まらない大きさの応答は、C++ SDK がエラー応答（`-32603`）にします。

## ウィジェット

デスクトップに置く小さな画面を宣言します。`features` に `widget` がない本体は、下の `render`・通知を送りません。ウィジェットを置けることが必要なプラグインは、`requires` に `widget` と `native-ui` を書いてください。全体の例は [sdk/templates/cpp-widgets](../sdk/templates/cpp-widgets/README.md) です。

確認画面の承認には、宣言したウィジェットの id も記録します。ウィジェットを足したり id を変えたりすると、もう一度確認します。

```json
"contributes": ["topbar", "widget"],
"widgets": [{"id": "clock", "name": "時計", "width": 240, "height": 120}]
```

| キー | 内容 |
| --- | --- |
| `id` | `a-z 0-9 . - _` の 32 文字以内。プラグイン内で一意 |
| `name` | 表示名。32 UTF-16 コード単位以内 |
| `width`、`height` | 置いたときの大きさ（DIP）。幅 120〜480（既定 240）、高さ 48〜480（既定 120） |
| `settings` | 省略可。個別設定と同じ形の定義。値は置いたウィジェットごとに本体が持ちます |

1 つのプラグインで 4 個まで宣言でき、`widgets` には `contributes` の `widget` が必要です。`widgets` のない `widget` の宣言は読み込めますが、何も描きません。topbar のないプラグインは、`features` に `widget` がある本体だけが起動します。

- 画面に出ると `widget.shown`、続けて `render`（`target:"widget"`）を送ります。結果は「ビュー」の形です。`settings` は定義があるときだけ付き、`settings.changed` の data と同じ `{schemaVersion, values}` です。
- `features` に `widget-size` がある本体は、`render` に `size`（`{width, height}`）を付けます。部品を置ける範囲（DIP、整数）です。画面に収めるために縮めて表示しているときは、縮めた後の範囲です。余白の値は変わり得るので、ウィジェットの大きさからの差を計算に使わないでください。範囲が変わると `render` を求めます。1 秒以上の間隔は同じで、画面上でドラッグしている間は送らず、確定した後に送ります。
- 画面から外れると `widget.hidden` を送り、以後は `render` を要求しません。
- 更新したいときは `invalidate` を送ります。画面に出ているウィジェットだけを、1 秒以上の間隔で描き直します。利用者の操作の後の 1 回は間隔を待ちません。直前と同じビューを返したときは画面を描き直さないので、値は表示の細かさに丸めてください。
- 操作は `action` で `{id, widget, value?, item?, text?, committed?}` として届きます。扱いは展開パネルと同じです。
- 画面に出すのは、本体全体で 8 個までです。
- 不正なビュー、応答なし、終了の場合は、そのプラグインだけを停止して理由を持ちます。

本体での扱い:

- 有効にしたプラグインの設定に、ウィジェットごとの「デスクトップに置く」「表示」と、`settings` があれば「ウィジェットの設定」を出します。置いた場所は画面の右上から空いている所を選び、本体の設定に保存します。設定の読み込み（インポート）は置いたウィジェットを変えません。初期化は外します。
- 位置と大きさは、同じページの「配置を編集」で画面上で変えます。編集中はウィジェットがほかのウィンドウより手前に出て、操作はプラグインに届きません。ドラッグで移動、右下の角で大きさを変更します。キーボードでは F6 で選択、矢印で移動、Shift+矢印で大きさ、Enter で確定、Esc でキャンセルします。「確定」で保存し、キャンセル、全画面・ロック・スリープ、本体の終了では元に戻ります。「既定に戻す」は、宣言した大きさで右上から並べ直します。
- 配置は、同じ画面にあるほかのウィジェットの左右上下の端と中心、16 DIP を空けた隣、作業領域の端と中心が 8 DIP 以内にあればそこへそろえ、なければ 16 DIP の単位（画面の端では端まで）にそろえます。大きさの変更では、右端と下端を同じようにそろえます。そろった位置には線を出します。矢印キーは押した向きだけを動かしてそろえ、線はキーを離すと消えます。Alt を押している間はそろえず、矢印は 1 DIP ずつ動きます。
- 編集中は「元に戻す」（Ctrl+Z）と「やり直す」（Ctrl+Y、Ctrl+Shift+Z）で 50 段まで戻せます。ドラッグ 1 回、同じウィジェットで続けて押した同じ種類（移動か大きさ）の矢印キー、「既定に戻す」が、それぞれ 1 段です。
- 置いた画面が外れている間は主画面の中に表示し、保存した場所は変えません。画面が戻れば元の画面へ戻ります。外れている間に移動した場合は、移した先を保存します。
- 通常のウィンドウより後ろ、デスクトップアイコンより前に表示します。操作できる部品があるときだけクリックを受け取り、ないときはアイコンへ通します。クリックしても使用中のウィンドウのフォーカスは移りません。入力欄だけは例外で、押すとその位置に入力用の小さな窓を開いて、キーボードの入力を受けます。
- 入力用の窓は、Enter で確定して閉じ、Esc で入力を始めたときの文字に戻して閉じます。ほかの場所を押すと閉じますが、書きかけの文字は欄に残り、次に押すと続きから書けます。このとき確定としては送りません。`live` の欄では、まだ送っていない文字があれば `committed:false` で届けます。全画面、ロック、配置の編集、ウィジェットの削除、Explorer の再起動でも閉じます。全画面、ロック、削除では描画の要求も同時に止まるため、まだ送っていない文字は届かないことがあります。
- 幅と高さは宣言の値です。高さに収まらない部品は切れ、一覧はスクロールせず先頭から 6 行までを描きます。
- 全画面アプリ、ロック、画面オフ、スリープの間と、セーフモードでは表示せず、`render` を要求しません。最大化したウィンドウの後ろにある間は要求します。
- 複数の画面では、ウィジェットを置いた画面の表示倍率で描きます。
- ウィジェットのウィンドウは Explorer のデスクトップに属するため、本体の UI スレッドが止まるとデスクトップの操作も待たされることがあります。本体の UI スレッドはプラグインを待ちません。

C++ SDK では `widget(id, settings)` でビューを返し、その中で `luardex::widgetSize()` を呼ぶと部品を置ける範囲が分かります（伝えない本体では空）。`widgetState(id, shown)` で表示の開始と終了を受け取ります。`input` の `widget` に操作されたウィジェットが入ります。

## ランチャー検索

`contributes` に `search` を宣言し、`permissions` に `launcher:query` を書きます。2 つは組で、片方だけの manifest は拒否します。有効化の確認画面には、入力した語がこのプラグインへ渡ることを表示します。`search` を足した版は、もう一度確認します。確認画面にアプリ一覧の入力欄を書いていなかった版で得た承認も使えないので、オフにしてからオンにして確認し直します。`features` に `search` がある本体で使えます。全体の例は [sdk/templates/cpp-search](../sdk/templates/cpp-search/README.md) です。

| 向き | 名前 | params / result |
| --- | --- | --- |
| 本体 → 要求 | `search` | `{"query":"...","generation":n,"limit":8}`。result は `{"results":[...]}` |
| 本体 → 通知 | `search.cancel` | `{"generation":n}`。語が変わったか、検索を閉じました |
| 本体 → 通知 | `search.activate` | `{"id":"...","generation":n}`。利用者がその結果を選びました |

result の形は [search.schema.json](../sdk/schemas/search.schema.json) です。

| 結果のキー | 内容 |
| --- | --- |
| `id` | 必須。`a-z 0-9 . - _` の 32 文字以内。1 回の応答の中で一意 |
| `title` | 必須。80 UTF-16 コード単位以内 |
| `description` | 省略可。160 以内 |
| `category` | 省略可。32 以内 |
| `glyph` | 省略可。Windows のアイコンフォントの 1 文字（U+E000〜U+F8FF） |

- 本体は、検索欄の入力が 125 ms 止まった後の語を送ります。空白だけの語と 256 UTF-16 コード単位を超える語は送りません。IME の変換中の文字は送らず、変換が終わってから送ります。アプリ一覧（ランチャー）の入力欄の語も、同じ条件で送ります。フォルダーの中を検索しているときと、表示する項目を絞り込んでいるときは送りません。入力を消したとき、一覧を閉じたときは、返事を待っている問い合わせを `search.cancel` し、後から届いた古い結果は使いません。
- 1 つのプラグインへの問い合わせは同時に 1 件です。返事を待つ間に語が変わった場合は、`search.cancel` を送り、返事の後で最新の語だけを送ります。
- 500 ms 以内に返らない結果は捨てます。この問い合わせではプラグインを停止しません。ただし C++ SDK は要求を 1 つずつ処理するため、`search` が長くかかると、その間に届いた描画の要求が期限を超えて停止することがあります。
- 結果が 9 件以上、または形が違う場合は、そのプラグインを停止して理由を持ちます。RPC のエラー応答は「候補なし」として扱い、停止しません。
- 本体は結果を組み込みの候補（アプリ、設定、ファイル）の後ろに、全プラグインの合計 16 件まで並べます。プラグイン名、分類、説明は 2 行目に表示します。
- 結果の選択で本体が何かを起動することはありません。表示中の結果の id を `search.activate` で知らせ、ランチャーを閉じます。
- 本体は入力した語を記録しません。プラグインも、記録、保存、外部への送信をしないでください。プロセス分離はサンドボックスではないため、本体はこれを強制できません。
- 有効にした検索のプラグインは、ランチャーを閉じている間もプロセスとして動いています。閉じている間は何も送りません。

C++ SDK では `search(query)` が `luardex::Results` を返し、`activate(id)` で選ばれた結果を受け取ります。

## クイックアクション

何も描かずに「押して実行する」操作を、manifest の `quickActions` に 4 件まで宣言できます。

```json
"quickActions": [{"id":"reset","label":"タイマーを最初から","description":"残り時間を戻します","glyph":"\uE72C"}]
```

| キー | 内容 |
| --- | --- |
| `id` | ボタン ID と同じ形式で、プラグイン内で一意 |
| `label` | 必須。32 UTF-16 コード単位まで。本体がプラグイン名と一緒に表示します |
| `description` | 省略可。128 まで |
| `glyph` | 省略可。Windows のアイコンフォントの 1 文字（U+E000～U+F8FF） |

- 表示するのは有効で承認済みのプラグインのものだけです。`label` は有効化の確認画面に出て、`id` と `label` は承認の記録に入ります。変えた場合は確認し直します。
- 現在の本体はランチャーの検索に出します。照合は本体が行い、入力した語はプラグインに渡しません（`launcher:query` は不要です）。コントロールセンターにも最大 4 件をカードで出し、残りは「すべて表示」の一覧に並べます。
- 選ばれると `quickAction {id}` を送ります。`ok` は省略すると成功、`message` は結果の 1 行（改行と制御文字は空白にし、200 まで）です。3 秒以内に応答しないと個体を停止します。RPC の error を返した場合は「実行できませんでした」と表示し、個体は続けます。
- 本体がコマンドやファイルを実行することはありません。manifest が持つのは表示する文字と ID だけです。
- クイックアクションだけのプラグイン（`topbar`、`widget` の定義、`search` のいずれもない）は、有効にしても起動せず、選ばれたときに起動して、30 秒使われなければ終了します。残す状態はファイルに保存してください。
- `features` に `quick-actions` がない本体は読み飛ばします。必要な場合は `requires` に書きます。

## 実行管理

所有 worker は個体ごとに 1 本です。既存の同期 RPC と 2 本のパイプ I/O をそのまま使い、要求待ちを個体内に閉じ込めます。コーディネーターは一覧と操作を担当し、個体応答を待ちません。UI は状態の写しだけを読みます。タイマーは render / drain の期日がある場合だけ設定します。

キュー予算の合計は最大 3 MiB（8 個体 × 384 KiB）。1 本ずつのフレーム組み立て、書き込み中のフレーム、JSON 解析、ログ、コンテナーの管理領域は別に必要です。送信前に行サイズを検査し、容量超過では個体を停止します。本体からの送信のあふれ（個体が読まなくなった）は `timeout`、受信の超過は `capacity` として扱います。押下には個体ごとの件数上限があり、満杯で新しい押下を捨てます。状態通知とは別のキューです。

表示先非対応、manifest 不正、起動、RPC error、期限超過、形式不正、終了、容量超過をコードと処理フェーズで識別します。RPC 診断は数値コードのみ採用します。描画が失敗したら初回・更新ともに個体を停止し、描画内容を消します。

動き始めた個体が、終了、期限超過、形式不正、RPC error で止まった場合は、本体が間を置いて新しい個体を起動します（[自動の再開](plugins.md#自動の再開)）。`initialize` から同じ順で始まり、前の個体の状態は引き継ぎません。残す状態はプラグインがファイルに保存してください。通信の形は変わりません。

一覧更新は表示だけを更新します。「再試行」は停止した有効 ID を、「再起動」は指定した有効 ID の個体を置き換えます。押下は個体の世代と現在の描画の button ID を照合します。終了時はすべての個体に停止を通知し、共通の期限を使って各ジョブを回収します。

## テーマと個別設定

initialize の成功後、宣言した個別設定、許可されたテーマ、初回 render の順です。各状態は新しい個体にも配送します。ホストは前回と同じ状態を省き、未配送の更新は最新値にまとめます。ホストは状態更新後に render を要求するため、受信側からの invalidate は不要です。

| event 名 | data |
| --- | --- |
| `theme.changed` | `light` と `highContrast` は真偽値、`accent` は `#RRGGBB` |
| `settings.changed` | `schemaVersion` と `values`。値には定義済みのキーだけが入る |
| `media.changed` | `state`（`playing`、`paused`、`none`）、`title`、`artist`（各 200 UTF-16 コード単位まで。`none` のときは空） |
| `window.foreground` | `app`。前面のプログラムの実行ファイル名だけ（例 `notepad.exe`）。読めないときは空 |
| `network.changed` | `connectivity`（`none`、`local`、`constrained`、`internet`、`unknown`）、`metered`（従量制、上限超過、ローミング） |
| `apps.changed` | `apps`。実行ファイル名の配列。名前順で重複はなく、64 件まで（各 128 UTF-16 コード単位まで） |
| `power.changed` | `source`（`ac`、`battery`、`unknown`）、`percent`（0～100。バッテリーがないか読めないときは省略）、`resumes`（本体の起動後にスリープから復帰した回数） |
| `display.changed` | `count`（画面の数）、`width` と `height`（主画面のピクセル数）、`scale`（主画面の拡大率、%） |

`power.changed` と `display.changed` も、権限を宣言した個体にだけ、最新の 1 件を毎秒 4 回まで送ります。スリープに入る通知は、止まる前に届くとは限らないため送りません。`resumes` が増えたら、復帰があったことになります。この 2 つの後も本体から render は要求しないので、表示を変える場合はプラグインが `invalidate` を送ります。画面の名前や配置は渡しません。古い本体は送らないので、必要な場合は `requires` に `power-events` や `display-events` を書きます。

`network.changed` と `apps.changed` も、権限を宣言した個体にだけ、最新の 1 件を毎秒 4 回まで送ります。本体は、宣言した個体が動いている間だけ値を持ち、ネットワークの変化の通知もその間だけ Windows に求めます。表示を変える場合はプラグインが `invalidate` を送ります。

- ネットワークの名前、アダプター、アドレスは渡しません。
- `apps` は、切り替えられるウィンドウを持つアプリの実行ファイル名の一覧です。最小化中と別の仮想デスクトップも含み、ウィンドウの題名、フォルダー、プロセス ID は渡しません。これは利用者が何を使っているかを示す情報です。
- アプリの開始と終了は、前後の一覧の差で分かります。ウィンドウを持たないプロセスは含みません。ウィンドウの変化が落ち着いてから調べるため、短い間に開いて閉じたアプリは届かないことがあります。閉じたアプリが、次のウィンドウの変化まで一覧に残ることもあります。ストアアプリの一部は `ApplicationFrameHost.exe` になります。
- 古い本体は送りません。必要な場合は `requires` に `network-events` や `app-events` を書きます。

`media.changed` と `window.foreground` は、それぞれの権限を宣言した個体にだけ送ります。起動後に今の値を送り、変化は最新の 1 件だけを持って毎秒 4 回まで送ります。途中の値は届かないことがあります。テーマと違い、この 2 つの後に本体から render は要求しません。表示を変える場合はプラグインが `invalidate` を送ります。

- 曲名と演者は利用者の情報です。本体は記録や状態の表示に残しません。
- ウィンドウの題名、フォルダー、ハンドルは渡しません。Luardex 自身の画面が前面になった場合は送らず、直前の値のままです。ストアアプリの一部は `ApplicationFrameHost.exe` になります。
- これらの権限を宣言したプラグインは、「このバージョンでは送りません」と表示していた版で得た承認を使えません。オフにしてからオンにして確認し直します。
- 古い本体は送りません。必要な場合は `requires` に `media-events` や `window-events` を書きます。

テーマはアプリの外観設定・OS 追従・壁紙アクセントを解決した結果です。高コントラスト時はホストの文字色を使います。SDK では両方を既存の event callback で受信できます。 [状態 schema](../sdk/schemas/state.schema.json)

設定は `settings: {schemaVersion, fields}` を宣言します。fields は 1～8 件、各定義は `key`（ボタン ID と同形式で一意）、`label`（最大 48 UTF-16 コード単位）、`type`、型に合う `default` が必須です。 `boolean`、`string`、`number`、`integer`、`enum` に対応します。string は空も許容し、`maxLength` は 1～128（既定 128）です。number/integer の範囲は `minimum` / `maximum` で既定 ±10 億です。enum の `choices` は 1～8 個の一意な文字列（各 1～32 UTF-16 コード単位）です。 [定義 schema](../sdk/schemas/settings.schema.json)

値はプロファイルの `plugin-settings/<id>.json` に原子的に保存します。同じ schemaVersion の追加キーは既定値、削除キーは読み飛ばし、型や範囲の変わった値は既定値になります。新しい schemaVersion は既定値から始まります。ファイル破損時はバックアップを読み、なければ既定値を使います。保存に成功した値だけを配送します。

承認はプロファイルと ID、権限・表示先・個別設定の有無、および `entry` のファイルの SHA-256 に対応します。起動直前に manifest と entry を再検査し、ファイルを書き換え・改名・削除できない状態で開いたまま照合して起動します。一致しない場合は起動せず、設定で無効化してから確認して有効化します。SHA-256 のない以前の承認は再承認になります。`entry` 以外のファイルは対象外で、同じ権限で動くプログラムへの防御でもありません。
